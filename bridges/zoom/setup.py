"""The bridge's own page in Home Assistant (docs/ZOOM.md, "On Home Assistant"): it walks its owner through making a Zoom app,
adding Zoom's SDK and signing in, and says how it stands. Only Home Assistant's own proxy may reach it (ingress), so who
may open it is Home Assistant's to say. It never hands a secret or a token back to the page.

In its data folder: secrets.json (the Zoom app's two codes and the account's tokens), settings.json (which meetings may
show), sdk/ and engine/ (Zoom's SDK as its owner downloaded it, and the engine built with it; left out of backups)."""
import asyncio
import hashlib
import json
import logging
import os
import pathlib
import platform
import re
import secrets
import shutil
import tarfile
import time
from urllib.parse import urlparse

import aiohttp
from aiohttp import web

from bridge import Engine, sdk_token, write_private

LOG = logging.getLogger('zoom')
HERE = pathlib.Path(__file__).resolve().parent
PROXY = '172.30.32.2'            # Home Assistant's ingress, the only one that is let in
PART, MOST = 8 * 1024 * 1024, 1024 * 1024 * 1024   # the SDK comes in parts, since proxies refuse one large upload
OLDEST = (7, 2)                  # before it the arm64 SDK never answers a sign-in (docs/ZOOM.md)
CHIP = {'aarch64': 'arm64', 'arm64': 'arm64', 'x86_64': 'x86_64', 'AMD64': 'x86_64'}.get(platform.machine(), platform.machine())
GRANT = 'urn:ietf:params:oauth:grant-type:device_code'


class Wrong(Exception):
    """Something its owner can put right: the page shows this word in its own language."""


def source():
    """Which engine this app builds: another one after an update of the app."""
    return hashlib.sha256(b''.join((HERE / name).read_bytes() for name in ('engine.cpp', 'mosaic.h', 'words.h', 'run.sh'))).hexdigest()


def zooms_own(link):
    where = urlparse(link)
    return where.scheme == 'https' and (where.hostname == 'zoom.us' or (where.hostname or '').endswith('.zoom.us'))


def unpack(archive, folder, chip):
    """This chip's half of Zoom's Linux SDK, out of the archive as downloaded. Returns its version."""
    fresh = folder.with_name('sdk.new')
    shutil.rmtree(fresh, ignore_errors=True)
    fresh.mkdir(parents=True)
    version = ''
    try:
        with tarfile.open(archive, 'r:*') as pack:
            for item in pack:
                parts = pathlib.PurePosixPath(item.name).parts
                found = re.search(r'(\d+)\.(\d+)\.(\d+)\.(\d+)', parts[0] if parts else '')
                if found:
                    version = found.group(0)
                    if tuple(int(n) for n in found.groups()[:2]) < OLDEST:
                        raise Wrong('sdk_old')
                if len(parts) < 3 or parts[1] != chip:
                    continue
                item.name = '/'.join(parts[2:])
                pack.extract(item, fresh, filter='data')
    except (tarfile.TarError, EOFError, OSError, ValueError) as err:
        if isinstance(err, OSError) and err.errno == 28:
            raise Wrong('disk_full') from err
        raise Wrong('sdk_broken') from err
    if not version or not (fresh / 'libmeetingsdk.so').is_file() or not (fresh / 'h').is_dir():
        raise Wrong('sdk_other')
    shutil.rmtree(folder, ignore_errors=True)
    fresh.replace(folder)
    return version


class Setup:
    def __init__(self, data, bridge, session, run=('bash', '/src/run.sh')):
        self.data, self.bridge, self.session, self.run = data, bridge, session, list(run)
        self.sdk, self.login, self.check = {'state': 'none'}, {'state': 'none'}, {'state': 'none'}
        self.jobs = {}
        if (data / 'engine' / 'engine').is_file():
            self.sdk = {'state': 'ready', 'version': self.kept().get('sdk', '')}

    # What is kept -------------------------------------------------------------------------------------------------------
    def kept(self):
        try:
            return json.loads((self.data / 'settings.json').read_text())
        except (OSError, ValueError):
            return {}

    def keep(self, **what):
        write_private(self.data / 'settings.json', {**self.kept(), **what})

    def job(self, name, work):
        """One of each at a time; a new one ends the one before."""
        if name in self.jobs:
            self.jobs[name].cancel()
        self.jobs[name] = asyncio.create_task(work)

    # The page's questions ----------------------------------------------------------------------------------------------
    def status(self):
        have, bridge = self.bridge.account.have(), self.bridge
        return {'chip': CHIP, 'app': bool(have.get('client_id')), 'client_id': have.get('client_id', ''), 'sdk': self.sdk,
                'login': {'state': 'done'} if have.get('refresh_token') else self.login, 'check': self.check,
                'tessera': bridge.ws is not None and not bridge.ws.closed, 'meeting': bridge.call is not None,
                'meetings': sorted(bridge.rows, key=lambda row: row['start']), 'problem': bridge.problem,
                'only': sorted(bridge.only) if bridge.only is not None else None}

    async def set_app(self, body):
        number, secret = str(body.get('id', '')).strip(), str(body.get('secret', '')).strip()
        if not re.fullmatch(r'[\w-]{10,64}', number) or not re.fullmatch(r'[\w-]{16,128}', secret):
            raise Wrong('codes_shape')
        # Zoom says at once whether the two codes belong together and codes on a device are on.
        await self.device_code({'client_id': number, 'client_secret': secret})
        write_private(self.bridge.account.path, {'client_id': number, 'client_secret': secret})
        self.bridge.rows, self.login, self.check = [], {'state': 'none'}, {'state': 'none'}

    async def device_code(self, have):
        try:
            status, said = await self.bridge.account.said('POST', 'https://zoom.us/oauth/devicecode', have, params={'client_id': have['client_id']})
        except (aiohttp.ClientError, asyncio.TimeoutError) as err:
            raise Wrong('zoom_away') from err
        link = said.get('verification_uri_complete') or said.get('verification_uri') or ''
        if status != 200 or 'device_code' not in said:
            LOG.warning('Zoom gave no code: %s %s', status, str(said.get('error', ''))[:60])
            raise Wrong('codes_refused')
        if not zooms_own(link):
            raise Wrong('codes_refused')
        return said, link

    async def start_login(self, _):
        have = self.bridge.account.have()
        if not have.get('client_id'):
            raise Wrong('codes_first')
        said, link = await self.device_code(have)
        self.login = {'state': 'waiting', 'code': said['user_code'], 'link': link}
        self.job('login', self.wait_login(have, said))

    async def wait_login(self, have, asked):
        pause, until = int(asked.get('interval', 5)), time.monotonic() + int(asked.get('expires_in', 900))
        while time.monotonic() < until:
            await asyncio.sleep(pause)
            try:
                _, said = await self.bridge.account.said('POST', 'https://zoom.us/oauth/token', have,
                                                         data={'grant_type': GRANT, 'device_code': asked['device_code']})
            except (aiohttp.ClientError, asyncio.TimeoutError):
                continue
            if 'access_token' in said:
                self.bridge.account.took(have, said)
                self.login = {'state': 'none'}
                self.bridge.look.set()
                self.job('check', self.try_out())
                return
            why = f"{said.get('error', '')} {said.get('reason', '')}".lower()
            if 'slow_down' in why:
                pause += 5
            elif 'pending' not in why:
                self.login = {'state': 'error', 'why': 'login_refused'}
                return
        self.login = {'state': 'error', 'why': 'login_late'}

    async def disconnect(self, _):
        """Out of the account: Zoom forgets the tokens, and so does this machine. The app's two codes stay."""
        await self.bridge.leave()
        have = self.bridge.account.have()
        if have.get('refresh_token'):
            try:
                await self.bridge.account.said('POST', 'https://zoom.us/oauth/revoke', have, data={'token': have['access_token']})
            except (aiohttp.ClientError, asyncio.TimeoutError):
                pass
            write_private(self.bridge.account.path, {key: have[key] for key in ('client_id', 'client_secret')})
        if self.bridge.ws is not None:
            await self.bridge.ws.close()
        self.bridge.rows, self.login, self.check = [], {'state': 'none'}, {'state': 'none'}
        self.bridge.look.set()

    async def set_only(self, body):
        only = body.get('only')
        if only is not None and not (isinstance(only, list) and all(re.fullmatch(r'\d{9,12}', str(n)) for n in only)):
            raise Wrong('codes_shape')
        self.bridge.only = None if only is None else {str(n) for n in only}
        self.keep(only=only)
        self.bridge.look.set()

    # Zoom's SDK --------------------------------------------------------------------------------------------------------
    async def take_part(self, request):
        """The archive, a part at a time and in order: the first one begins it anew."""
        at, size = int(request.query['at']), int(request.query['size'])
        path = self.data / 'upload.part'
        if self.sdk['state'] in ('unpacking', 'building'):
            raise Wrong('busy')
        if not 0 < size <= MOST or not 0 <= at < size:
            raise Wrong('sdk_other')
        if at == 0:
            path.unlink(missing_ok=True)
            if shutil.disk_usage(self.data).free < size * 3 + 300 * 1024 * 1024:
                raise Wrong('disk_full')
        have = path.stat().st_size if path.exists() else 0
        if have != at:
            raise Wrong('sdk_again')
        data = await request.read()
        if not data or at + len(data) > size:
            raise Wrong('sdk_again')
        with open(path, 'ab') as out:
            await asyncio.get_running_loop().run_in_executor(None, out.write, data)
        if at + len(data) == size:
            self.sdk = {'state': 'unpacking'}
            self.job('sdk', self.build(path))

    def renew(self):
        """After an update of the app: the engine again, with the SDK that is here."""
        if self.sdk['state'] == 'ready' and self.kept().get('engine') != source() and (self.data / 'sdk' / 'libmeetingsdk.so').is_file():
            self.sdk = {'state': 'building', 'version': self.sdk['version']}
            self.job('sdk', self.build())

    async def build(self, archive=None):
        try:
            await self.bridge.leave()
            version = self.sdk.get('version', '') if archive is None else \
                await asyncio.get_running_loop().run_in_executor(None, unpack, archive, self.data / 'sdk', CHIP)
            self.sdk = {'state': 'building', 'version': version}
            (self.data / 'engine').mkdir(exist_ok=True)
            maker = await asyncio.create_subprocess_exec(*self.run, 'build', stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT)
            said, _ = await maker.communicate()
            if maker.returncode or not (self.data / 'engine' / 'engine').is_file():
                LOG.warning('The engine was not built:\n%s', said.decode('utf-8', 'replace')[-2000:])
                raise Wrong('build_failed')
            self.keep(sdk=version, engine=source())
            self.sdk = {'state': 'ready', 'version': version}
            LOG.info('The engine is built with Zoom\'s SDK %s', version)
            if self.bridge.account.have().get('refresh_token'):
                self.job('check', self.try_out())
        except Wrong as err:
            self.sdk = {'state': 'error', 'why': str(err)}
        except Exception:  # noqa: BLE001 - whatever it was, the page must not wait forever
            LOG.exception('The SDK could not be set up')
            self.sdk = {'state': 'error', 'why': 'build_failed'}
        finally:
            if archive is not None:
                archive.unlink(missing_ok=True)

    async def try_out(self, _=None):
        """Signs the SDK in without opening a meeting: whether Zoom answers this machine at all."""
        if self.sdk['state'] != 'ready' or not self.bridge.account.have().get('client_id') or self.bridge.call is not None:
            return
        self.check = {'state': 'busy'}
        why = ''

        async def said(kind, data):
            nonlocal why
            if kind == b'E':
                why = data.decode('utf-8', 'replace')
        engine = Engine(self.bridge.command, said)
        try:
            await asyncio.wait_for(engine.run('\n'.join([sdk_token(self.bridge.account.have(), time.time()), '', '', '', '']).encode(), False), 45)
        except (asyncio.TimeoutError, OSError):
            why = 'no answer'
        self.check = {'state': 'good'} if why == 'signed in' else {'state': 'error', 'why': 'check_failed'}
        LOG.info('Signing in to Zoom from here: %s', why or 'the engine stopped')

    # The page ----------------------------------------------------------------------------------------------------------
    def app(self, allowed=(PROXY,)):
        @web.middleware
        async def guard(request, handler):
            if request.remote not in allowed:
                return web.Response(status=403)
            # A page of another site can send a form here with Home Assistant's cookie, but not with a header of its own.
            if request.method != 'GET' and request.headers.get('X-Tessera') != '1':
                return web.Response(status=403)
            try:
                return await handler(request)
            except Wrong as err:
                return web.json_response({'why': str(err)}, status=400)
            except (KeyError, ValueError, TypeError):
                return web.json_response({'why': 'codes_shape'}, status=400)

        def does(work):
            async def handler(request):
                await work(await request.json() if request.can_read_body else {})
                return web.json_response(self.status())
            return handler

        async def part(request):
            await self.take_part(request)
            return web.json_response({'sdk': self.sdk})

        async def recheck(_):
            self.job('check', self.try_out())

        async def page(_):
            return web.FileResponse(HERE / 'setup.html', headers={'Cache-Control': 'no-store'})

        async def manifest(_):
            return web.FileResponse(HERE / 'manifest.json', headers={'Content-Disposition': 'attachment; filename="tessera-zoom-app.json"'})

        async def status(_):
            return web.json_response(self.status())
        app = web.Application(middlewares=[guard], client_max_size=PART + 1024)
        app.add_routes([web.get('/', page), web.get('/manifest', manifest), web.get('/status', status), web.post('/part', part),
                        web.post('/app', does(self.set_app)), web.post('/login', does(self.start_login)), web.post('/only', does(self.set_only)),
                        web.post('/disconnect', does(self.disconnect)), web.post('/check', does(recheck))])
        return app

    async def serve(self, port, allowed=(PROXY,)):
        runner = web.AppRunner(self.app(allowed), access_log=None)
        await runner.setup()
        await web.TCPSite(runner, '0.0.0.0', port).start()
        self.renew()
        return runner


def pairing_key(path):
    """The key that lets this bridge into Tessera, made when there is none: Tessera reads the same file."""
    if not path.is_file():
        with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'w') as out:
            out.write(secrets.token_urlsafe(48))
    return path.read_text().strip()
