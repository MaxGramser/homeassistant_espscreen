"""A screen with an SD card, as the app sees one: it speaks docs/STORAGE.md, "The wire", over real HTTP, with a card in
memory and every fault a real one can have. tests/test_storage.py runs the app against it, and
diagnostics/storage_demo.py the editor."""
import asyncio
import json
import zlib

from aiohttp import ClientSession, ClientTimeout

RESERVE_MB = 64


class Card:
    """`files`: {path: (bytes, time)}. `extra_mb`: what else is on it, that is in no list."""

    def __init__(self, mb=15193, files=None, extra_mb=0):
        self.mb, self.files, self.extra_mb = mb, dict(files or {}), extra_mb
        self.clock = (46 << 9 | 12 << 5 | 12) << 16 | 12 << 11  # 2026-12-12 12:00, two seconds on with every file

    def stamp(self):
        self.clock += 1
        return self.clock

    def free_mb(self):
        return max(0, self.mb - self.extra_mb - sum(len(data) for data, _ in self.files.values()) // 1048576)

    def has_folder(self, path):
        return path == '/' or any(name.startswith(path + '/') for name in self.files)


class StorageScreen:
    def __init__(self, card=None):
        self.card, self.n = card, 1
        self.mounts = 1
        self.task = self.link = None
        self.wanted = False
        self.knocks, self.seen, self.part = 0, [], {}
        # The faults. `silent`: it takes a file's job and never answers. `cut`: so many answers break off in the middle.
        # `spoil`: so many files come in damaged. `pull_at`: the card is pulled when that many bytes of a file are in.
        # `worn`: the read back differs. `untimed`: it does not say a new file's time. `hold`: an event a put waits for.
        self.silent, self.cut, self.spoil, self.pull_at = False, 0, 0, None
        self.worn = self.untimed = False
        self.busy = 0  # so many jobs are answered with `busy`
        self.hold = None
        self.pace = 0  # seconds a 16 KB part takes, for the demo

    def record(self):
        if self.card is None:
            return {'state': 'empty', 'n': self.n}
        return {'state': 'ready', 'fs': 'exfat', 'mb': self.card.mb, 'free_mb': self.card.free_mb(), 'n': self.n}

    def insert(self, card):
        self.card, self.n = card, self.n + 1
        self.mounts += 1
        self.part = {}

    def pull(self):
        self.card = None
        self.n += 1

    async def take(self, message):
        """The message of Home Assistant: acknowledged at once, the work after it."""
        assert message['op'] == 'storage'
        self.knocks += 1
        self.link = message['u']
        self.wanted = True
        if self.task is None or self.task.done():
            self.task = asyncio.ensure_future(self.rounds())
        return True

    async def rounds(self):
        """A knock that comes while a round ends is not lost: there is another round."""
        while self.wanted:
            self.wanted = False
            await self.work()

    async def work(self):
        async with ClientSession(timeout=ClientTimeout(total=30), headers={'Connection': 'close'}) as http:
            while True:
                async with http.get(self.link + '/next') as answer:
                    if answer.status != 200:
                        return
                    job = await answer.json()
                self.seen.append((job['do'], job['path']))
                if self.silent and job['do'] == 'put':
                    return
                await self.answer(http, job)

    async def answer(self, http, job):
        if self.busy:
            self.busy -= 1
            done = self.no('busy')
        elif self.card and job.get('c', self.word()) != self.word():
            done = self.no('changed')
        else:
            done = await getattr(self, 'do_' + job['do'], self.do_unknown)(http, job)
        if isinstance(done, dict):
            body, kind = json.dumps(self.facts(done)).encode(), 'application/json'
        elif isinstance(done, list):
            body, kind = '\n'.join(json.dumps(line) for line in done).encode() + b'\n', 'application/x-ndjson'
        else:
            body, kind = done, 'application/octet-stream'
        if self.cut:
            self.cut -= 1
            if kind == 'application/x-ndjson':
                body = body[:len(body) // 2]
            else:
                return  # the connection broke: the app never heard it
        async def parts():
            for at in range(0, max(1, len(body)), 4096):
                yield body[at:at + 4096]
        async with http.post(f'{self.link}/{job["id"]}', data=parts(), headers={'Content-Type': kind}) as answer:
            assert answer.status in (204, 404), answer.status

    def facts(self, done):
        return {**done, **({'free_mb': self.card.free_mb(), 'n': self.n, 'c': self.word()} if self.card else {})}

    def word(self):
        return f'card{self.mounts}'

    @staticmethod
    def no(why):
        return {'ok': False, 'why': why}

    async def do_unknown(self, http, job):
        return self.no('unknown')

    async def do_list(self, http, job):
        if self.card is None:
            return self.no('gone')
        folder = job['path']
        if not self.card.has_folder(folder):
            return self.no('missing')
        base, lines, folders = '' if folder == '/' else folder, [], {}
        for path, (data, stamp) in sorted(self.card.files.items()):
            if not path.startswith(base + '/'):
                continue
            name = path[len(base) + 1:]
            if any(part.startswith('.') for part in name.split('/')):
                continue
            if '/' in name and not job['deep']:
                folders[name.split('/')[0]] = stamp
            else:
                lines.append({'n': name, 's': len(data), 't': stamp})
        lines = [{'n': name, 'd': 1, 't': stamp} for name, stamp in folders.items()] + lines
        more = len(lines) > job['most']
        return [*lines[:job['most']], self.facts({'ok': True, 'more': more})]

    async def do_count(self, http, job):
        if self.card is None:
            return self.no('gone')
        found = [len(data) for path, (data, _) in self.card.files.items() if path.startswith(job['path'].rstrip('/') + '/')]
        return {'ok': True, 'files': len(found), 'bytes': sum(found)} if found else self.no('missing')

    async def do_head(self, http, job):
        return await self.do_read(http, job, whole=False)

    async def do_read(self, http, job, whole=True):
        if self.card is None:
            return self.no('gone')
        found = self.card.files.get(job['path'])
        if found is None:
            return self.no('missing')
        if whole and len(found[0]) > job['most']:
            return self.no('large')
        return found[0][:job['most']]

    async def do_delete(self, http, job):
        if self.card is None:
            return self.no('gone')
        path = job['path']
        if job['folder']:
            inside = [name for name in self.card.files if name.startswith(path + '/')]
            if not inside:
                return self.no('missing')
            for name in inside:
                del self.card.files[name]
        else:
            found = self.card.files.get(path)
            if found is None:
                return self.no('missing')
            if (len(found[0]), found[1]) != (job['size'], job['time']):
                return self.no('changed')
            del self.card.files[path]
        self.n += 1
        return {'ok': True}

    async def do_put(self, http, job):
        if self.card is None:
            return self.no('gone')
        there = self.card.files.get(job['path'])
        if there:
            same = len(there[0]) == job['size'] and f'{zlib.crc32(there[0]):08x}' == job['crc']
            return {'ok': True, 'there': True, 'time': there[1]} if same else self.no('exists')
        if self.card.free_mb() - job['size'] / 1048576 < RESERVE_MB:
            return self.no('full')
        part = self.part[job['id']] = bytearray()
        try:
            async with http.get(f'{self.link}/{job["id"]}/file') as answer:
                if answer.status != 200:
                    return self.no('broken')
                async for piece in answer.content.iter_chunked(16 * 1024):
                    if self.hold:
                        await self.hold.wait()
                    if self.pace:
                        await asyncio.sleep(self.pace)
                    part += piece
                    if self.pull_at is not None and len(part) >= self.pull_at:
                        self.pull_at = None
                        self.pull()
                    if self.card is None:
                        return self.no('gone')
        except Exception:  # noqa: BLE001 - the bytes broke off
            return self.no('broken')
        data = bytes(part)
        if self.spoil:
            self.spoil -= 1
            data = data[:-1] + bytes([data[-1] ^ 1])
        if len(data) != job['size'] or f'{zlib.crc32(data):08x}' != job['crc']:
            return self.no('broken')
        if self.worn:
            return self.no('card')
        self.card.files[job['path']] = (data, self.card.stamp())
        self.n += 1
        self.part.pop(job['id'], None)
        return {'ok': True, **({} if self.untimed else {'time': self.card.files[job['path']][1]})}
