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
AGAIN = 5                # seconds until the app is tried again
LEAVE = 8                # seconds an engine gets to leave the meeting by itself
PICTURE, VOICE = b'1', b'2'


class Refused(Exception):
    """Zoom answered no. Holds the status and the path alone, never a token."""


class Account:
    """The Zoom account: its tokens, renewed in secrets.json, its upcoming meetings and what the SDK needs to start one."""

    def __init__(self, folder, session):
        self.path, self.session = folder / 'secrets.json', session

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
                basic = base64.b64encode(f"{have['client_id']}:{have['client_secret']}".encode()).decode()
                new = await self.ask('POST', 'https://zoom.us/oauth/token', {'Authorization': f'Basic {basic}'},
                                     {'grant_type': 'refresh_token', 'refresh_token': have['refresh_token']})
                have.update(access_token=new['access_token'], refresh_token=new['refresh_token'],
                            expires_at=int(time.time()) + int(new['expires_in']) - 60)
                part = self.path.with_suffix('.part')
                part.unlink(missing_ok=True)
                with os.fdopen(os.open(part, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'w') as out:
                    json.dump(have, out, indent=1)
                part.replace(self.path)
            return have

    async def get(self, path):
        have = await self.tokens()
        return await self.ask('GET', 'https://api.zoom.us/v2' + path, {'Authorization': f"Bearer {have['access_token']}"})

    async def meetings(self):
        rows = (await self.get('/users/me/meetings?type=upcoming&page_size=100')).get('meetings', [])
        return [{'id': str(row['id']), 'name': row.get('topic') or 'Zoom',
                 'start': datetime.fromisoformat(row['start_time'].replace('Z', '+00:00')).timestamp()}
                for row in rows if row.get('start_time')]

    async def start_of(self, number):
        """The engine's start message for one meeting."""
        zak, have = (await self.get('/users/me/zak'))['token'], await self.tokens()
        return '\n'.join([sdk_token(have, time.time()), zak, number, '', '']).encode()


def sdk_token(have, now):
    b64 = lambda raw: base64.urlsafe_b64encode(raw).rstrip(b'=')  # noqa: E731
    begin = int(now) - 30
    body = b64(b'{"alg":"HS256","typ":"JWT"}') + b'.' + b64(json.dumps(
        {'appKey': have['client_id'], 'sdkKey': have['client_id'], 'iat': begin, 'exp': begin + 7200, 'tokenExp': begin + 7200}).encode())
    return (body + b'.' + b64(hmac.new(have['client_secret'].encode(), body, hashlib.sha256).digest())).decode()


def packed(kind, data=b''):
    return kind + len(data).to_bytes(4, 'big') + data


class Engine:
    """One run of engine.cpp: one meeting. `said(kind, data)` takes its messages."""

    def __init__(self, command, said):
        self.command, self.said, self.process, self.over = command, said, None, False

    async def run(self, start, camera):
        self.process = await asyncio.create_subprocess_exec(*self.command, stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE)
        try:
            if self.over:
                return
            self.send(b'S', start)
            self.send(b'C', b'1' if camera else b'0')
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
    def __init__(self, account, command, only=()):
        self.account, self.command, self.only = account, command, set(only)
        self.ws = self.engine = self.call = self.task = None
        self.camera, self.counts = False, {}

    async def tell(self, **message):
        if self.ws is not None and not self.ws.closed:
            await self.ws.send_str(json.dumps(message))

    async def listing(self):
        while True:
            try:
                rows = await self.account.meetings()
                await self.tell(op='meetings', list=[row for row in rows if not self.only or row['id'] in self.only])
            except (Refused, aiohttp.ClientError, asyncio.TimeoutError, OSError, KeyError, ValueError) as err:
                LOG.warning('The meetings could not be read: %s', err if isinstance(err, Refused) else type(err).__name__)
            await asyncio.sleep(LIST_EVERY)

    async def join(self, number, call):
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
            elif kind == b'E':
                why = data.decode('utf-8', 'replace')
        engine = self.engine = Engine(self.command, said)
        began, self.counts = time.monotonic(), {}
        try:
            if self.only and number not in self.only:
                why = 'not a meeting this bridge may open'
                return
            await engine.run(await self.account.start_of(number), self.camera)
        except (Refused, aiohttp.ClientError, asyncio.TimeoutError, OSError) as err:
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
            self.task = asyncio.create_task(self.join(str(message['id']), message['call']))
        elif op == 'leave' and message.get('call') == self.call:
            self.call = None
            if self.engine is not None:
                self.engine.leave()
        elif op == 'camera':
            self.camera = bool(message.get('on'))
            if self.engine is not None:
                self.engine.send(b'C', b'1' if self.camera else b'0')

    async def binary(self, data):
        if self.engine is not None and len(data) > 1:
            picture = data[0] == 1
            what = b'p' if picture else b'v'
            self.counts[what] = self.counts.get(what, 0) + 1
            self.engine.send(PICTURE if picture else VOICE, data[1:])

    async def run(self, session, app, key):
        while True:
            listing = None
            try:
                async with session.ws_connect(app.rstrip('/') + '/zoom/bridge', headers={'X-Tessera-Key': key}, heartbeat=10,
                                              max_msg_size=1024 * 1024) as self.ws:
                    LOG.info('Connected to the app')
                    listing = asyncio.create_task(self.listing())
                    async for message in self.ws:
                        if message.type == aiohttp.WSMsgType.BINARY:
                            await self.binary(message.data)
                        elif message.type == aiohttp.WSMsgType.TEXT:
                            await self.text(json.loads(message.data))
            except (aiohttp.ClientError, asyncio.TimeoutError, OSError) as err:
                LOG.info('The app is not there: %s', getattr(err, 'status', None) or type(err).__name__)
            finally:
                if listing is not None:
                    listing.cancel()
                await self.leave()        # nobody watches any more: out of the meeting
                self.ws = None
            await asyncio.sleep(AGAIN)


async def main():
    parser = argparse.ArgumentParser(description='Zoom meetings for Tessera screens')
    parser.add_argument('--app')
    parser.add_argument('--keys', type=pathlib.Path)
    parser.add_argument('--only', nargs='*', default=[])
    parser.add_argument('--engine', default='bash /src/run.sh')
    parser.add_argument('--options', type=pathlib.Path, help='as a Home Assistant app: its options, instead of the ones above')
    given = parser.parse_args()
    if given.options:
        options = json.loads(given.options.read_text())
        given.app, given.only, given.keys = options['app'], options.get('only') or [], pathlib.Path('/config')
    elif not given.app or not given.keys:
        parser.error('--app and --keys are needed')
    key = pathlib.Path('/homeassistant/tessera_zoom_key') if given.options else given.keys / 'bridge_key'
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(message)s')
    async with aiohttp.ClientSession() as session:
        bridge = Bridge(Account(given.keys, session), shlex.split(given.engine), given.only)
        await bridge.run(session, given.app, key.read_text().strip())


if __name__ == '__main__':
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
