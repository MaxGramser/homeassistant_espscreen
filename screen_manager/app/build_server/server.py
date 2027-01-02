"""One build server this app is paired with: the link kept to it and the builds sent to it. All of them together, their
pairing and what is stored are servers.py's. tests/test_build_server.py"""
import asyncio
import contextlib
import logging
import re
import time

import aiohttp

from build_server.choice import Seen
from build_server.identity import fingerprint
from build_server.link import handshake, Link, STEP_SECONDS
from build_server.server_build import ServerBuild
from build_server.words import Fallback, port_of, Refused, text_of, url_of, version_of

LOG = logging.getLogger('screen_manager')
FRAME_MAX = 4 * 1024 * 1024
PAIR_WAIT_SECONDS = 3600    # pair_status is answered when the person accepts, refuses, or the window closes
# A laptop that wakes is linked again within about half a minute: this wait, and STEP_SECONDS for the try before it.
RETRY_SECONDS = (2, 5, 10, 20)
SEARCH_SECONDS = 30    # between two looks for a server that left its address (BuildServer._find_again)
# How long a server that could not install this app's ESPHome is left alone. Updating it restarts it, and a new link
# clears this at once.
UNFIT_SECONDS = 3600


def same_machine(one, other):
    """Whether two names can be one computer's: "Mac-mini-van-Max", "Mac mini van Max" and a router's "Macmini". Only
    who to ask; the fingerprint says whether it is the server."""
    one, other = (re.sub(r'[^a-z0-9]', '', name.lower()) for name in (one, other))
    return min(len(one), len(other)) >= 5 and (one.startswith(other) or other.startswith(one))


def row_of(raw):
    """What is stored of one server, read with care; None for what names none."""
    if not isinstance(raw, dict) or not isinstance(raw.get('host'), str) or not isinstance(raw.get('pin'), str):
        return None
    try:
        port = port_of(raw.get('port'))
    except Refused:
        return None
    return {'host': raw['host'], 'port': port, 'pin': raw['pin'], 'name': text_of(raw.get('name')),
            'esphome': version_of(raw.get('esphome')),
            'state': raw.get('state') if raw.get('state') in ('paired', 'pending') else 'pending',
            'since': raw.get('since') if isinstance(raw.get('since'), (int, float)) else time.time(),
            'enabled': raw.get('enabled') is True, 'last': raw.get('last') if isinstance(raw.get('last'), dict) else None}


class BuildServer:
    """One paired server. `row` is what is stored of it; `home` (servers.BuildServers) holds what all of them share: this
    app's own name and key, its ESPHome, and where the rows are kept."""

    def __init__(self, home, row):
        self.home, self.row = home, row
        self.id = row['pin'][:16]   # what the page and the build line name it by: its key's own, so it never changes
        self.link, self.links = None, 0   # its link, and how many it had: a build lost on one may go back on the next
        self.connection = 'off'   # off, connecting, online, offline, refused, mismatch
        self.error = ''
        self.searched = None      # when it last looked for a server that left its address
        self.task = None          # the link while paired, or the wait for the person to accept
        self.building = None      # what the server builds for this app now: {'file', 'phase', 'started'}
        self.unfit = None         # until when it is left alone (UNFIT_SECONDS)

    @property
    def name(self):
        return self.row['name'] or self.row['host']

    def changed(self):
        self.home.changed()

    def view(self):
        row = self.row
        return {'id': self.id, 'host': row['host'], 'port': row['port'], 'name': self.name, 'esphome': row['esphome'],
                'state': row['state'], 'since': row['since'], 'enabled': row['enabled'],
                'emoji': [{'emoji': e, 'name': n} for e, n in fingerprint(row['pin'])],
                'connection': self.connection, 'error': self.error,
                'queue': self.link.queue if self.link and self.connection == 'online' else None,
                'building': self.building, 'last': row['last']}

    # ---- what the choice sees (choice.py) ----
    def wanted(self):
        """Whether builds may go here: on, and paired."""
        return bool(self.row['enabled'] and self.row['state'] == 'paired')

    def seen(self, taken=False):
        queue = self.link.queue if self.link else {}
        connection = 'offline' if self.connection == 'online' and self.away() else self.connection
        return Seen(self.id, self.wanted(), connection, self.unfit is None or time.monotonic() >= self.unfit, taken,
                    bool(queue.get('running') or queue.get('queue_depth')), self.links)

    def away(self):
        """Whether its link is gone."""
        return self.link is None or self.link.closed.is_set()

    # ---- pairing ----
    async def _wait_for_approval(self):
        """The person accepts (or refuses) on the server; the window closing ends the wait too."""
        server = self.row
        while server['state'] == 'pending':
            try:
                _, answer, _ = await self.home.one_shot(server['host'], server['port'], 'pair_status',
                                                        {'dashboard_id': self.home.id}, expect=server['pin'],
                                                        seconds=PAIR_WAIT_SECONDS)
            except Refused as error:
                self.connection, self.error = ('mismatch' if error.args[0] == 'mismatch' else 'offline'), error.args[0]
                self.changed()
                await asyncio.sleep(RETRY_SECONDS[-1])
                continue
            response = answer['intent_response']
            if response in ('approved', 'ok'):
                server['state'], server['enabled'], self.error = 'paired', True, ''
                self.home.save()
                self.changed()
                return await self._keep_linked()
            if response == 'pending':
                continue
            # Refused, or the pairing window closed before anyone accepted.
            self.connection = 'refused'
            self.error = 'expired' if response == 'no_pairing_window' else 'rejected'
            self.changed()
            return

    # ---- the link ----
    def start(self):
        """While paired, a link is kept, so the page shows whether the server is there and builds start at once."""
        if self.task is None or self.task.done():
            run = self._wait_for_approval if self.row['state'] == 'pending' else self._keep_linked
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
        server = self.row
        while server['state'] == 'paired':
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
        if self.home.neighbours is None or (self.searched is not None and now - self.searched < SEARCH_SECONDS):
            return False
        self.searched = now
        try:
            near = await self.home.neighbours()
        except Exception as error:  # noqa: BLE001 - Home Assistant is away too, or has no such list
            LOG.info('Looking for the build server on the network: %r', error)
            self.searched = None
            return False
        for host in dict.fromkeys(address for name, address in near if same_machine(name, server['name'])):
            if host == server['host']:
                continue
            with contextlib.suppress(Refused):
                await self.home.one_shot(host, server['port'], 'preview', expect=server['pin'])
                LOG.info('Build server %s moved from %s to %s', server['name'], server['host'], host)
                server['host'] = host
                self.searched = None
                self.home.save()
                return True
        return False

    async def _session(self, server):
        timeout = aiohttp.ClientTimeout(total=None, sock_connect=STEP_SECONDS)
        try:
            async with aiohttp.ClientSession(timeout=timeout) as http, \
                    http.ws_connect(url_of(server['host'], server['port']), max_msg_size=FRAME_MAX) as ws:
                noise, answer, _ = await handshake(ws, self.home.private, 'peer_link',
                                                   {'dashboard_id': self.home.id, 'friendly_name': 'Tessera Screen Manager',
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
                    self.home.save()
                self.link = Link(ws, noise, answer)
                self.links += 1
                self.connection, self.error, self.unfit = 'online', '', None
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
    async def compile(self, profile, root, data, env, log, phase, fresh=False, packing=contextlib.nullcontext):
        """Build `profile` (a screen's YAML in the ESPHome folder `root`) on this server. Returns the images it made,
        staged in data/build/<profile>/server: {'factory', 'ota', 'table'}. Raises Fallback (build elsewhere) or Failed.
        `fresh`: the server empties its build folder for this screen first. `packing`: held while ESPHome packs the YAML
        on this machine, which runs one ESPHome at a time."""
        # Just restarted, or the server only now came back: give a link that is being made a moment.
        for _ in range(20):
            if self.link is not None or self.connection != 'connecting':
                break
            await asyncio.sleep(0.25)
        if self.link is None:
            raise Fallback(self.connection if self.connection in ('refused', 'mismatch') else 'offline', self.error)
        return await ServerBuild(self, self.link, profile, root, data, env, log, phase, fresh, packing).run()

    def build_began(self, file):
        self.building = {'file': file, 'phase': 'bundle', 'started': time.time()}
        self.changed()

    def build_at(self, step):
        if self.building:
            self.building['phase'] = step
            self.changed()

    def build_ended(self, file, **how):
        """How its last build went, kept for the page: `where` 'server', or 'here' with the reason when it could not be
        made on this server."""
        if how.get('reason') == 'provision':
            self.unfit = time.monotonic() + UNFIT_SECONDS
        self.row['last'] = {'file': file, **how, 'at': time.time()}
        self.home.save()

    def build_over(self):
        self.building = None
        self.changed()
