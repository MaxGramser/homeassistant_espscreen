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
NUMBER = re.compile(r'\d{9,12}')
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
        if not NUMBER.fullmatch(number) or not isinstance(start, (int, float)) or not now - AFTER <= start <= now + BEFORE:
            continue
        topic = ' '.join(str(row.get('name') or 'Zoom').split())
        found.append((start, PREFIX + number, f'{datetime.datetime.fromtimestamp(start, zone):%H:%M} {topic}'))
    return {node: name for _, node, name in sorted(found)[:MOST_MEETINGS]}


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

    def __init__(self, live, report, folder=None, clock=time.time, zone=None):
        self.live, self.report, self.folder, self.clock, self.zone = live, report, folder, clock, zone
        self.ws, self.rows = None, []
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

    async def say(self, out, voice_in=None, camera=True):
        """What calls.py says to a meeting (calls.Say). `camera`: the screen's camera may be seen."""
        if out.state == calls.RING:
            if self.call is not None:              # the bridge holds one meeting at a time
                self.report({'screen': out.node, 'action': 'decline', 'key': out.key})
                return
            self.node, self.call, self.peer = out.node, out.key, out.peer
            await self.send({'op': 'join', 'id': out.node[len(PREFIX):], 'call': out.key, 'video': bool(out.video)})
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
        self.node = self.call = self.peer = self.voice_in = None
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
            self.rows = message.get('list') or []
        elif message.get('call') != self.call or self.call is None:
            return                                 # the end of a call that is over here already
        elif op == 'live':
            self.report({'screen': self.node, 'action': 'answer', 'key': self.call})
        elif op == 'ended':
            LOG.info('Zoom: the meeting ended for this app (%s)', str(message.get('why') or 'no reason')[:100])
            self.report({'screen': self.node, 'action': 'end', 'key': self.call})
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
            self.ws, self.rows = None, []
        return ws


def source_for(feed, entity):
    """screen_source's guest: the picture of a meeting."""
    return MeetingSource(feed, entity)


screen_source.guests[PREFIX] = source_for
