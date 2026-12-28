#!/usr/bin/env python3
"""The Zoom bridge (docs/ZOOM.md): keeps a websocket to the Tessera app and runs the engine (engine.cpp) for the one
meeting a screen is in. It listens on nothing. Runs beside Docker, or in the engine's own container.

  bridge.py --app http://homeassistant.local:8098 --keys FOLDER [--only NUMBER ...] [--engine "docker run -i ..."]

FOLDER holds secrets.json (zoom_login.py wrote it) and bridge_key, the same text as tessera_zoom_key in Home Assistant's
configuration folder. The tokens go to the engine through its pipe, never on a command line. `--only` leaves every other
meeting of the account out: a test never opens a real one."""
import argparse
import asyncio
import base64
import fcntl
import hashlib
import hmac
import json
import logging
import os
import pathlib
import shlex
import time
from datetime import datetime

import aiohttp

LOG = logging.getLogger('zoom')
LIST_EVERY = 60          # seconds between two looks at the upcoming meetings
LIVE_EVERY = 15          # and at the ones that run now
AGAIN = 5                # seconds until the app is tried again
LEAVE = 8                # seconds an engine gets to leave the meeting by itself
PICTURE, VOICE = b'1', b'2'
DEEDS = ('pin', 'all', 'speaker', 'share', 'mute', 'unmute', 'mute_all', 'admit', 'lower', 'mic')   # engine.cpp, deed()


class Refused(Exception):
    """Zoom answered no. Holds the status and the path alone, never a token."""


def write_private(path, what):
    part = path.with_suffix('.part')
    part.unlink(missing_ok=True)
    with os.fdopen(os.open(part, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'w') as out:
        json.dump(what, out, indent=1)
    part.replace(path)


def basic(have):
    return 'Basic ' + base64.b64encode(f"{have['client_id']}:{have['client_secret']}".encode()).decode()


class Account:
    """The Zoom account: its tokens, renewed in secrets.json, its upcoming meetings and what the SDK needs to start one."""

    def __init__(self, folder, session):
        self.path, self.session = folder / 'secrets.json', session

    def have(self):
        """What is known of it, {} before it is set up."""
        try:
            return json.loads(self.path.read_text())
        except (OSError, ValueError):
            return {}

    def took(self, have, new):
        have = {**have, 'access_token': new['access_token'], 'refresh_token': new['refresh_token'],
                'expires_at': int(time.time()) + int(new['expires_in']) - 60}
        write_private(self.path, have)
        return have

    async def said(self, method, url, have, **more):
        """(status, answer) of Zoom to the app itself, an answer of no included."""
        async with self.session.request(method, url, headers={'Authorization': basic(have)}, timeout=aiohttp.ClientTimeout(total=20), **more) as answer:
            try:
                said = await answer.json(content_type=None)
            except ValueError:
                said = {}
            return answer.status, said if isinstance(said, dict) else {}

    async def ask(self, method, url, headers, form=None):
        async with self.session.request(method, url, headers=headers, data=form, timeout=aiohttp.ClientTimeout(total=20)) as answer:
            if answer.status != 200:
                raise Refused(f'Zoom answered {answer.status} for {answer.url.path}')
            return await answer.json()

    async def tokens(self):
        with open(self.path.with_suffix('.lock'), 'w') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            have = json.loads(self.path.read_text())
            if time.time() > have['expires_at']:
                have = self.took(have, await self.ask('POST', 'https://zoom.us/oauth/token', {'Authorization': basic(have)},
                                                      {'grant_type': 'refresh_token', 'refresh_token': have['refresh_token']}))
            return have

    async def get(self, path):
        have = await self.tokens()
        return await self.ask('GET', 'https://api.zoom.us/v2' + path, {'Authorization': f"Bearer {have['access_token']}"})

    async def meetings(self):
        return meetings_in(await self.get('/users/me/meetings?type=upcoming&page_size=100'))

    async def running(self):
        """The account's meetings somebody is in now."""
        return meetings_in(await self.get('/users/me/meetings?type=live&page_size=100'))

    async def start_of(self, number):
        """The engine's start message for one meeting."""
        zak, have = (await self.get('/users/me/zak'))['token'], await self.tokens()
        return '\n'.join([sdk_token(have, time.time()), zak, number, '', '']).encode()


def meetings_in(answer):
    return [{'id': str(row['id']), 'name': row.get('topic') or 'Zoom',
             'start': datetime.fromisoformat(row['start_time'].replace('Z', '+00:00')).timestamp()}
            for row in answer.get('meetings', []) if row.get('start_time')]


def with_running(rows, running):
    """The upcoming meetings with the running ones marked `live`; one that runs and is no longer upcoming is added."""
    live = {row['id']: row for row in running}
    marked = [{**row, 'live': True} if row['id'] in live else row for row in rows]
    known = {row['id'] for row in rows}
    return marked + [{**row, 'live': True} for number, row in live.items() if number not in known]


def sdk_token(have, now):
    b64 = lambda raw: base64.urlsafe_b64encode(raw).rstrip(b'=')  # noqa: E731
    begin = int(now) - 30
    body = b64(b'{"alg":"HS256","typ":"JWT"}') + b'.' + b64(json.dumps(
        {'appKey': have['client_id'], 'sdkKey': have['client_id'], 'iat': begin, 'exp': begin + 7200, 'tokenExp': begin + 7200}).encode())
    return (body + b'.' + b64(hmac.new(have['client_secret'].encode(), body, hashlib.sha256).digest())).decode()


def packed(kind, data=b''):
    return kind + len(data).to_bytes(4, 'big') + data


def people_of(text):
    """The engine's list of who is there: whether this screen is a host, the view, the rows."""
    first, *lines = text.split('\n')
    host, _, view = first.partition(' ')
    rows = []
    for line in lines:
        who, flags, name = (line.split(' ', 2) + ['', ''])[:3]
        if who.isdigit() and flags.isdigit():
            rows.append({'id': int(who), 'f': int(flags), 'n': name})
    return host == '1', view, rows


class Engine:
    """One run of engine.cpp: one meeting. `said(kind, data)` takes its messages."""

    def __init__(self, command, said):
        self.command, self.said, self.process, self.over = command, said, None, False

    async def run(self, start, camera, mic=True):
        self.process = await asyncio.create_subprocess_exec(*self.command, stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE)
        try:
            if self.over:
                return
            self.send(b'S', start)
            self.send(b'C', b'1' if camera else b'0')
            self.send(b'D', b'mic 1' if mic else b'mic 0')
            while True:
                head = await self.process.stdout.readexactly(5)
                await self.said(head[:1], await self.process.stdout.readexactly(int.from_bytes(head[1:], 'big')))
        except asyncio.IncompleteReadError:
            pass
        finally:
            self.over = True
            self.process.stdin.close()   # an engine without its pipe leaves the meeting
            try:
                await asyncio.wait_for(self.process.wait(), LEAVE)
            except asyncio.TimeoutError:
                self.process.kill()
                await self.process.wait()

    def send(self, kind, data=b''):
        if self.process is None or self.process.stdin.is_closing():
            return
        # Pictures never queue up behind a slow engine; a voice may, for a moment.
        waiting = self.process.stdin.transport.get_write_buffer_size()
        if waiting > (0 if kind == PICTURE else 262144):
            return
        self.process.stdin.write(packed(kind, data))

    def leave(self):
        self.over = True
        self.send(b'Q')


class Bridge:
    def __init__(self, account, command, only=None):
        """`only`: the numbers of the meetings that may show and open, None for all of the account's."""
        self.account, self.command, self.only = account, command, None if only is None else set(only)
        self.rows, self.problem, self.look = [], None, asyncio.Event()
        self.ws = self.engine = self.call = self.task = None
        self.camera, self.counts = False, {}

    async def tell(self, **message):
        if self.ws is not None and not self.ws.closed:
            await self.ws.send_str(json.dumps(message))

    async def listing(self):
        rows, looked = [], None
        while True:
            anew = self.look.is_set()
            self.look.clear()
            try:
                if not self.account.have().get('refresh_token'):
                    self.rows, looked = [], None
                else:
                    if anew or looked is None or time.monotonic() - looked >= LIST_EVERY:
                        rows, looked = await self.account.meetings(), time.monotonic()
                    self.rows = with_running(rows, await self.account.running())
                self.problem = None
                await self.tell(op='meetings', list=[row for row in self.rows if self.only is None or row['id'] in self.only])
            except (Refused, aiohttp.ClientError, asyncio.TimeoutError, OSError, KeyError, ValueError) as err:
                self.problem = 'account_refused' if isinstance(err, Refused) else 'zoom_away'
                LOG.warning('The meetings could not be read: %s', err if isinstance(err, Refused) else type(err).__name__)
            try:
                await asyncio.wait_for(self.look.wait(), LIVE_EVERY)   # sooner when the setup page changed something
            except asyncio.TimeoutError:
                pass

    async def join(self, number, call, mic=True):
        why = 'the engine stopped'

        async def said(kind, data):
            nonlocal why
            self.counts[kind] = self.counts.get(kind, 0) + 1
            if kind in (PICTURE, VOICE):
                if self.ws is not None and not self.ws.closed:
                    await self.ws.send_bytes((b'\x01' if kind == PICTURE else b'\x02') + data)
            elif kind == b'L':
                await self.tell(op='live', call=call)
            elif kind == b'N':
                await self.tell(op='speaker', call=call, name=data.decode('utf-8', 'replace'))
            elif kind == b'P':
                host, view, rows = people_of(data.decode('utf-8', 'replace'))
                await self.tell(op='people', call=call, host=host, view=view, list=rows)
            elif kind == b'E':
                why = data.decode('utf-8', 'replace')
        engine = self.engine = Engine(self.command, said)
        began, self.counts = time.monotonic(), {}
        try:
            if self.only is not None and number not in self.only:
                why = 'not a meeting this bridge may open'
                return
            await engine.run(await self.account.start_of(number), self.camera, mic)
        except (Refused, aiohttp.ClientError, asyncio.TimeoutError, OSError, KeyError, ValueError) as err:
            why = str(err) if isinstance(err, Refused) else type(err).__name__
        finally:
            seconds = max(1, time.monotonic() - began)
            LOG.info('Call over (%s) after %.0f s: from Zoom %d pictures, %d parts of voice; from the screen %d and %d', why, seconds,
                     *(self.counts.get(each, 0) for each in (PICTURE, VOICE, b'p', b'v')))
            if self.engine is engine:
                self.engine = None
                with_call, self.call = self.call, None
                if with_call == call:
                    try:
                        await self.tell(op='ended', call=call, why=why)
                    except (ConnectionError, RuntimeError):
                        pass

    async def leave(self):
        engine, task, self.call = self.engine, self.task, None
        if engine is not None:
            engine.leave()
        if task is not None:
            await asyncio.gather(task, return_exceptions=True)

    async def text(self, message):
        op = message.get('op')
        if op == 'join':
            await self.leave()
            self.camera, self.call = bool(message.get('video')), message['call']
            self.task = asyncio.create_task(self.join(str(message['id']), message['call'], message.get('mic') is not False))
        elif op == 'leave' and message.get('call') == self.call:
            self.call = None
            if self.engine is not None:
                self.engine.leave()
        elif op == 'camera':
            self.camera = bool(message.get('on'))
            if self.engine is not None:
                self.engine.send(b'C', b'1' if self.camera else b'0')
        elif op == 'tap' and message.get('call') == self.call and self.engine is not None:
            self.engine.send(b'T', f"{int(message['x'])} {int(message['y'])}".encode())

        elif op == 'do' and message.get('call') == self.call and self.engine is not None and message.get('what') in DEEDS:
            self.engine.send(b'D', f"{message['what']} {int(message.get('who') or 0)}".encode())

    async def binary(self, data):
        if self.engine is not None and len(data) > 1:
            picture = data[0] == 1
            what = b'p' if picture else b'v'
            self.counts[what] = self.counts.get(what, 0) + 1
            self.engine.send(PICTURE if picture else VOICE, data[1:])

    async def run(self, session, app, key):
        listing, away = asyncio.create_task(self.listing()), None
        while True:
            if not self.account.have().get('refresh_token'):
                await asyncio.sleep(1)            # signed in nowhere: the app's one place is for a bridge that is
                continue
            try:
                async with session.ws_connect(app.rstrip('/') + '/zoom/bridge', headers={'X-Tessera-Key': key}, heartbeat=10,
                                              max_msg_size=1024 * 1024) as self.ws:
                    LOG.info('Connected to the app')
                    away = None
                    self.look.set()
                    async for message in self.ws:
                        if message.type == aiohttp.WSMsgType.BINARY:
                            await self.binary(message.data)
                        elif message.type == aiohttp.WSMsgType.TEXT:
                            await self.text(json.loads(message.data))
            except (aiohttp.ClientError, asyncio.TimeoutError, OSError) as err:
                now = getattr(err, 'status', None) or type(err).__name__
                if now != away:                   # once, not at every try
                    LOG.info('The app is not there: %s', 'another bridge is connected' if now == 409 else now)
                away = now
            finally:
                if listing.done():
                    listing = asyncio.create_task(self.listing())
                await self.leave()        # nobody watches any more: out of the meeting
                self.ws = None
            await asyncio.sleep(AGAIN)


async def at_home(app, command, data=pathlib.Path('/data')):
    """As a Home Assistant app: with its own page (setup.py), which makes everything it needs."""
    from setup import Setup, pairing_key
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(message)s')
    async with aiohttp.ClientSession() as session:
        bridge = Bridge(Account(data, session), command)
        setup = Setup(data, bridge, session)
        only = setup.kept().get('only')
        bridge.only = None if only is None else set(only)
        await setup.serve(8099)
        await bridge.run(session, app, pairing_key(pathlib.Path('/homeassistant/tessera_zoom_key')))


async def main():
    parser = argparse.ArgumentParser(description='Zoom meetings for Tessera screens')
    parser.add_argument('--app')
    parser.add_argument('--keys', type=pathlib.Path)
    parser.add_argument('--only', nargs='*', default=[])
    parser.add_argument('--engine', default='bash /src/run.sh')
    parser.add_argument('--options', type=pathlib.Path, help='as a Home Assistant app: its options, instead of the ones above')
    given = parser.parse_args()
    if given.options:
        return await at_home(json.loads(given.options.read_text())['app'], shlex.split(given.engine))
    if not given.app or not given.keys:
        parser.error('--app and --keys are needed')
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(message)s')
    async with aiohttp.ClientSession() as session:
        bridge = Bridge(Account(given.keys, session), shlex.split(given.engine), given.only or None)
        await bridge.run(session, given.app, (given.keys / 'bridge_key').read_text().strip())


if __name__ == '__main__':
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
