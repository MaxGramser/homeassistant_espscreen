"""The door of the MCP server (docs/MCP.md): its port, who may come in, and telling Home Assistant that it is there.

Home Assistant finds the server through the Supervisor: the app announces its address and its key as the service `mcp`, Home
Assistant shows it as found, and a person adds it with one press. Home Assistant takes a key with such an announcement
from 2026.12 on. An older one would add the server without the key and could then use none of its tools, or, older still,
write an error in its log, so it is not told at all (FROM).

Who may ask: only the Supervisor's own network, on which Home Assistant and the apps are, and only with the key. The
port is not among the app's `ports`, so nothing outside the machine reaches it, and without a Supervisor (Docker) it is
not opened. The key is made once, kept in the app's own folder, and goes to the Supervisor and nowhere else: never into
an answer, an error or the log (tests/test_mcp_door.py)."""
import asyncio
import hmac
import ipaddress
import logging
import os
import re
import secrets

from aiohttp import ClientTimeout, web

import atomic
from mcp_server.protocol import MOST_BYTES, Protocol, failure, INVALID

LOG = logging.getLogger('screen_manager')
# aiohttp writes a broken request in its log with the line that was wrong, and that line may hold the key. What goes wrong
# in a request is said by `handle`, without its words.
SILENT = logging.getLogger('screen_manager.mcp_requests')
SILENT.addHandler(logging.NullHandler())
SILENT.propagate = False
PORT = 8097
PATH = '/mcp'
SUPERVISOR = 'http://supervisor'
# The network the Supervisor keeps for Home Assistant and the apps (supervisor/const.py DOCKER_NETWORK_MASK).
INSIDE = ipaddress.ip_network('172.30.32.0/23')
# The first Home Assistant whose MCP integration takes the key an app announces (components/mcp/config_flow.py).
FROM = (2026, 12)
# How long to wait before trying the Supervisor again, a little longer each time.
AGAIN = (10, 60, 300)
# How often to see whether an older Home Assistant was updated.
LATER = 60


def release(version):
    """(year, month) of a Home Assistant version such as 2026.12.0b3, or None for one that is not written so."""
    found = re.match(r'(\d{4})\.(\d{1,2})(?:\D|$)', str(version or ''))
    return (int(found[1]), int(found[2])) if found else None


def keep_key(path):
    """The key, made the first time."""
    kept = atomic.read_json(path, 1)
    if kept and isinstance(kept.get('key'), str) and len(kept['key']) >= 32:
        return kept['key']
    key = secrets.token_urlsafe(32)
    atomic.write_json(path, {'version': 1, 'key': key})
    return key


class Door:
    """`tools`: makes the list of tools; called when the door opens, so what goes wrong there stays here too. `ha`: the link with Home Assistant. `session`: the app's own aiohttp session, for the Supervisor. `inside`: the
    network that may ask (a test gives its own)."""

    def __init__(self, ha, session, tools, introduction, folder, version=None, inside=INSIDE, port=PORT, wait=asyncio.sleep):
        self.ha, self.session, self.folder = ha, session, folder
        self.speaks = lambda: Protocol(tools(), version, introduction)
        self.inside, self.port, self.wait = inside, port, wait
        self.key = None
        self.runner = None

    # ----- Who may come in

    def allowed(self, request):
        """None for a request that may go on, else the answer that turns it away."""
        try:
            address = ipaddress.ip_address(request.remote or '')
        except ValueError:
            address = None
        if address is None or address not in self.inside:
            return web.Response(status=403)
        # A browser says which page asks; no page has any business here (the specification's guard against DNS rebinding).
        if 'Origin' in request.headers:
            return web.Response(status=403)
        given = request.headers.get('Authorization', '')
        wanted = f'Bearer {self.key}'
        if not self.key or not hmac.compare_digest(given.encode('utf-8', 'surrogateescape'), wanted.encode()):
            return web.Response(status=401, headers={'WWW-Authenticate': 'Bearer'})
        return None

    async def handle(self, request):
        refusal = self.allowed(request)
        if refusal is not None:
            return refusal
        if request.method != 'POST':
            # No stream to listen to and no session to end: the specification's answer for both.
            return web.Response(status=405, headers={'Allow': 'POST'})
        if (request.content_length or 0) > MOST_BYTES:
            return web.json_response(failure(None, INVALID, 'The message is too large.'), status=413)
        try:
            response = await self.protocol.post(request)
        except (web.HTTPException, ConnectionError):
            raise
        except Exception as error:
            LOG.warning('MCP server: a request failed (%s)', type(error).__name__)
            return web.Response(status=500)
        response.headers['Cache-Control'] = 'no-store'
        return response

    def application(self):
        self.protocol = self.speaks()
        app = web.Application(client_max_size=MOST_BYTES)
        app.router.add_route('*', PATH, self.handle)
        return app

    # ----- The port

    async def open(self, host='0.0.0.0'):
        """Open the port; False when that is not possible, which turns the MCP server off and nothing else."""
        try:
            self.key = keep_key(self.folder / 'mcp-key.json')
            self.runner = web.AppRunner(self.application(), access_log=None, logger=SILENT)
            await self.runner.setup()
            await web.TCPSite(self.runner, host, self.port).start()
        except OSError as error:
            LOG.warning('MCP server: off, its port or its key could not be made (%s)', type(error).__name__)
            await self.close()
            return False
        return True

    async def close(self):
        runner, self.runner = self.runner, None
        if runner:
            await runner.cleanup()

    # ----- Telling Home Assistant

    async def run(self):
        """Open the door and tell Home Assistant. Whatever goes wrong here turns the MCP server off and nothing else."""
        try:
            await self.start()
        except Exception as error:
            LOG.warning('MCP server: off (%s)', type(error).__name__, exc_info=True)
            await self.close()

    async def start(self):
        """Once Home Assistant answers and its version is known: the port, then the announcement."""
        token = os.environ.get('SUPERVISOR_TOKEN', '')
        if not token:
            return
        told = False
        while not (self.ha.online and (release(self.ha.version) or (0, 0)) >= FROM):
            if self.ha.online and self.ha.version and not told:
                LOG.info('MCP server: off. An AI can work with your screens through Home Assistant from Home Assistant %d.%d on; '
                         'this one is %s.', *FROM, self.ha.version)
                told = True
            await self.wait(LATER if told else 5)   # Home Assistant may be updated while the app goes on running
        if not await self.open():
            return
        for pause in (*AGAIN, None):
            if await self.announce(token):
                return
            if pause is None:
                LOG.warning('MCP server: Home Assistant could not be told of it. Restart the app to try again.')
                await self.close()
                return
            await self.wait(pause)

    async def ask(self, method, path, token, **more):
        """One question to the Supervisor: its `data`. Raises when it refuses; the words of the Supervisor stay out of it."""
        async with self.session.request(method, SUPERVISOR + path, headers={'Authorization': f'Bearer {token}'},
                                        timeout=ClientTimeout(total=10), **more) as response:
            answer = await response.json()
            if response.status != 200 or answer.get('result') != 'ok':
                raise ConnectionError(f'answer {response.status}')
            return answer.get('data') or {}

    async def announce(self, token):
        try:
            host = (await self.ask('GET', '/addons/self/info', token)).get('hostname')
            if not isinstance(host, str) or not re.fullmatch(r'[a-z0-9][a-z0-9-]{0,62}', host):
                raise ConnectionError('no host name')
            # The Supervisor keeps one announcement per app and service: the same again changes nothing.
            await self.ask('POST', '/discovery', token, json={
                'service': 'mcp', 'config': {'url': f'http://{host}:{self.port}{PATH}', 'token': self.key}})
        except Exception as error:   # the Supervisor away or older: the app goes on without
            LOG.info('MCP server: the Supervisor did not take the announcement (%s)', type(error).__name__)
            return False
        LOG.info('MCP server: on, and Home Assistant knows of it (Settings, Devices & services, Discovered: Tessera)')
        return True
