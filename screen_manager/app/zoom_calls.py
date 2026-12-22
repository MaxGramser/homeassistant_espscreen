"""A Zoom meeting as the other end of a screen's call (docs/ZOOM.md). The Zoom client itself is a program of its own, the
bridge (bridges/zoom), because Zoom's Meeting SDK may not be shipped with this app. The bridge connects to this app, never
the other way: a websocket on the camera port, open only while the file KEY_FILE in Home Assistant's configuration folder
holds a key and the bridge brings the same one.

To calls.py a meeting is a node like any screen, `zoom:<number>`, so a call to it rings, is answered (the bridge is in the
meeting), held and ended by the same rules. This module turns what the Manager says to that node into the bridge's
messages, and the bridge's into what a screen would have reported (esphome.screen_call), its pictures and its voice.

On the websocket a text is JSON, a binary is one byte of kind (PICTURE a JPEG, VOICE 16 kHz 16-bit mono PCM) and its data.
tests/test_zoom_calls.py drives it without a bridge and without Zoom.
"""
import asyncio
import datetime
import hmac
import io
import json
import logging
import math
import os
import re
import time
from pathlib import Path

import calls
import live_pictures
import screen_source

LOG = logging.getLogger(__name__)

PREFIX = 'zoom:'
KEY_FILE = 'tessera_zoom_key'
KEY_HEADER = 'X-Tessera-Key'
KEY_LEAST = 32                     # a shorter key is no key
PICTURE, VOICE = b'\x01', b'\x02'
MOST_BYTES = 1024 * 1024
ROOM = (640, 360)                  # the screen's camera goes up in this room
PICTURES = 10                      # a second, as a call between screens
VOICE_QUEUE = 25                   # half a second of voice may wait for the bridge; older parts go
BEFORE, AFTER = 12 * 3600, 3 * 3600  # a meeting is in the list this long before its start and after it
MOST_MEETINGS = 12
NEXT, LATE = 'zoom', 1800         # a Call tile set to the next meeting (`call_to`), which may have begun this long ago
# For automations (docs/ZOOM.md, "In an automation"): what this app fires when a meeting's planned time comes, when somebody
# is in it and when it is over, and what an automation fires to bring a screen into one or out of it.
MEETING, JOIN, LEAVE = 'esp_screens_zoom_meeting', 'esp_screens_zoom_join', 'esp_screens_zoom_leave'
EVENTS = (JOIN, LEAVE)
PLANNED, STARTED, ENDED = 'planned', 'started', 'ended'
JUST = 120                         # a planned time this long ago is still news (this app was busy, or the list came late)
# What a screen starts without, as the bits of a call message's `mu`.
MIC_OFF, SPEAKER_OFF, CAMERA_OFF = 1, 2, 4
NUMBER = re.compile(r'\d{9,12}')
# What a finger may ask of a meeting (engine.cpp, deed()), and how much of who is there goes to a screen (module_zoom_room.h).
DEEDS = ('pin', 'all', 'speaker', 'share', 'mute', 'unmute', 'mute_all', 'admit', 'lower', 'mic')
FEATURE = 'call_room'              # a screen that shows who is there says it in its hello
VIEWS = ('all', 'speaker', 'share')
MOST_PEOPLE, ROWS_A_MESSAGE, NAME_MOST = 60, 20, 40
CARD_AFTER, CARD_EVERY = 1.5, 5.0  # nobody's camera is on: a plain picture with the speaker's name, and again so often
CARD_GROUND, CARD_INK = 28, 225    # greys


def key(folder=None):
    """The key a bridge must bring, or None: then there is no Zoom here at all."""
    folder = Path(folder or os.environ.get('HA_CONFIG', '/homeassistant'))
    try:
        found = (folder / KEY_FILE).read_text().strip()
    except (OSError, ValueError):
        return None
    return found if len(found) >= KEY_LEAST else None


def meetings_of(rows, now, zone=None):
    """The bridge's meetings that belong in a screen's list at `now` (seconds since 1970): {node: name}, soonest first."""
    found = []
    for row in rows if isinstance(rows, list) else []:
        number, start = str(row.get('id') or ''), row.get('start')
        if not NUMBER.fullmatch(number) or not isinstance(start, (int, float)) or not (row.get('live') or now - AFTER <= start <= now + BEFORE):
            continue
        topic = ' '.join(str(row.get('name') or 'Zoom').split())
        found.append((start, PREFIX + number, f'{datetime.datetime.fromtimestamp(start, zone):%H:%M} {topic}'))
    return {node: name for _, node, name in sorted(found)[:MOST_MEETINGS]}


def next_of(rows, now):
    """The meeting a tile that stands for "the next one" is about: (node, name, start) of the one nearest to `now`, which may
    have begun up to LATE ago; None when these hours have none."""
    found = []
    for row in rows if isinstance(rows, list) else []:
        number, start = str(row.get('id') or ''), row.get('start')
        if NUMBER.fullmatch(number) and isinstance(start, (int, float)) and (row.get('live') or now - LATE <= start <= now + BEFORE):
            found.append((abs(start - now), start, PREFIX + number, ' '.join(str(row.get('name') or 'Zoom').split())))
    return min(found)[2:4] + (min(found)[1],) if found else None


def truth(value, empty=False):
    """A yes or no of an event's data; None for anything else."""
    if value is None or value == '':
        return empty
    return {'true': True, 'on': True, 'yes': True, '1': True, 'false': False, 'off': False, 'no': False, '0': False}.get(str(value).strip().lower())


def join_of(data):
    """(meeting's node or NEXT, bits a screen starts without, unusable fields) of an esp_screens_zoom_join event. What is not
    said is off: a screen no finger touched opens no microphone, sound or camera by itself."""
    data, unusable, bits = data if isinstance(data, dict) else {}, [], 0
    number = re.sub(r'[\s-]', '', str(data.get('meeting') or ''))
    meeting = NEXT if number.lower() in ('', 'next') else PREFIX + number if NUMBER.fullmatch(number) else None
    if meeting is None:
        unusable.append('meeting')
    for field, bit in (('microphone', MIC_OFF), ('speaker', SPEAKER_OFF), ('camera', CAMERA_OFF)):
        on = truth(data.get(field))
        if on is None:
            unusable.append(field)
        if not on:
            bits |= bit
    return meeting, bits, unusable


class Moments:
    """What there is to say of the meetings since the last look. A list that is the first one says nothing of what runs
    already: this app started again in the middle of it, and an automation would bring a screen in twice."""

    def __init__(self, now):
        self.began, self.running, self.said = now, None, set()

    def look(self, rows, now, zone=None):
        """[data of an esp_screens_zoom_meeting event], for the bridge's rows at `now`."""
        usable = [row for row in rows if isinstance(row, dict) and NUMBER.fullmatch(str(row.get('id') or '')) and isinstance(row.get('start'), (int, float))]
        out, running = [], {str(row['id']): row for row in usable if row.get('live')}
        for row in usable:
            once = (str(row['id']), row['start'])
            if max(self.began, now - JUST) < row['start'] <= now and once not in self.said:
                self.said.add(once)
                out.append(self.data(PLANNED, row, zone))
        if self.running is not None:
            out += [self.data(STARTED, row, zone) for number, row in running.items() if number not in self.running]
            out += [self.data(ENDED, row, zone) for number, row in self.running.items() if number not in running]
        self.running = running
        self.said = {once for once in self.said if once[1] > now - 24 * 3600}
        return out

    @staticmethod
    def data(moment, row, zone):
        return {'moment': moment, 'title': ' '.join(str(row.get('name') or 'Zoom').split()), 'meeting': str(row['id']),
                'start': datetime.datetime.fromtimestamp(row['start'], zone or datetime.timezone.utc).isoformat()}


def next_line(found, now, words, clock):
    """What such a tile says, the time first because a small tile cuts the end: "In 12 min \u00b7 Planning". `words(key,
    **params)` writes a text in the screen's language, `clock(start)` a time of day."""
    if found is None:
        return words('addon.screen.zoom.none')
    _, name, start = found
    minutes = math.ceil((start - now) / 60)
    when = (words('addon.screen.zoom.now') if minutes <= 0 else words('screen.time.in_minutes', n=minutes) if minutes <= 60
            else clock(start))
    return f'{when} \u00b7 {name}'[:80]


def room_messages(key, said):
    """The op `room` in parts (a message holds ROWS_A_MESSAGE people): who is in the meeting of call `key`, as the bridge
    said it. `t` is how many there are, when the rows stop at MOST_PEOPLE."""
    rows = []
    for row in said.get('list') if isinstance(said.get('list'), list) else []:
        who, flags = row.get('id'), row.get('f')
        if isinstance(who, int) and isinstance(flags, int) and who > 0 and 0 <= flags < 256:
            rows.append({'id': who, 'f': flags, 'n': ' '.join(str(row.get('n') or '').split())[:NAME_MOST]})
    kept = rows[:MOST_PEOPLE]
    parts = [kept[i:i + ROWS_A_MESSAGE] for i in range(0, len(kept), ROWS_A_MESSAGE)] or [[]]
    view = said.get('view') if said.get('view') in VIEWS else 'all'
    return [{'v': 1, 'op': 'room', 'k': key, 'h': int(bool(said.get('host'))), 'w': view, 't': len(rows), 'r': part, 'p': i,
             'more': int(i < len(parts) - 1)} for i, part in enumerate(parts)]


def tapped(where):
    """"x,y,w,h" as thousandths of the picture, which lies in the middle of that room, as large as fits (picture_engine.h,
    `fit`); None beside it."""
    try:
        x, y, w, h = (int(part) for part in where.split(','))
    except ValueError:
        return None
    wide, high = min(w, h * ROOM[0] / ROOM[1]), min(h, w * ROOM[1] / ROOM[0])
    if wide < 1 or high < 1:
        return None
    x, y = int((x - (w - wide) / 2) * 1000 // wide), int((y - (h - high) / 2) * 1000 // high)
    return (x, y) if 0 <= x < 1000 and 0 <= y < 1000 else None


def card(name):
    """A JPEG for a moment nobody's camera is on: the name of who speaks."""
    from PIL import Image, ImageDraw, ImageFont
    image = Image.new('RGB', ROOM, (CARD_GROUND,) * 3)
    draw, text = ImageDraw.Draw(image), (name or 'Zoom')[:40]
    size = 44
    while size > 16 and draw.textlength(text, font=ImageFont.load_default(size)) > ROOM[0] - 60:
        size -= 4
    draw.text((ROOM[0] / 2, ROOM[1] / 2), text, fill=(CARD_INK,) * 3, font=ImageFont.load_default(size), anchor='mm')
    out = io.BytesIO()
    image.save(out, 'JPEG', quality=85)
    return out.getvalue()


class MeetingSource(screen_source.ScreenSource):
    """The meeting's one picture (who speaks) and its voices, as a screen's own camera is one: the bridge hands them in."""

    def __init__(self, feed, entity):
        super().__init__(feed, entity, '')
        self.route, self.name, self.carded = 'zoom', '', 0.0
        self.sharp = False                     # a shared screen: at the size of the glass (live_stream)

    async def picture(self, jpeg):
        self.last_frame = time.monotonic()
        self.frames += 1
        size = live_pictures.jpeg_size(jpeg)
        self.sharp = bool(size and size[0] > ROOM[0])
        await self.publish(jpeg=jpeg)

    async def run(self):
        self.stopped.clear()
        alive = asyncio.create_task(self.keep_alive())
        began = time.monotonic()
        try:
            while self.watched():
                now = time.monotonic()
                if self.name and now - max(self.last_frame, began) > CARD_AFTER and now - self.carded > CARD_EVERY:
                    self.carded = now
                    await self.publish(jpeg=await asyncio.get_running_loop().run_in_executor(None, card, self.name))
                await asyncio.sleep(0.1)
        finally:
            self.stopped.set()
            alive.cancel()


class Zoom:
    """The bridge's connection and the one call it may be in. `report` takes what a screen would have said in
    esphome.screen_call; `live` is the app's LiveFeed."""

    def __init__(self, live, report, folder=None, clock=time.time, zone=None, room=None):
        """`room` (a coroutine function: screen's node, messages) takes who is in the meeting to the screen."""
        self.room, self.said = room, None
        self.live, self.report, self.folder, self.clock, self.zone = live, report, folder, clock, zone
        self.ws, self.rows, self.listed = None, [], False  # `listed`: the bridge there now said its meetings
        self.node = self.call = self.peer = None   # the meeting, the call's key and the screen in it
        self.voice_in = None                       # where the meeting's voices go (the Manager's call_voice_to)
        self.up, self.up_video = None, None        # the task that sends the screen's camera and voice, and whether with a camera

    # ---- For the Manager ----
    def ends(self):
        """The meetings as ends of a call, in the shape of Manager.call_screens; none without a bridge."""
        if self.ws is None:
            return {}
        zone = self.zone() if callable(self.zone) else self.zone
        named = meetings_of(self.rows, self.clock(), zone)
        if self.node and self.node not in named:
            named[self.node] = 'Zoom'              # a call outlives its place in the list
        return {node: {'guest': True, 'name': name, 'hears': True, 'speaks': True, 'shows': True, 'films': True,
                       'online': True, 'quiet': False, 'direct': False, 'ip': ''} for node, name in named.items()}

    def known(self):
        """Whether this home has a bridge at all, connected or not."""
        return key(self.folder) is not None

    def next(self):
        return next_of(self.rows, self.clock())

    async def say(self, out, voice_in=None, camera=True, mic=True):
        """What calls.py says to a meeting (calls.Say). `camera`: the screen's camera may be seen; `mic`: it enters with its
        microphone on."""
        if out.state == calls.RING:
            if self.call is not None:              # the bridge holds one meeting at a time
                self.report({'screen': out.node, 'action': 'decline', 'key': out.key})
                return
            self.node, self.call, self.peer = out.node, out.key, out.peer
            await self.send({'op': 'join', 'id': out.node[len(PREFIX):], 'call': out.key, 'video': bool(out.video and camera), 'mic': mic})
        elif out.key != self.call:
            return
        elif out.state == calls.LIVE:
            self.voice_in = voice_in
            await self.start_up(bool(out.video and camera))
        elif out.state == calls.HELD:
            # A doorbell has the screen: nothing of the house goes to the meeting meanwhile.
            await self.stop_up()
            await self.send({'op': 'camera', 'on': False})
        elif out.state == calls.END:
            await self.over()
            await self.send({'op': 'leave', 'call': out.key})

    async def tap(self, key, where):
        """A finger on the picture of call `key`: "x,y,w,h", its place in the picture's room on the glass and that room. The
        bridge knows who stands there, and pins them or lets go."""
        at = tapped(where)
        if at is not None and key == self.call:
            await self.send({'op': 'tap', 'call': key, 'x': at[0], 'y': at[1]})

    async def do(self, key, what):
        """A key of the screen's Zoom panel: "what who", who a number of the list the screen got, or 0."""
        what, _, who = what.partition(' ')
        if key == self.call and what in DEEDS and (who or '0').isdigit():
            await self.send({'op': 'do', 'call': key, 'what': what, 'who': int(who or 0)})

    async def tell_room(self):
        """Who is there, to the screen in the call: as the bridge says it, and once more when a call's view opens."""
        if self.said is not None and self.peer is not None and self.room is not None:
            await self.room(self.peer, room_messages(self.call, self.said))

    # ---- The screen's camera and voice, to the meeting ----
    async def start_up(self, video):
        if self.up is not None and self.up_video == video:
            return
        await self.stop_up()
        await self.send({'op': 'camera', 'on': video})
        self.up_video = video
        self.up = asyncio.create_task(self.send_up((screen_source.PREFIX if video else screen_source.VOICE_PREFIX) + self.peer, video))

    async def stop_up(self):
        task, self.up, self.up_video = self.up, None, None
        if task is not None:
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)

    async def send_up(self, entity, video):
        source, voice = self.live.keep(entity), asyncio.Queue(maxsize=VOICE_QUEUE)
        source.listen(voice)

        async def voices():
            while True:
                await self.send(VOICE + await voice.get())

        async def pictures():
            last = 0
            while True:
                began = time.monotonic()
                frame = await source.next(last, 5)
                if frame is not None:
                    last = frame.number
                    jpeg, _ = await self.live.pictures_of(entity).picture(frame, ROOM)
                    if jpeg:
                        await self.send(PICTURE + jpeg)
                await asyncio.sleep(max(0, 1 / PICTURES - (time.monotonic() - began)))
        tasks = [asyncio.create_task(each()) for each in ((voices, pictures) if video else (voices,))]
        try:
            await asyncio.gather(*tasks)
        except Exception as err:  # noqa: BLE001 - said, and the call itself goes on
            LOG.warning('Zoom: the screen\'s side stopped: %r', err)
        finally:
            for task in tasks:
                task.cancel()
            source.unlisten(voice)
            self.live.let_go([source])

    async def over(self):
        self.node = self.call = self.peer = self.voice_in = self.said = None
        await self.stop_up()

    # ---- The bridge ----
    async def send(self, message):
        ws = self.ws
        if ws is None or ws.closed:
            return
        try:
            await (ws.send_bytes(message) if isinstance(message, bytes) else ws.send_str(json.dumps(message)))
        except (ConnectionError, RuntimeError):
            pass                                   # its serve() sees the end

    async def binary(self, data):
        if self.call is None or len(data) < 2:
            return
        if data[:1] == VOICE:
            if self.voice_in and len(data) % 2:    # whole samples only: the byte of kind and pairs
                self.voice_in(data[1:])
        elif data[:1] == PICTURE:
            source = self.live.sources.get(screen_source.PREFIX + self.node)
            if isinstance(source, MeetingSource):
                await source.picture(data[1:])

    async def text(self, message):
        op = message.get('op')
        if op == 'meetings':
            self.rows, self.listed = message.get('list') or [], True
        elif message.get('call') != self.call or self.call is None:
            return                                 # the end of a call that is over here already
        elif op == 'live':
            self.report({'screen': self.node, 'action': 'answer', 'key': self.call})
        elif op == 'ended':
            LOG.info('Zoom: the meeting ended for this app (%s)', str(message.get('why') or 'no reason')[:100])
            self.report({'screen': self.node, 'action': 'end', 'key': self.call})
        elif op == 'people':
            self.said = message
            await self.tell_room()
        elif op == 'speaker':
            source = self.live.sources.get(screen_source.PREFIX + self.node)
            if isinstance(source, MeetingSource):
                source.name, source.carded = str(message.get('name') or 'Zoom'), 0.0

    async def serve(self, request):
        """GET /zoom/bridge: 404 without a key here (as if there were no such address), 403 for a wrong one."""
        from aiohttp import WSMsgType, web
        wanted = key(self.folder)
        if wanted is None:
            return web.Response(status=404, text='Not found')
        if not hmac.compare_digest(request.headers.get(KEY_HEADER, '').encode(), wanted.encode()):
            return web.Response(status=403, text='Wrong key')
        if self.ws is not None and not self.ws.closed:
            return web.Response(status=409, text='A bridge is connected')
        ws = self.ws = web.WebSocketResponse(heartbeat=10, max_msg_size=MOST_BYTES, compress=False)
        try:
            await ws.prepare(request)
            LOG.info('Zoom: the bridge is connected')
            async for message in ws:
                try:
                    if message.type == WSMsgType.BINARY:
                        await self.binary(message.data)
                    elif message.type == WSMsgType.TEXT:
                        await self.text(json.loads(message.data))
                except (ValueError, AttributeError, TypeError) as err:
                    LOG.warning('Zoom: a message of the bridge was not understood: %r', err)
        finally:
            LOG.info('Zoom: the bridge is gone')
            if self.call is not None:
                self.report({'screen': self.node, 'action': 'end', 'key': self.call})
            self.ws, self.rows, self.listed = None, [], False
        return ws


def source_for(feed, entity):
    """screen_source's guest: the picture of a meeting."""
    return MeetingSource(feed, entity)


screen_source.guests[PREFIX] = source_for
