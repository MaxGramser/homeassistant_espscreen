"""The SD card of a screen, managed from the app (docs/STORAGE.md): one queue of jobs per screen, and the files that go
to and come from it.

Home Assistant carries one message, a link (the knock). Everything else goes between the screen and this app over HTTP on
the camera port (picture_links): the screen asks `<link>/next` for a job, takes the bytes of a `put` at `<link>/<id>/file`
and posts its answer to `<link>/<id>`. docs/STORAGE.md, "The wire", is the contract; tests/storage_screen.py speaks it.

What it knows: files, folders, keys and jobs. What it does not: what a photo is (photo_album.py makes one ready) and who
shows it. Nothing here is written to disk, and no name of a file is logged: what a person keeps on a card is theirs."""
import asyncio
import hashlib
import hmac
import json
import logging
import re
import secrets
import time
import unicodedata
import zlib

import photo_album

LOG = logging.getLogger(__name__)

# The hello's word for a screen that takes jobs, its event when a card came or went, and the first firmware that has
# both: a screen with a slot that can update to it is offered that update in its Storage tab.
FEATURE = 'storage'
EVENT = 'esphome.screen_storage'
MIN_FIRMWARE = (0, 78, 0)

ROOT = '/Tessera'
PHOTOS = ROOT + '/photos'
# The folders of the core under ROOT; every other one is a plugin's, named by its id.
CORE_FOLDERS = ('photos',)

LINK_SECONDS = 120          # a link is dead this long after its last use
KNOCK_SECONDS = 10          # how long a knock may stay unanswered before the next
SILENT_SECONDS = 30         # no byte either way: the screen is taken for gone
PUT_SECONDS = 60            # the same during a file: the glass goes first, and an ESP32-S3 takes 11 s for one large photo
LONG_SECONDS = 120          # a job that walks a folder
READ_BACK_RATE = 250_000    # bytes a second at which a screen reads back what it wrote, at the least
ASK_SECONDS = 45            # how long a person waits for a list or a picture
AWAY_SECONDS = 120          # an upload whose page said nothing for this long is dropped
MAX_FILE = 50 * 1024 * 1024
MAX_PIECE = 1024 * 1024     # the Supervisor holds each request whole; the page sends a file in pieces of this size
MAX_UPLOADS = 2             # files of one screen the app holds at once
MAX_ENTRIES = 5000
MAX_LIST_BYTES = 2 * 1024 * 1024
HEAD_OURS, HEAD_OTHERS = 32 * 1024, 64 * 1024
SMALL_SECONDS = 600         # how long a small picture is kept in memory
SMALL_MOST = 300            # at some 15 KB each
COUNT_SECONDS = 10          # between two looks at the album for the screensaver
IDLE_SECONDS = 600          # what was read of a card nobody looks at any more is forgotten after this long
WHOLE_FOR_SMALL = 1536 * 1024   # a picture without a small one inside is read whole up to this size
RESERVE_MB = 64
TRIES = 2
BUSY_SECONDS = 5            # a screen that says it is busy is asked again after this long
MAX_BUSY = 12               # and a file is given up after this many times
MAX_SILENT = 4              # how often a file is tried on a screen that is there and goes silent

PICTURES = ('jpg', 'jpeg', 'heic', 'heif', 'png', 'webp')


class Fault(Exception):
    """Why a job came to nothing: one word of docs/STORAGE.md, "Why a job fails", or `offline`, `unreadable`."""

    def __init__(self, why):
        super().__init__(why)
        self.why = why


# ----- The pure rules: names, paths, times -----
def path_ok(path):
    """sd_files::path_ok: absolute, no step up, nothing FAT cannot hold."""
    if not isinstance(path, str) or not path.startswith('/') or len(path.encode()) > 255:
        return False
    if re.search(r'[\x00-\x1f\\:*?"<>|]', path):
        return False
    return path == '/' or all(part not in ('', '.', '..') for part in path[1:].split('/'))


def join(folder, name):
    return ('' if folder == '/' else folder) + '/' + name


def safe_name(name, fallback='file'):
    """A name a card can hold, as close to the person's own as that allows."""
    name = unicodedata.normalize('NFC', str(name or '')).replace('\\', '/').rsplit('/', 1)[-1]
    name = re.sub(r'[\x00-\x1f:*?"<>|]', '_', name).strip().lstrip('.').rstrip('. ')
    stem, dot, end = name.rpartition('.')
    if not dot:
        stem, end = name, ''
    while len(stem.encode()) > 100:
        stem = stem[:-1]
    stem = stem.strip() or fallback
    return f'{stem}.{end[:12]}' if end else stem


def free_name(name, taken):
    """`name`, or `name (2)` and so on: FAT does not tell capitals apart."""
    used = {str(other).casefold() for other in taken}
    if name.casefold() not in used:
        return name
    stem, dot, end = name.rpartition('.')
    if not dot:
        stem, end = name, ''
    for number in range(2, 100000):
        other = f'{stem} ({number}){dot}{end}'
        if other.casefold() not in used:
            return other
    raise Fault('exists')


def moment(stamp):
    """FAT's date and time as `2026-12-12T18:40`, '' when the file has none. It has no zone: it is the screen's own."""
    if not isinstance(stamp, int) or stamp <= 0:
        return ''
    date, clock = stamp >> 16, stamp & 0xFFFF
    year, month, day = 1980 + (date >> 9), date >> 5 & 15, date & 31
    if not (1 <= month <= 12 and 1 <= day <= 31):
        return ''
    return f'{year:04}-{month:02}-{day:02}T{min(23, clock >> 11):02}:{min(59, clock >> 5 & 63):02}'


def is_picture(name):
    return str(name).rpartition('.')[2].lower() in PICTURES


def card_of(record):
    """The `storage` record of a hello or a ping, or None for a screen that says nothing of a slot."""
    if not isinstance(record, dict) or record.get('state') not in ('empty', 'starting', 'ready', 'unreadable'):
        return None
    def number(key):
        value = record.get(key)
        return value if isinstance(value, int) and not isinstance(value, bool) and value >= 0 else 0
    card = {'state': record['state'], 'n': number('n')}
    if card['state'] == 'ready':
        card.update(fs='exfat' if record.get('fs') == 'exfat' else 'fat', mb=number('mb'), free_mb=number('free_mb'))
        card['free_mb'] = min(card['free_mb'], card['mb'])
    return card


# ----- A job, a file on its way, a screen's desk -----
WAITING_FIRST, DELETES, PUTS, LATER = 0, 1, 2, 3


class Job:
    __slots__ = ('id', 'do', 'path', 'more', 'rank', 'data', 'upload', 'future', 'tries', 'deadline', 'served', 'after', 'waits')

    def __init__(self, do, path, rank, more=None, data=None, upload=None):
        self.id, self.do, self.path, self.rank = secrets.token_hex(6), do, path, rank
        self.more, self.data, self.upload = more or {}, data, upload
        self.future = asyncio.get_running_loop().create_future()
        self.tries, self.deadline, self.served = 0, 0.0, 0
        self.after, self.waits = -1e9, 0  # not before this moment, and how often the screen said it was busy

    def wire(self):
        return {'id': self.id, 'do': self.do, 'path': self.path, **self.more}

    def patience(self):
        if self.do == 'put':
            return PUT_SECONDS
        return LONG_SECONDS if self.do == 'count' or (self.do == 'delete' and self.more.get('folder')) else SILENT_SECONDS


class Upload:
    """A file a person sends: from the browser in pieces, made ready when it is a photo, then a `put` of the screen."""
    __slots__ = ('id', 'name', 'folder', 'album', 'size', 'bytes', 'state', 'why', 'seen', 'job', 'total', 'task', 'small')

    def __init__(self, name, folder, album, size, now):
        self.id, self.name, self.folder, self.album, self.size = secrets.token_hex(6), name, folder, album, size
        self.bytes, self.state, self.why, self.seen = bytearray(), 'receiving', '', now
        self.job = self.task = self.small = None
        self.total = size

    def percent(self):
        if self.state == 'receiving':
            return round(100 * len(self.bytes) / self.size) if self.size else 0
        return round(100 * self.job.served / self.total) if self.state == 'sending' and self.job and self.total else 0

    def view(self):
        return {'id': self.id, 'state': self.state, 'percent': self.percent(), 'why': self.why, 'name': self.name}

    def let_go(self):
        self.bytes = bytearray()
        if self.job:
            self.job.data = None


class Desk:
    """What the app holds for one screen. All of it is in memory, and none of it outlives the app."""

    def __init__(self, inbox):
        self.inbox = inbox
        self.card, self.token, self.used = None, '', 0.0
        self.busy = False          # the screen is asking for jobs
        self.knocked = -1e9
        self.jobs, self.current = [], None
        self.word = ''             # which card it is (the wire's `c`): every card that comes up has another one
        self.undone = {}           # id of a file that was cancelled with all its bytes at the screen: its path and size
        self.uploads = {}
        self.keys = {}             # key: (path, size, time, folder)
        self.small = {}            # key: (when, bytes of a small picture, or None: it has none)
        self.album = None          # (n, entries) of the photos, newest first
        self.photos = None         # (n, how many photos the screen can show), for the screensaver (photos_there)
        self.counting, self.counted_at = None, -1e9
        self.rest = None           # (n, ([(plugin id, files, bytes)], whether the person has files on it))
        self.counts = {}           # (n, path): (files, bytes)
        self.driver = None
        self.wake = asyncio.Event()
        self.asked = -1e9          # when a person last wanted something of this card


class Storage:
    """`send(inbox, message)` brings the knock to a screen, `base(inbox)` is this app's address on its network, `online`
    and `glass` say whether it is there and how large its canvas is, `changed()` tells the pages something changed."""

    def __init__(self, send, base, online, glass, changed=lambda: None, clock=time.monotonic):
        self.send, self.base, self.online, self.glass, self.changed, self.clock = send, base, online, glass, changed, clock
        self.desks, self.tokens = {}, {}
        self.secret = secrets.token_bytes(16)
        self.album_changed = lambda: None  # the album has photos now, or has none any more
        self.making = asyncio.Semaphore(1)  # one photo at a time for the whole app: a large HEIC takes 150 MB

    def desk(self, inbox):
        return self.desks.setdefault(inbox, Desk(inbox))

    def forget(self, inbox):
        desk = self.desks.pop(inbox, None)
        if desk:
            self.tokens.pop(desk.token, None)
            for upload in list(desk.uploads.values()):
                self._drop(desk, upload)
            for task in (desk.driver, desk.counting):
                if task:
                    task.cancel()

    def tidy(self):
        """Lets go what nobody uses any more (Manager.storage_loop, every half minute): a link that died, small pictures
        past their time, and what was read of a card after the last person left it. What stays of a screen is the state of
        its slot: a few numbers."""
        now = self.clock()
        for desk in self.desks.values():
            working = desk.jobs or desk.current or desk.uploads
            if desk.token and not working and now - desk.used > LINK_SECONDS:
                self.tokens.pop(desk.token, None)
                desk.token = ''
            if any(now - when >= SMALL_SECONDS for when, _ in desk.small.values()):
                desk.small = {key: kept for key, kept in desk.small.items() if now - kept[0] < SMALL_SECONDS}
            if not working and now - desk.asked > IDLE_SECONDS:
                desk.keys, desk.small, desk.counts, desk.album, desk.rest = {}, {}, {}, None, None

    # ----- what the screen says of its slot -----
    def heard(self, inbox, card):
        """The record of a hello or a ping (card_of). A card that came, went or changed wakes what waits for it."""
        desk = self.desk(inbox)
        before, desk.card = desk.card, card
        if card and card['state'] != 'ready':
            desk.album = desk.rest = desk.photos = None
        if before != card:
            desk.wake.set()
            self.changed()

    def _after(self, desk, answer, ours=False):
        """The free room and the count an answer brings. `ours`: the change was made by this job, and what is known of
        the card was brought up to date with it, so it stays good under the new count."""
        word = answer.get('c')
        if isinstance(word, str) and word != desk.word:
            # Another card: what was read of the one before names nothing on this one.
            desk.word = word
            desk.keys, desk.small, desk.counts, desk.album, desk.rest = {}, {}, {}, None, None
        if not desk.card or desk.card['state'] != 'ready':
            return
        n, free = answer.get('n'), answer.get('free_mb')
        before = desk.card['n']
        if isinstance(free, int) and not isinstance(free, bool) and free >= 0:
            desk.card = {**desk.card, 'free_mb': min(free, desk.card['mb'])}
        if isinstance(n, int) and not isinstance(n, bool) and n >= 0:
            desk.card = {**desk.card, 'n': n}
            if ours:
                desk.album = (n, desk.album[1]) if desk.album and desk.album[0] == before else None
                desk.rest = (n, desk.rest[1]) if desk.rest and desk.rest[0] == before else None
                desk.counts = {(n, path): value for (at, path), value in desk.counts.items() if at == before}
                self._photos(desk)

    # ----- the link and the knock -----
    def _link(self, desk):
        now = self.clock()
        if not desk.token or now - desk.used > LINK_SECONDS:
            self.tokens.pop(desk.token, None)
            desk.token = secrets.token_urlsafe(18)
            self.tokens[desk.token] = desk
        desk.used = now
        return desk.token

    async def knock(self, inbox):
        """Tells the screen there is something to ask, or that a person is looking: it looks at its slot right away."""
        desk = self.desk(inbox)
        desk.knocked = self.clock()
        if not self.online(inbox):
            return False
        base = await self.base(inbox)
        if not base:
            return False
        try:
            return bool(await self.send(inbox, {'op': 'storage', 'u': f'{base}/storage/{self._link(desk)}'}))
        except Exception as error:  # noqa: BLE001 - a screen that does not answer is knocked again
            LOG.info('Storage: a screen did not take the knock (%s)', type(error).__name__)
            return False

    def _found(self, token):
        desk = self.tokens.get(token)
        if desk is None:
            return None
        if self.clock() - desk.used > LINK_SECONDS:
            self.tokens.pop(token, None)
            return None
        desk.used = self.clock()
        return desk

    # ----- the queue -----
    def _add(self, desk, job):
        desk.jobs.append(job)
        desk.jobs.sort(key=lambda one: one.rank)  # a stable sort: the order they came in, within a rank
        desk.wake.set()
        if desk.driver is None or desk.driver.done():
            desk.driver = asyncio.ensure_future(self._drive(desk))

    def _ready_for(self, desk, job):
        """A `put` waits for a card; what a person waits for goes at once, so it fails at once."""
        return self.clock() >= job.after and (job.do != 'put' or not desk.card or desk.card['state'] == 'ready')

    def _next(self, desk):
        for job in desk.jobs:
            if self._ready_for(desk, job):
                desk.jobs.remove(job)
                return job
        return None

    async def _drive(self, desk):
        """While there is work: knocks, gives up on a screen that went silent, and drops what nobody waits for."""
        while desk.jobs or desk.current or desk.uploads:
            now = self.clock()
            self._let_go(desk, now)
            if desk.busy and not desk.current and now - desk.used > KNOCK_SECONDS:
                desk.busy = False
            if not desk.busy and any(self._ready_for(desk, job) for job in desk.jobs) and now - desk.knocked >= KNOCK_SECONDS:
                await self.knock(desk.inbox)
            desk.wake.clear()
            try:
                await asyncio.wait_for(desk.wake.wait(), 0.5)
            except TimeoutError:
                pass

    def _let_go(self, desk, now):
        """Apart from the loop above, which would hold the last file it looked at for as long as it waits."""
        for upload in [one for one in desk.uploads.values() if now - one.seen > AWAY_SECONDS]:
            self._drop(desk, upload)
        if desk.current and now > desk.current.deadline:
            job, desk.current, desk.busy = desk.current, None, False
            self._silent(desk, job)

    def _silent(self, desk, job):
        """No byte for too long. A file waits for the screen to come back; what a person waits for is asked once more."""
        job.tries += 1 if self.online(desk.inbox) else 0
        job.served = 0
        if job.do == 'put' and job.tries < MAX_SILENT:
            if job.upload:
                job.upload.state, job.upload.why = 'waiting', 'offline'
            self._add(desk, job)
        elif job.do == 'put':  # a screen that is there and never ends this file: the file is given up, not the line
            job.upload.state, job.upload.why = 'failed', 'broken'
            job.upload.let_go()
            self._fail(job, 'broken')
        elif job.tries < TRIES and not job.future.done():
            self._add(desk, job)
        else:
            self._fail(job, 'offline')

    def _fail(self, job, why):
        if not job.future.done():
            job.future.set_exception(Fault(why))
            job.future.exception()  # a job nobody waits for any more is no error in the log

    async def ask(self, inbox, do, path, rank=WAITING_FIRST, seconds=ASK_SECONDS, **more):
        """One job of a screen, and its answer. Raises Fault."""
        if not path_ok(path):
            raise Fault('missing')
        if not self.online(inbox):
            raise Fault('offline')
        desk = self.desk(inbox)
        desk.asked = self.clock()
        job = Job(do, path, rank, more)
        self._add(desk, job)
        try:
            return await asyncio.wait_for(asyncio.shield(job.future), seconds)
        except TimeoutError:
            raise Fault('offline') from None
        finally:
            if job in desk.jobs:
                desk.jobs.remove(job)

    # ----- the screen's side: what picture_links routes here -----
    async def serve_next(self, token):
        """(status, body): the next job, or 204."""
        desk = self._found(token)
        if desk is None:
            return 404, None
        if desk.current:  # it asks again without an answer: the one before was lost
            job, desk.current = desk.current, None
            self._silent(desk, job)
        job = self._next(desk)
        if job is None:
            desk.busy, desk.knocked = False, -1e9  # the knock was heard and done with: the next job knocks at once
            return 204, None
        desk.current, desk.busy = job, True
        job.deadline = self.clock() + job.patience()
        if job.upload:
            job.upload.state, job.upload.why = 'sending', ''
        return 200, json.dumps(job.wire(), ensure_ascii=False, separators=(',', ':')).encode()

    def _job(self, token, number):
        desk = self._found(token)
        return (desk, desk.current) if desk and desk.current and desk.current.id == number else (desk, None)

    def bytes_for(self, token, number):
        desk, job = self._job(token, number)
        return job if job and job.do == 'put' and job.data is not None else None

    def served(self, token, job, count):
        """`count` bytes of a file went to the screen."""
        desk = self._found(token)
        job.served = min(len(job.data or b''), job.served + count)
        job.deadline = self.clock() + job.patience()
        if desk and job.data is not None and job.served >= len(job.data):
            job.deadline += len(job.data) / READ_BACK_RATE
            if job.upload:
                job.upload.state = 'checking'

    async def serve_answer(self, token, number, kind, content):
        """The screen's answer to a job: `kind` its content type, `content` an async iterator of its bytes."""
        desk, job = self._job(token, number)
        if desk is None:
            return 404
        most = (4096 if number in desk.undone else 0) if job is None else MAX_LIST_BYTES if job.do == 'list' else max(4096, int(job.more.get('most') or 0))
        body, over = bytearray(), False
        async for part in content:
            over = over or len(body) + len(part) > most
            if not over:
                body += part
                if job:
                    job.deadline = self.clock() + job.patience()
        if number in desk.undone:
            self._undo(desk, *desk.undone.pop(number), kind, bytes(body))
        if job is None or desk.current is not job:
            return 204
        desk.current = None
        try:
            if over:
                raise Fault('large')
            answer = self._read(job, kind, bytes(body))
        except Fault as fault:
            self._missed(desk, job, fault.why, {})
            return 204
        facts = answer if isinstance(answer, dict) else {}
        if facts.get('ok') is False:
            self._after(desk, facts)
            self._missed(desk, job, str(facts.get('why') or 'card'), facts)
        else:
            self._done(desk, job, answer, facts)
        desk.wake.set()
        return 204

    def _undo(self, desk, path, size, kind, body):
        """A file the person cancelled while the screen was already finishing it: it made it to the card after all, so
        it goes again. The answer says so; one that failed left nothing."""
        try:
            facts = self._read(Job('put', path, PUTS), kind, body)
        except Fault:
            return
        if facts.get('ok') is not True or facts.get('there'):
            return  # `there`: the same file stood on the card already, and is no one's to take away
        self._after(desk, facts)
        desk.album = None
        if not isinstance(facts.get('time'), int):
            return  # a screen that does not say which file it made: the list shows it, and the person decides
        job = Job('delete', path, PUTS, {'folder': False, 'size': size, 'time': facts['time'], **self._same(desk)})
        job.future.add_done_callback(lambda done: done.cancelled() or done.exception())
        self._add(desk, job)

    @staticmethod
    def _read(job, kind, body):
        """An answer as it came: bytes, a JSON object, or a list's (entries, its last line)."""
        if kind == 'application/octet-stream':
            return body
        try:
            lines = [json.loads(line) for line in body.decode().splitlines() if line.strip()]
        except (ValueError, UnicodeDecodeError):
            raise Fault('broken') from None
        if not lines or not isinstance(lines[-1], dict) or not isinstance(lines[-1].get('ok'), bool):
            raise Fault('broken')
        if job.do != 'list' or lines[-1]['ok'] is False:
            return lines[-1]
        return {**lines[-1], 'entries': [one for one in lines[:-1] if isinstance(one, dict) and isinstance(one.get('n'), str)]}

    def _done(self, desk, job, answer, facts):
        self._after(desk, facts, ours=job.do in ('put', 'delete'))
        if job.upload:
            upload = job.upload
            upload.state, upload.why = 'done', ''
            desk.counts.clear()
            if not upload.album:
                desk.rest = None
            self._landed(desk, upload, job, facts.get('time'))
            upload.let_go()
        if not job.future.done():
            job.future.set_result(answer)
        if job.do in ('put', 'delete'):
            self.changed()

    def _missed(self, desk, job, why, facts):
        job.served = 0
        if why == 'gone' and desk.card and desk.card['state'] == 'ready':
            desk.card = {'state': 'empty', 'n': desk.card['n']}
            desk.album = desk.rest = None
            self.changed()
        if why == 'busy' and job.waits < (MAX_BUSY if job.do == 'put' else 2) and not job.future.done():
            # No memory for it now, or the room on the card is still being counted: the same job again in a moment.
            job.waits += 1
            job.after = self.clock() + (BUSY_SECONDS if job.do == 'put' else 2)
            if job.upload:
                job.upload.state, job.upload.why = 'waiting', ''
            return self._add(desk, job)
        if job.do == 'put' and job.upload:
            upload = job.upload
            if why == 'gone':  # it goes on when the card is back
                upload.state, upload.why = 'waiting', 'gone'
                return self._add(desk, job)
            job.tries += 1
            if why in ('broken', 'exists') and job.tries < (5 if why == 'exists' else TRIES):
                if why == 'exists':
                    folder, _, name = job.path.rpartition('/')
                    stem, dot, end = upload.name.rpartition('.')
                    upload.name = f'{stem or end} ({job.tries + 1}){dot}{end if stem else ""}'
                    job.path = join(folder or '/', upload.name)
                upload.state = 'waiting'
                return self._add(desk, job)
            upload.state, upload.why = 'failed', why
            upload.let_go()
        elif why == 'broken' and job.tries + 1 < TRIES:
            job.tries += 1
            return self._add(desk, job)
        self._fail(job, why)

    # ----- what a person sees -----
    def key(self, desk, path, size, stamp, folder=False):
        key = hmac.new(self.secret, f'{desk.inbox}\n{path}\n{size}\n{stamp}\n{folder}'.encode(), hashlib.sha256).hexdigest()[:20]
        if len(desk.keys) > 4 * MAX_ENTRIES:
            desk.keys.clear()
        desk.keys[key] = (path, size, stamp, folder)
        return key

    @staticmethod
    def _same(desk):
        """What a job about something that was read of a card says: that card and no other. Nothing for a screen that names
        no card."""
        return {'c': desk.word} if desk.word else {}

    def _entry(self, desk, folder, one):
        size = one.get('s') if isinstance(one.get('s'), int) else 0
        stamp = one.get('t') if isinstance(one.get('t'), int) else 0
        below = bool(one.get('d'))
        path = join(folder, one['n'])
        return {'key': self.key(desk, path, size, stamp, below), 'name': one['n'].rpartition('/')[2], 'size': size,
                'at': moment(stamp), 'folder': below, 'picture': not below and is_picture(one['n']), '_t': stamp, '_path': path}

    @staticmethod
    def _shown(entry):
        return {key: value for key, value in entry.items() if not key.startswith('_')}

    async def _album(self, inbox):
        """The entries of the photos' folder, the newest first. Nothing there yet is an empty album."""
        desk = self.desk(inbox)
        n = desk.card['n'] if desk.card else 0
        if desk.album and desk.album[0] == n:
            return desk.album[1]
        try:
            answer = await self.ask(inbox, 'list', PHOTOS, deep=True, most=MAX_ENTRIES)
        except Fault as fault:
            if fault.why != 'missing':
                raise
            answer = {'entries': []}
        self._after(desk, answer)  # first which card this is: its keys belong to that one
        entries = [self._entry(desk, PHOTOS, one) for one in answer['entries'] if not one.get('d') and is_picture(one['n'])]
        entries.sort(key=lambda one: (-one['_t'], one['name']))
        desk.album = (desk.card['n'] if desk.card else 0, entries)
        self._photos(desk)
        return entries

    def _photos(self, desk):
        """How many photos the screensaver finds in the album, which follows from what is known of it. A photo a person
        copied there as another format than JPEG is none to the screen."""
        if not desk.album:
            return
        before = desk.photos[1] if desk.photos else None
        desk.photos = (desk.album[0], sum(1 for one in desk.album[1] if one['name'].lower().endswith(('.jpg', '.jpeg'))))
        if (before or 0) != desk.photos[1]:
            self.album_changed()

    def photos_there(self, inbox):
        """How many photos of the card the screensaver can show: 0 without a card, and until the album was read once. It
        is read again after the card changed, in its own time; until then the last count holds."""
        desk = self.desk(inbox)
        if not desk.card or desk.card['state'] != 'ready':
            return 0
        if desk.photos and desk.photos[0] == desk.card['n']:
            return desk.photos[1]
        now = self.clock()
        if (desk.counting is None or desk.counting.done()) and now - desk.counted_at >= COUNT_SECONDS and self.online(inbox):
            desk.counted_at = now
            desk.counting = asyncio.ensure_future(self._count_photos(inbox))
        return desk.photos[1] if desk.photos else 0

    async def _count_photos(self, inbox):
        try:
            await self._album(inbox)
        except Fault:
            pass  # the next pass after COUNT_SECONDS asks again

    async def _rest(self, inbox):
        """What the plugins keep, [(id, files, bytes)], and whether there is anything on the card that is not ours."""
        desk = self.desk(inbox)
        n = desk.card['n'] if desk.card else 0
        if desk.rest and desk.rest[0] == n:
            return desk.rest[1]
        try:
            folders = (await self.ask(inbox, 'list', ROOT, deep=False, most=200))['entries']
        except Fault as fault:
            if fault.why != 'missing':
                raise
            folders = []
        found = []
        for one in folders:
            name = one['n']
            if one.get('d') and name.casefold() not in CORE_FOLDERS:
                files, size = await self.count(inbox, join(ROOT, name))
                if files:
                    found.append((name, files, size))
        root = await self.ask(inbox, 'list', '/', deep=False, most=20)
        desk.rest = (desk.card['n'] if desk.card else 0, (found, any(not self._system(one['n']) for one in root['entries'])))
        return desk.rest[1]

    async def count(self, inbox, path, rank=WAITING_FIRST):
        """(files, bytes) of everything in a folder."""
        desk = self.desk(inbox)
        at = (desk.card['n'] if desk.card else 0, path)
        if at not in desk.counts:
            answer = await self.ask(inbox, 'count', path, rank=rank, seconds=LONG_SECONDS)
            desk.counts[at] = tuple(answer.get(key) if isinstance(answer.get(key), int) else 0 for key in ('files', 'bytes'))
        return desk.counts[at]

    async def overview(self, inbox):
        """The card by what it is for: the photos, the plugins' folders and everything else."""
        desk = self.desk(inbox)
        photos, (rest, others_there) = await self._album(inbox), await self._rest(inbox)
        card = desk.card or {}
        ours = sum(one['size'] for one in photos) + sum(size for _, _, size in rest)
        used = max(0, card.get('mb', 0) - card.get('free_mb', 0)) * 1024 * 1024
        return {'photos': {'count': len(photos), 'bytes': sum(one['size'] for one in photos),
                           'first': [one['key'] for one in photos[:6]]},
                'plugins': [{'id': name, 'files': files, 'bytes': size, 'key': self.key(desk, join(ROOT, name), 0, 0, True)}
                            for name, files, size in rest],
                # What is left of the room in use. Every card has some of its own bookkeeping, so it counts as files of the
                # person only when the card holds some.
                'others': max(0, used - ours) if others_there else 0, 'others_there': others_there}

    @staticmethod
    def _system(name):
        """What stands in a card's root and is no one's file: our own folder, and what a computer makes by itself."""
        return name.casefold() in ('tessera', 'system volume information', '$recycle.bin')

    async def photos(self, inbox):
        return [self._shown(one) for one in await self._album(inbox)]

    async def files(self, inbox, key='', plugin=''):
        """A folder: the card's root, one by its key, or a plugin's. The folders first, then the files, by name."""
        desk = self.desk(inbox)
        if plugin:
            if not re.fullmatch(r'[a-z][a-z0-9_]{0,31}', plugin) or plugin in CORE_FOLDERS:
                raise Fault('missing')
            path = join(ROOT, plugin)
        elif key:
            path, _, _, folder = desk.keys.get(key) or (None, 0, 0, False)
            if not folder:
                raise Fault('missing')
        else:
            path = '/'
        answer = await self.ask(inbox, 'list', path, deep=False, most=MAX_ENTRIES, **(self._same(desk) if key else {}))
        self._after(desk, answer)
        entries = [self._entry(desk, path, one) for one in answer['entries'] if path != '/' or not self._system(one['n'])]
        entries.sort(key=lambda one: (not one['folder'], one['name'].casefold()))
        return {'entries': [self._shown(one) for one in entries], 'more': bool(answer.get('more'))}

    async def count_of(self, inbox, key):
        path, _, _, folder = self.desk(inbox).keys.get(key) or (None, 0, 0, False)
        if not folder:
            raise Fault('missing')
        files, size = await self.count(inbox, path, rank=LATER)
        return {'files': files, 'bytes': size}

    async def small(self, inbox, key):
        """The small picture of a photo (JPEG), or None when it has none: the one inside the first bytes of the file, or
        for a picture that is small itself, the whole of it."""
        desk = self.desk(inbox)
        now = self.clock()
        kept = desk.small.get(key)
        if kept and now - kept[0] < SMALL_SECONDS:
            return kept[1]
        path, size, _, folder = desk.keys.get(key) or (None, 0, 0, True)
        if folder or not is_picture(path):
            raise Fault('missing')
        most = HEAD_OURS if path.startswith(PHOTOS + '/') else HEAD_OTHERS
        raw = await self.ask(inbox, 'head', path, most=most, **self._same(desk))
        found = await asyncio.get_running_loop().run_in_executor(None, photo_album.small_inside, raw)
        if found is None and size <= WHOLE_FOR_SMALL:
            raw = raw if size <= len(raw) else await self.ask(inbox, 'read', path, most=WHOLE_FOR_SMALL, **self._same(desk))
            found = await self._make(photo_album.small_of, raw)
        self._keep_small(desk, key, found)
        return found

    def _keep_small(self, desk, key, picture):
        now = self.clock()
        desk.small = {one: kept for one, kept in desk.small.items() if now - kept[0] < SMALL_SECONDS}
        while len(desk.small) >= SMALL_MOST:
            del desk.small[min(desk.small, key=lambda one: desk.small[one][0])]
        desk.small[key] = (now, picture)

    async def _make(self, work, *arguments):
        async with self.making:
            try:
                return await asyncio.get_running_loop().run_in_executor(None, work, *arguments)
            except Exception as error:  # noqa: BLE001 - whatever Pillow says of a file that is no picture
                LOG.info('Storage: a picture could not be read (%s)', type(error).__name__)
                return None

    async def large(self, inbox, key):
        """A photo to look at, as a JPEG a browser shows."""
        path, size, _, folder = self.desk(inbox).keys.get(key) or (None, 0, 0, True)
        if folder or not is_picture(path):
            raise Fault('missing')
        if size > MAX_FILE:
            raise Fault('large')
        raw = await self.ask(inbox, 'read', path, seconds=ASK_SECONDS + size / READ_BACK_RATE, most=size, **self._same(self.desk(inbox)))
        found = await self._make(photo_album.to_look_at, raw)
        if found is None:
            raise Fault('unreadable')
        return found

    async def delete(self, inbox, keys):
        """Deletes what the keys name, one by one: {'deleted': how many, 'failed': [(key, why)]}. A screen that went away
        ends it: what was not asked yet stays."""
        desk, deleted, failed = self.desk(inbox), 0, []
        word = self._same(desk)  # the card these keys were read from, for all of them
        for at, key in enumerate(keys):
            path, size, stamp, folder = desk.keys.get(key) or (None, 0, 0, False)
            if path is None or path in ('/', ROOT, PHOTOS):
                failed.append((key, 'changed'))
                continue
            if folder and not word:  # a screen that names no card: a whole folder never goes on a guess
                failed.append((key, 'changed'))
                continue
            more = {'folder': True} if folder else {'folder': False, 'size': size, 'time': stamp}
            try:
                await self.ask(inbox, 'delete', path, rank=DELETES, seconds=LONG_SECONDS if folder else ASK_SECONDS, **more, **word)
            except Fault as fault:
                if fault.why != 'missing':  # not there is what was asked
                    failed.append((key, fault.why))
                    if fault.why in ('offline', 'gone') or (word and desk.word != word['c']):
                        failed += [(other, fault.why) for other in keys[at + 1:]]
                        break
                    continue
            deleted += 1
            desk.keys.pop(key, None)
            desk.small.pop(key, None)
            if desk.album:
                desk.album = (desk.album[0], [one for one in desk.album[1] if one['key'] != key])
                self._photos(desk)
            if not path.startswith(PHOTOS + '/'):
                desk.rest = None
            desk.counts.clear()
        LOG.info('Storage: %d of %d deleted on a screen', deleted, len(keys))
        self.changed()
        return {'deleted': deleted, 'failed': failed}

    # ----- files in -----
    def start(self, inbox, name, size, album=True, key=''):
        """A file of `size` bytes is coming from the browser. Raises Fault `enough` while the app holds two already."""
        desk = self.desk(inbox)
        desk.asked = self.clock()
        if not isinstance(size, int) or isinstance(size, bool) or size <= 0:
            raise Fault('unreadable')
        if size > MAX_FILE:
            raise Fault('large')
        held = [one for one in desk.uploads.values() if one.state not in ('done', 'failed')]
        if len(held) >= MAX_UPLOADS:
            raise Fault('enough')
        if album:
            folder = PHOTOS
        elif key:
            folder, _, _, is_folder = desk.keys.get(key) or (None, 0, 0, False)
            if not is_folder:
                raise Fault('missing')
        else:
            folder = '/'
        upload = Upload(safe_name(name, 'photo' if album else 'file'), folder, album, size, self.clock())
        desk.uploads[upload.id] = upload
        if desk.driver is None or desk.driver.done():
            desk.driver = asyncio.ensure_future(self._drive(desk))
        return upload.view()

    def upload(self, inbox, number):
        upload = self.desk(inbox).uploads.get(number)
        if upload is None:
            raise Fault('missing')
        upload.seen = self.clock()
        return upload

    def piece(self, inbox, number, at, data):
        """A piece of a file, from byte `at`. The last one starts the rest."""
        upload = self.upload(inbox, number)
        if upload.state != 'receiving':
            return upload.view()
        if at > len(upload.bytes) or at + len(data) > upload.size:
            raise Fault('broken')
        upload.bytes[at:] = data  # a piece that comes again replaces itself
        if len(upload.bytes) == upload.size:
            upload.state = 'making' if upload.album else 'waiting'
            upload.task = asyncio.ensure_future(self._to_card(inbox, upload))
        return upload.view()

    async def _to_card(self, inbox, upload):
        desk = self.desk(inbox)
        try:
            data = bytes(upload.bytes)
            upload.bytes = bytearray()
            if upload.album:
                made = await self._make(photo_album.ready, data, self.glass(inbox))
                if made is None:
                    raise Fault('unreadable')
                data, upload.small = made
                upload.name = upload.name.rpartition('.')[0] or upload.name
                upload.name += '.jpg'
                upload.state = 'waiting'
            upload.total = len(data)
            if desk.card and desk.card['state'] == 'ready' and len(data) / 1048576 + RESERVE_MB > desk.card['free_mb']:
                raise Fault('full')
            upload.name = free_name(upload.name, await self._names(inbox, upload))
            if upload.id not in desk.uploads:
                return
            path = join(upload.folder, upload.name)
            if not path_ok(path):
                raise Fault('unreadable')
            more = {'size': len(data), 'crc': f'{zlib.crc32(data):08x}'}
            upload.job = Job('put', path, PUTS, more, data, upload)
            upload.job.future.add_done_callback(lambda done: done.cancelled() or done.exception())
            self._add(desk, upload.job)
        except Fault as fault:
            upload.state, upload.why = 'failed', fault.why
            upload.let_go()

    async def _names(self, inbox, upload):
        """The names taken where a file goes, and by the files before it in line. A screen that is away says nothing: the
        screen itself refuses a name that is taken."""
        try:
            if upload.album:
                there = [one['name'] for one in await self._album(inbox) if one['_path'].rpartition('/')[0] == PHOTOS]
            else:
                there = [one['n'] for one in (await self.ask(inbox, 'list', upload.folder, deep=False, most=MAX_ENTRIES))['entries']]
        except Fault:
            there = []
        # Read after the card answered: another file may have taken its place in line, and its name, in the meantime.
        return there + [one.name for one in self.desk(inbox).uploads.values()
                        if one is not upload and one.folder == upload.folder and one.job]

    def _landed(self, desk, upload, job, stamp):
        """A photo that is on the card joins the album the app knows, with its small picture, so the page shows it at once
        and no list is asked for. A screen that does not say the file's time is asked for the list."""
        if not upload.album or not desk.album:
            return
        if not isinstance(stamp, int) or isinstance(stamp, bool):
            desk.album = None
            return
        entry = self._entry(desk, PHOTOS, {'n': job.path.rpartition('/')[2], 's': len(job.data or b''), 't': stamp})
        desk.album = (desk.album[0], [entry, *desk.album[1]])
        self._photos(desk)
        if upload.small:
            self._keep_small(desk, entry['key'], upload.small)

    def _drop(self, desk, upload):
        desk.uploads.pop(upload.id, None)
        if upload.task and not upload.task.done():
            upload.task.cancel()
        if upload.job:
            if upload.job in desk.jobs:
                desk.jobs.remove(upload.job)
            elif desk.current is upload.job:
                desk.current = None  # the screen gets 404 for the rest of its bytes, and its answer is not waited for
                if upload.job.data is not None and upload.job.served >= len(upload.job.data):
                    desk.undone = dict([*desk.undone.items(), (upload.job.id, (upload.job.path, len(upload.job.data)))][-8:])
            if not upload.job.future.done():
                upload.job.future.cancel()
        upload.let_go()

    def _view(self, desk, upload):
        """How far a file is; one that waits says for what: the screen, or a card."""
        view = upload.view()
        if upload.state == 'waiting' and not self.online(desk.inbox):
            view['why'] = 'offline'
        elif upload.state == 'waiting' and desk.card and desk.card['state'] != 'ready':
            view['why'] = 'gone'
        elif upload.state == 'waiting':
            view['why'] = ''
        return view

    def cancel(self, inbox, number):
        desk = self.desk(inbox)
        upload = desk.uploads.get(number)
        if upload:
            self._drop(desk, upload)

    def watch(self, inbox, numbers):
        """How far these files are. Asking says that their page is still there; what ended is told once and forgotten."""
        desk, out = self.desk(inbox), []
        desk.asked = self.clock()
        for number in numbers:
            upload = desk.uploads.get(number)
            if upload is None:
                out.append({'id': number, 'state': 'failed', 'percent': 0, 'why': 'lost', 'name': ''})
                continue
            upload.seen = self.clock()
            out.append(self._view(desk, upload))
            if upload.state in ('done', 'failed'):
                desk.uploads.pop(number)
        return out
