"""The build servers this app is paired with: what is stored of them, pairing one more, and which of them builds.
tests/test_build_servers.py, tests/test_build_server.py"""
import asyncio
import contextlib
import logging
from pathlib import Path
import re
import secrets
import time

import aiohttp

import atomic
from build_server.choice import choose
from build_server.identity import esphome_version, fingerprint, pin_of
from build_server.link import handshake, NoiseConnection, STEP_SECONDS
from build_server.server import BuildServer, FRAME_MAX, row_of
from build_server.words import host_of, port_of, Refused, text_of, url_of, version_of

LOG = logging.getLogger('screen_manager')


class BuildServers:
    """Every paired server, under this app's one name and key: a server knows the app by them, so they are shared.

    Stored in /data (build-server.json and this app's own key, build-server.key), never in a backup's way: a restored
    app pairs again. Up to 0.4.140 the file held one `server` (storage version 1), which is read as the first of the list.
    `view` is what the page shows (the live inventory's `build_servers`)."""

    VERSION = 2

    def __init__(self, folder, changed=lambda: None, version=None):
        self.path, self.key_path = Path(folder) / 'build-server.json', Path(folder) / 'build-server.key'
        self.changed_cb = changed
        self.esphome = esphome_version() if version is None else version
        raw = atomic.read_json(self.path, (1, self.VERSION)) or {}
        # Random from its first character: the server names its folder for this app by the first eight (dir_id there).
        self.id = raw.get('id') if isinstance(raw.get('id'), str) and re.fullmatch(r'[A-Za-z0-9_-]{8,64}', raw['id']) else \
            secrets.token_hex(16)
        # Whether a build comes back with its debug information, for reading a crash (bundle.PACK_FLAG). Off, the server
        # leaves it out.
        self.symbols = raw.get('symbols') is True
        rows = raw.get('servers') if isinstance(raw.get('servers'), list) else []
        # What a version 1 file held, kept beside the new one with the first save (docs/RELEASING.md).
        self.before = raw if raw.get('version') == 1 else None
        if self.before and isinstance(raw.get('server'), dict):
            rows = [{**raw['server'], 'enabled': raw.get('enabled'), 'last': raw.get('last')}]
        # In the person's order: the first that can builds (choice.py).
        self.servers = [BuildServer(self, row) for row in map(row_of, rows) if row]
        # Whether this machine builds when no server can. Off, a build waits for one.
        self.here = raw.get('here') is not False
        self._keep_one_on()
        self.previewed = {}       # (host, port) -> the server's pin, from the preview the person checked
        # Gives (name, address) of the devices on the network (home_assistant/neighbours.py); None on its own (a test).
        self.neighbours = None
        # Per profile the bundle a server built last, its images and when: an update builds, then installs, the same
        # YAML, and the second asks no server anything when nothing changed. A YAML whose ref may move (follows_branch)
        # is the same YAML after a push too, so its build is taken again only within the same update.
        self.built = {}
        self._private = None
        self.rev = int(time.time() * 1000)   # from the start time: a restarted app never counts below an open page

    # ---- what is stored ----
    def save(self):
        if self.before:
            atomic.write_json(self.path.with_name('build-server.v1.backup.json'), self.before)
            self.before = None
        atomic.write_json(self.path, {'version': self.VERSION, 'id': self.id, 'symbols': self.symbols, 'here': self.here,
                                      'servers': [server.row for server in self.servers]})

    @property
    def private(self):
        """This app's own key for the links, made once: every server knows this app by it."""
        if self._private is None:
            try:
                text = self.key_path.read_text().strip()
                data = bytes.fromhex(text) if len(text) == 64 else None
            except (OSError, ValueError):
                data = None
            if data is None:
                data = secrets.token_bytes(32)
                atomic.write_text(self.key_path, data.hex(), 0o600)
            self._private = data
        return self._private

    @property
    def pin(self):
        """This app's own fingerprint, which a server shows when the person accepts it."""
        if NoiseConnection is None:
            return ''
        if getattr(self, '_pin', None) is None:
            from noise.backends.default.keypairs import KeyPair25519
            self._pin = pin_of(bytes(KeyPair25519.from_private_bytes(self.private).public_bytes))
        return self._pin

    def changed(self):
        # A number that only grows: the page keeps the newest of what an answer and the live stream bring it.
        self.rev += 1
        with contextlib.suppress(Exception):
            self.changed_cb()

    # ---- for the page ----
    def view(self):
        own = self.pin
        return {'rev': self.rev, 'available': NoiseConnection is not None, 'esphome': self.esphome,
                'own': {'pin': own, 'emoji': [{'emoji': e, 'name': n} for e, n in fingerprint(own)] if own else []},
                'servers': [server.view() for server in self.servers],
                'here': self.here, 'symbols': self.symbols, 'kept': self.kept_symbols()}

    def symbols_of(self, stem):
        """The ELF kept of the last build of build/<stem> on a server; None without one."""
        path = self.path.parent / 'build' / stem / 'server' / 'build' / 'firmware.elf'
        return path if re.fullmatch(r'[A-Za-z0-9_-][A-Za-z0-9_.-]*', stem) and path.is_file() else None

    def kept_symbols(self):
        """[{'name', 'bytes'}]: the screens whose last build on a server left its debug information here."""
        found = []
        for path in sorted((self.path.parent / 'build').glob('*/server/build/firmware.elf')):
            with contextlib.suppress(OSError):
                found.append({'name': path.parents[2].name, 'bytes': path.stat().st_size})
        return found

    def set_symbols(self, symbols):
        self.symbols = symbols
        self.save()
        self.changed()
        return self.view()

    def set_order(self, order):
        """The servers in the person's order, by their ids; one that is not named keeps its place behind those."""
        place = {number: index for index, number in enumerate(order)}
        self.servers.sort(key=lambda server: place.get(server.id, len(place)))
        self.save()
        self.changed()
        return self.view()

    # ---- which server builds ----
    def find(self, number):
        return next((server for server in self.servers if server.id == number), None)

    def named(self, number):
        server = self.find(number)
        if server is None:
            raise Refused('gone')
        return server

    def wanted(self):
        """Whether builds go to a server first: one is on, and paired."""
        return any(server.wanted() for server in self.servers)

    def choose(self, tried=(), taken=()):
        """Where a build goes now (choice.choose). `taken`: the servers a build of this app is on."""
        return choose([server.seen(server.id in taken) for server in self.servers], self.here, tried)

    # ---- pairing ----
    async def one_shot(self, host, port, intent, details=None, expect=None, seconds=STEP_SECONDS + 5):
        timeout = aiohttp.ClientTimeout(total=seconds, sock_connect=STEP_SECONDS)
        try:
            async with aiohttp.ClientSession(timeout=timeout) as http, \
                    http.ws_connect(url_of(host, port), max_msg_size=FRAME_MAX, autoping=True) as ws:
                return await handshake(ws, self.private, intent, details, expect)
        except Refused:
            raise
        except aiohttp.WSServerHandshakeError as error:
            # Something answers there over HTTP, but not with the build server's WebSocket.
            LOG.info('Build server %s:%s: %s', host, port, error)
            raise Refused('protocol') from None
        except (asyncio.TimeoutError, aiohttp.ClientError, OSError) as error:
            LOG.info('Build server %s:%s: %s', host, port, error)
            raise Refused('unreachable') from None
        except Exception as error:  # noqa: BLE001 - anything else of the protocol: not a server we can talk to
            LOG.warning('Build server %s:%s answered something this app cannot read: %r', host, port, error)
            raise Refused('protocol') from None

    def _details(self, pairing_key=None):
        details = {'dashboard_id': self.id, 'label': 'Tessera', 'friendly_name': 'Tessera Screen Manager',
                   'ha_addon': False, 'label_auto': False}
        if pairing_key:
            details['pairing_key'] = pairing_key
        return details

    async def preview(self, host, port=None):
        """The server's name, ESPHome and fingerprint, for the person to compare with what the server shows."""
        host, port = host_of(host), port_of(port)
        _, answer, pin = await self.one_shot(host, port, 'preview')
        if answer['intent_response'] != 'ok':
            raise Refused('protocol')
        self.previewed[(host, port)] = pin
        return {'host': host, 'port': port, 'pin': pin, 'name': text_of(answer.get('friendly_name')) or host,
                'esphome': version_of(answer.get('esphome_version')), 'needs_key': answer.get('requires_pairing_key') is True,
                'provisions': answer.get('auto_provision_supported') is True,
                'emoji': [{'emoji': e, 'name': n} for e, n in fingerprint(pin)]}

    async def pair(self, host, port=None, pairing_key=None):
        """Ask the previewed server to let this app in. Approved at once (a known key, or a headless server's one-time
        key), or pending until the person accepts it on the server: a wait that runs on (BuildServer._wait_for_approval).
        It comes last in the list; a server that is in it already, by its key, keeps its place and is paired anew."""
        host, port = host_of(host), port_of(port)
        pin = self.previewed.get((host, port))
        if not pin:
            raise Refused('preview_first')
        key = text_of(pairing_key, 64) or None
        _, answer, _ = await self.one_shot(host, port, 'pair_request', self._details(key), expect=pin)
        response = answer['intent_response']
        if response == 'no_pairing_window':
            raise Refused('no_window_key' if key else 'no_window')
        if response not in ('approved', 'pending', 'ok'):
            raise Refused('rejected')
        server = BuildServer(self, row_of({
            'host': host, 'port': port, 'pin': pin, 'name': text_of(answer.get('friendly_name')) or host,
            'esphome': version_of(answer.get('esphome_version')), 'state': 'pending' if response == 'pending' else 'paired',
            'since': time.time(), 'enabled': response != 'pending'}))
        before = self.find(server.id)
        if before:
            self.servers[self.servers.index(before)] = server
            await before.stop()
        else:
            self.servers.append(server)
        self._keep_one_on()
        self.save()
        server.start()
        self.changed()
        return self.view()

    async def forget(self, number):
        """Unpair one: this app stops sending builds there. The server keeps its row until someone removes it there."""
        server = self.named(number)
        self.servers.remove(server)
        self._keep_one_on()
        self.save()
        await server.stop()
        self.changed()
        return self.view()

    def set_enabled(self, number, enabled):
        server = self.named(number)
        if enabled and server.row['state'] != 'paired':
            raise Refused('not_paired')
        if not enabled and not self.here and not any(other.wanted() for other in self.servers if other is not server):
            raise Refused('last_on')
        server.row['enabled'] = bool(enabled)
        self.save()
        self.changed()
        return self.view()

    def set_here(self, here):
        """Whether this machine builds when no server can."""
        if not here and not self.wanted():
            raise Refused('last_on')
        self.here = bool(here)
        self.save()
        self.changed()
        return self.view()

    def _keep_one_on(self):
        """A build always has somewhere to go: without a server that is on, this machine builds again."""
        self.here = self.here or not self.wanted()

    # ---- the links ----
    def start(self):
        for server in self.servers:
            server.start()

    async def stop(self):
        for server in self.servers:
            await server.stop()
