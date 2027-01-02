"""The build server this app is paired with: its pairing, the link kept to it, and the builds sent to it.
tests/test_build_server.py"""
import asyncio
import contextlib
import logging
from pathlib import Path
import re
import secrets
import time

import aiohttp

import atomic
from build_server.identity import esphome_version, fingerprint, pin_of
from build_server.link import handshake, Link, NoiseConnection, STEP_SECONDS
from build_server.server_build import ServerBuild
from build_server.words import Fallback, host_of, port_of, Refused, text_of, url_of, version_of

LOG = logging.getLogger('screen_manager')
FRAME_MAX = 4 * 1024 * 1024
PAIR_WAIT_SECONDS = 3600    # pair_status is answered when the person accepts, refuses, or the window closes
RETRY_SECONDS = (2, 5, 10, 30)
SEARCH_SECONDS = 300   # between two looks for a server that left its address (BuildServer._find_again)


def same_machine(one, other):
    """Whether two names can be one computer's: "Mac-mini-van-Max", "Mac mini van Max" and a router's "Macmini". Only
    who to ask; the fingerprint says whether it is the server."""
    one, other = (re.sub(r'[^a-z0-9]', '', name.lower()) for name in (one, other))
    return min(len(one), len(other)) >= 5 and (one.startswith(other) or other.startswith(one))


class BuildServer:
    """The pairing with one build server, the link to it while it is paired, and the builds sent to it.

    Stored in /data (build-server.json and this app's own key, build-server.key), never in a backup's way: a restored
    app pairs again. `view` is what the page shows (the live inventory's `build_server`)."""

    VERSION = 1

    def __init__(self, folder, changed=lambda: None, version=None):
        self.path, self.key_path = Path(folder) / 'build-server.json', Path(folder) / 'build-server.key'
        self.changed_cb = changed
        self.esphome = esphome_version() if version is None else version
        raw = atomic.read_json(self.path, self.VERSION) or {}
        # Random from its first character: the server names its folder for this app by the first eight (dir_id there).
        self.id = raw.get('id') if isinstance(raw.get('id'), str) and re.fullmatch(r'[A-Za-z0-9_-]{8,64}', raw['id']) else \
            secrets.token_hex(16)
        self.enabled = raw.get('enabled') is True
        # Whether a build comes back with its debug information, for reading a crash (bundle.PACK_FLAG). Off, the server
        # leaves it out.
        self.symbols = raw.get('symbols') is True
        server = raw.get('server') if isinstance(raw.get('server'), dict) else None
        self.server = None
        if server and isinstance(server.get('host'), str) and isinstance(server.get('pin'), str):
            self.server = {'host': server['host'], 'port': port_of(server.get('port')), 'pin': server['pin'],
                           'name': text_of(server.get('name')), 'esphome': version_of(server.get('esphome')),
                           'state': server.get('state') if server.get('state') in ('paired', 'pending') else 'pending',
                           'since': server.get('since') if isinstance(server.get('since'), (int, float)) else time.time()}
        self.last = raw.get('last') if isinstance(raw.get('last'), dict) else None
        self.link = None
        self.connection = 'off'   # off, connecting, online, offline, refused, mismatch
        self.error = ''
        self.previewed = {}       # (host, port) -> the server's pin, from the preview the person checked
        # Gives (name, address) of the devices on the network (home_assistant/neighbours.py); None on its own (a test).
        self.neighbours = None
        self.searched = None      # when it last looked for a server that left its address
        self.task = None          # the link while paired, or the wait for the person to accept
        self.building = None      # what the server builds for this app now: {'file', 'phase', 'started'}
        # Per profile the bundle the server built last, its images and when: an update builds, then installs, the same
        # YAML, and the second asks the server nothing when nothing changed. A YAML whose ref may move (follows_branch)
        # is the same YAML after a push too, so its build is taken again only within the same update.
        self.built = {}
        self._private = None
        self.rev = int(time.time() * 1000)   # from the start time: a restarted app never counts below an open page

    # ---- what is stored ----
    def save(self):
        atomic.write_json(self.path, {'version': self.VERSION, 'id': self.id, 'enabled': self.enabled,
                                      'symbols': self.symbols, 'server': self.server, 'last': self.last})

    @property
    def private(self):
        """This app's own key for the link, made once: the server knows this app by it."""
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
        """This app's own fingerprint, which the server shows when the person accepts it."""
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
        server = self.server
        queue = self.link.queue if self.link and self.connection == 'online' else None
        return {'rev': self.rev, 'available': NoiseConnection is not None, 'enabled': self.enabled, 'esphome': self.esphome,
                'own': {'pin': own, 'emoji': [{'emoji': e, 'name': n} for e, n in fingerprint(own)] if own else []},
                'server': None if not server else {
                    'host': server['host'], 'port': server['port'], 'name': server['name'] or server['host'],
                    'esphome': server['esphome'], 'state': server['state'], 'since': server['since'],
                    'emoji': [{'emoji': e, 'name': n} for e, n in fingerprint(server['pin'])]},
                'connection': self.connection if server else 'off', 'error': self.error,
                'queue': queue, 'building': self.building, 'last': self.last,
                'symbols': self.symbols, 'kept': self.kept_symbols()}

    def symbols_of(self, stem):
        """The ELF kept of the last build of build/<stem> on the server; None without one."""
        path = self.path.parent / 'build' / stem / 'server' / 'build' / 'firmware.elf'
        return path if re.fullmatch(r'[A-Za-z0-9_-][A-Za-z0-9_.-]*', stem) and path.is_file() else None

    def kept_symbols(self):
        """[{'name', 'bytes'}]: the screens whose last build on the server left its debug information here."""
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

    def wanted(self):
        """Whether a build goes to the server first: on, and paired."""
        return bool(self.enabled and self.server and self.server['state'] == 'paired')

    # ---- pairing ----
    async def _one_shot(self, host, port, intent, details=None, expect=None, seconds=STEP_SECONDS + 5):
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
        _, answer, pin = await self._one_shot(host, port, 'preview')
        if answer['intent_response'] != 'ok':
            raise Refused('protocol')
        self.previewed[(host, port)] = pin
        return {'host': host, 'port': port, 'pin': pin, 'name': text_of(answer.get('friendly_name')) or host,
                'esphome': version_of(answer.get('esphome_version')), 'needs_key': answer.get('requires_pairing_key') is True,
                'provisions': answer.get('auto_provision_supported') is True,
                'emoji': [{'emoji': e, 'name': n} for e, n in fingerprint(pin)]}

    async def pair(self, host, port=None, pairing_key=None):
        """Ask the previewed server to let this app in. Approved at once (a known key, or a headless server's one-time
        key), or pending until the person accepts it on the server: a wait that runs on (`_wait_for_approval`)."""
        host, port = host_of(host), port_of(port)
        pin = self.previewed.get((host, port))
        if not pin:
            raise Refused('preview_first')
        key = text_of(pairing_key, 64) or None
        _, answer, _ = await self._one_shot(host, port, 'pair_request', self._details(key), expect=pin)
        response = answer['intent_response']
        if response == 'no_pairing_window':
            raise Refused('no_window_key' if key else 'no_window')
        if response not in ('approved', 'pending', 'ok'):
            raise Refused('rejected')
        await self.stop()
        self.server = {'host': host, 'port': port, 'pin': pin, 'name': text_of(answer.get('friendly_name')) or host,
                       'esphome': version_of(answer.get('esphome_version')),
                       'state': 'pending' if response == 'pending' else 'paired', 'since': time.time()}
        if self.server['state'] == 'paired':
            self.enabled = True
        self.error, self.last = '', None   # the last build of another server says nothing about this one
        self.save()
        self.start()
        self.changed()
        return self.view()

    async def _wait_for_approval(self):
        """The person accepts (or refuses) on the server; the window closing ends the wait too."""
        server = self.server
        while self.server is server and server['state'] == 'pending':
            try:
                _, answer, _ = await self._one_shot(server['host'], server['port'], 'pair_status',
                                                    {'dashboard_id': self.id}, expect=server['pin'],
                                                    seconds=PAIR_WAIT_SECONDS)
            except Refused as error:
                self.connection, self.error = ('mismatch' if error.args[0] == 'mismatch' else 'offline'), error.args[0]
                self.changed()
                await asyncio.sleep(RETRY_SECONDS[-1])
                continue
            response = answer['intent_response']
            if response in ('approved', 'ok'):
                server['state'], self.enabled, self.error = 'paired', True, ''
                self.save()
                self.changed()
                return await self._keep_linked()
            if response == 'pending':
                continue
            # Refused, or the pairing window closed before anyone accepted.
            self.connection = 'refused'
            self.error = 'expired' if response == 'no_pairing_window' else 'rejected'
            self.changed()
            return

    async def forget(self):
        """Unpair: this app stops sending builds there. The server keeps its row until someone removes it there."""
        await self.stop()
        self.server, self.enabled, self.error, self.connection, self.last = None, False, '', 'off', None
        self.save()
        self.changed()
        return self.view()

    def set_enabled(self, enabled):
        if enabled and not (self.server and self.server['state'] == 'paired'):
            raise Refused('not_paired')
        self.enabled = bool(enabled)
        self.save()
        self.changed()
        return self.view()

    # ---- the link ----
    def start(self):
        """While paired, a link is kept, so the page shows whether the server is there and builds start at once."""
        if self.server and (self.task is None or self.task.done()):
            run = self._wait_for_approval if self.server['state'] == 'pending' else self._keep_linked
            self.task = asyncio.get_running_loop().create_task(run())

    async def stop(self):
        task, self.task = self.task, None
        if task and not task.done():
            task.cancel()
            with contextlib.suppress(asyncio.CancelledError, Exception):
                await task
        self.link = None
        self.connection = 'off'

    async def _keep_linked(self):
        attempt = 0
        while self.server and self.server['state'] == 'paired':
            server = self.server
            self.connection = 'connecting' if attempt == 0 else self.connection
            self.changed()
            try:
                await self._session(server)
                attempt = 0
            except Refused as error:
                reason = error.args[0]
                # Another device may have the old address by now, so an answer that is not the server's counts too.
                if reason in ('unreachable', 'protocol', 'mismatch') and await self._find_again(server):
                    attempt = 0
                    continue
                self.connection, self.error = ('mismatch', reason) if reason == 'mismatch' else \
                    ('refused', reason) if reason in ('unknown', 'rejected') else ('offline', reason)
                self.changed()
                if self.connection in ('mismatch', 'refused'):
                    return   # only the person can mend this: pair again
            except asyncio.CancelledError:
                raise
            except Exception as error:  # noqa: BLE001 - any other trouble of one session: try again in a while
                LOG.info('Build server link: %r', error)
                self.connection, self.error = 'offline', 'unreachable'
                self.changed()
            self.link = None
            await asyncio.sleep(RETRY_SECONDS[min(attempt, len(RETRY_SECONDS) - 1)])
            attempt += 1

    async def _find_again(self, server):
        """The paired server at a new address (a router gave it another one, or its cable went out and it is on Wi-Fi):
        among the devices Home Assistant sees with its name, the one that answers with its fingerprint. Nothing is paired
        anew and no other server is ever taken. True when its address changed."""
        now = time.monotonic()
        if self.neighbours is None or (self.searched is not None and now - self.searched < SEARCH_SECONDS):
            return False
        self.searched = now
        try:
            near = await self.neighbours()
        except Exception as error:  # noqa: BLE001 - Home Assistant is away too, or has no such list
            LOG.info('Looking for the build server on the network: %r', error)
            self.searched = None
            return False
        for host in dict.fromkeys(address for name, address in near if same_machine(name, server['name'])):
            if host == server['host']:
                continue
            with contextlib.suppress(Refused):
                await self._one_shot(host, server['port'], 'preview', expect=server['pin'])
                LOG.info('Build server %s moved from %s to %s', server['name'], server['host'], host)
                server['host'] = host
                self.searched = None
                self.save()
                return True
        return False

    async def _session(self, server):
        timeout = aiohttp.ClientTimeout(total=None, sock_connect=STEP_SECONDS)
        try:
            async with aiohttp.ClientSession(timeout=timeout) as http, \
                    http.ws_connect(url_of(server['host'], server['port']), max_msg_size=FRAME_MAX) as ws:
                noise, answer, _ = await handshake(ws, self.private, 'peer_link',
                                                   {'dashboard_id': self.id, 'friendly_name': 'Tessera Screen Manager',
                                                    'ha_addon': False}, expect=server['pin'])
                if answer['intent_response'] != 'ok':
                    reason = answer.get('reason')
                    if reason == 'pending_not_approved':
                        raise Refused('pending')
                    raise Refused('unknown' if reason in ('no_approved_peer', 'pin_mismatch', 'bad_dashboard_id') else 'rejected')
                # The server's name and ESPHome as it says them now: renamed or updated since the pairing.
                name, version = text_of(answer.get('friendly_name')), version_of(answer.get('esphome_version'))
                if (name and name != server['name']) or (version and version != server['esphome']):
                    server['name'], server['esphome'] = name or server['name'], version or server['esphome']
                    self.save()
                self.link = Link(ws, noise, answer)
                self.connection, self.error = 'online', ''
                self.changed()
                LOG.info('Build server %s (%s:%s) is linked', server['name'], server['host'], server['port'])
                await self.link.run(self.changed)
                LOG.info('Build server link ended (%s)', self.link.reason)
        except (asyncio.TimeoutError, aiohttp.ClientError, OSError) as error:
            raise Refused('unreachable') from error
        finally:
            self.link = None
            if self.connection == 'online':
                self.connection = 'offline'
                self.changed()

    # ---- building ----
    async def compile(self, profile, root, data, env, log, phase, fresh=False):
        """Build `profile` (a screen's YAML in the ESPHome folder `root`) on the server. Returns the images it made,
        staged in data/build/<profile>/server: {'factory', 'ota', 'table'}. Raises Fallback (build here) or Failed.
        `fresh`: the server empties its build folder for this screen first."""
        if not self.wanted():
            raise Fallback('off')
        # Just restarted, or the server only now came back: give a link that is being made a moment.
        for _ in range(20):
            if self.link is not None or self.connection != 'connecting':
                break
            await asyncio.sleep(0.25)
        if self.link is None:
            raise Fallback(self.connection if self.connection in ('refused', 'mismatch') else 'offline', self.error)
        return await ServerBuild(self, self.link, profile, root, data, env, log, phase, fresh).run()

    def build_began(self, file):
        self.building = {'file': file, 'phase': 'bundle', 'started': time.time()}
        self.changed()

    def build_at(self, step):
        if self.building:
            self.building['phase'] = step
            self.changed()

    def build_ended(self, file, **how):
        """How the last build went, kept for the page: `where` it was built, the `server`, and why when it was here."""
        self.last = {'file': file, **how, 'at': time.time()}
        self.save()

    def build_over(self):
        self.building = None
        self.changed()
