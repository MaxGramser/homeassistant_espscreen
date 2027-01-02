"""One screen's update, from looking it up to seeing it back with its new firmware (docs/BUILDS.md). What is due and when
it runs is updates.py's; the partition table and the bridge of a board with 4 MB are its steps too
(docs/FLASH_LAYOUT.md). tests/test_updates.py"""
import asyncio
import logging
from types import SimpleNamespace

from core import FIRMWARE_VERSION, parse_firmware
from i18n import english

LOG = logging.getLogger('screen_manager')


class Ended(Exception):
    """The update stops here: its result (skipped, failed) and the sentence kept with it."""

    def __init__(self, state, message, version=None):
        super().__init__(message)
        self.state, self.message, self.version = state, message, version


class ScreenUpdate:
    """`build` is the build that runs, whose phase the page shows."""

    def __init__(self, updater, inbox, build=None):
        self.updater, self.manager, self.inbox = updater, updater.manager, inbox
        # Called without a build (a test, a bridge round to finish): one that is in no round and whose phase nobody reads.
        self.build = build or SimpleNamespace(phase=None, round=None, verified=None, memory=None, log=None, step_logs=[])

    async def run(self):
        """'success', 'skipped' or 'failed', kept with its sentence as the screen's last result."""
        try:
            await self.find_screen()
            # Worked out before the build: the screen goes offline while it flashes, and this is what the build makes.
            self.target = self.updater.target_for(self.screen) if self.screen else FIRMWARE_VERSION
            self.wide = self.updater.takes_wide_table(self.profile)
            await self.install()
            await self.verify()
            await self.settle()
        except Ended as end:
            self.updater.record(self.inbox, end.state, end.message, end.version)
            return end.state
        self.updater.record(self.inbox, 'success', english('addon.updates.updated', version=self.target), self.target)
        return 'success'

    async def find_screen(self):
        updater, screen = self.updater, self.updater.screen(self.inbox)
        # A screen this app left on its bridge is away for Home Assistant, and still this app's to finish.
        note = updater.bridging.get(updater.current_id(self.inbox))
        if note and screen and screen['online'] and parse_firmware(screen.get('firmware')):
            # It runs a screen's firmware again (installed by hand, or the last step did land): nothing to finish.
            await updater.close_bridge(self.inbox, note['profile'])
            note = None
        if not note and (not screen or not screen['online']):
            raise Ended('skipped', english('addon.updates.offline'))
        self.screen, self.bridged = screen, bool(note)
        self.profile, self.host = (note['profile'], note['host']) if note else updater.resolve(screen)
        if not self.profile or not self.host:
            raise Ended('skipped', english('addon.updates.unknown_target'))

    # ----- The build and its install

    async def install(self):
        self.build.phase = 'install'
        try:
            # Recheck when a queued/nightly screen reaches the front of the queue; its saved configuration can change
            # while another builds.
            self.manager.preflight_update(self.inbox)
            installed = await self.install_wide() if self.wide else await self.install_with_plugins()
        except ValueError as error:
            # The sentence firmware.start refused with, kept with its key.
            raise Ended('failed', error.args[0] if len(error.args) == 1 else str(error)) from error
        if not installed:
            raise Ended('failed', self.why_failed())

    async def install_wide(self):
        return self.unless_stopped(await self.updater.install_wide(self.inbox, self.profile, self.host, self.build))

    async def install_once(self):
        return self.unless_stopped(await self.updater.build_and_install(self.inbox, self.profile, self.host, self.build))

    @staticmethod
    def unless_stopped(installed):
        if installed is None:
            raise Ended('skipped', english('addon.updates.round_stopped'))
        return installed

    async def install_with_plugins(self):
        """A plugin suggested for the screen's board that its owner said yes to (plugin_defaults.py) comes with this
        build. The update never fails on it: a build that stops goes once more without it."""
        plugins = getattr(self.manager, 'plugins', None)
        joined = await plugins.join_accepted(self.inbox) if plugins and not self.bridged else []
        if not joined:
            return await self.install_once()
        try:
            installed = await self.install_once()
        except (ValueError, Ended):
            plugins.settle_joined(self.inbox, joined, False, 'interrupted', log=self.build.log)
            raise
        except asyncio.CancelledError:
            # Cancelled by a person (BuildQueue.cancel, GitHub #499): what came along stays out, or the next look at the
            # plugins (Plugins.settle) would start the build again by itself. A restart of the app leaves it to that look.
            if getattr(self.build, 'cancelled', False):
                plugins.settle_joined(self.inbox, joined, False, 'cancelled', log=self.build.log)
            raise
        if installed:
            plugins.settle_joined(self.inbox, joined, True, log=self.build.log)
            return installed
        plugins.settle_joined(self.inbox, joined, False, logs=self.build.step_logs, log=self.build.log)
        return await self.install_once()

    def why_failed(self):
        """A build the machine had no memory for says so (build_memory, app 0.4.65), the rest points at the log."""
        memory = self.build.memory or {}
        if memory.get('reason') == 'out':
            free = f'{memory["free_mb"] / 1024:.1f} GB' if memory.get('free_mb') is not None else '?'
            return english('addon.updates.build_memory', free=free, need=f'{memory.get("need_mb", 0) / 1024:.1f} GB')
        if memory.get('reason') == 'limit':
            return english('addon.updates.build_memory_limit')
        culprit = self.manager.plugins.blame(self.inbox, self.build.step_logs)
        if not culprit:
            return english('addon.updates.build_failed')
        # The core built, a plugin of this screen did not: say which, and that its update is the way out.
        key = 'plugin_update_needed' if culprit['update'] else 'plugin_failed'
        return english(f'addon.updates.{key}', name=culprit['name'], version=culprit['update'] or culprit['version'] or '')

    # ----- The screen back with its new firmware

    async def verify(self):
        self.build.phase = 'verify'
        # The screen restarts and is checked: that is waiting, not building, so its place goes to the next build.
        self.updater.line.handoff(self.build)
        if not await self.updater.wait_for_target(self.inbox, self.target):
            self.build.verified = False
            raise Ended('failed', english('addon.updates.no_report', version=self.target), self.target)
        if self.wide and not await self.widened():
            raise Ended('failed', english('addon.updates.dropped_off'), self.target)

    async def widened(self):
        """The wide partition table given to a board with 4 MB; False when the screen did not come back from it."""
        try:
            return await self.updater.widen(self.inbox, self.profile, self.host)
        except ValueError as error:
            LOG.warning('%s keeps the partition table it has (%s)', self.profile, error)
            return True

    async def settle(self):
        self.build.phase = 'settle'
        await asyncio.sleep(self.updater.settle_seconds)
        current = self.updater.screen(self.inbox)
        if not current or not current['online']:
            self.build.verified = False
            raise Ended('failed', english('addon.updates.dropped_off'), self.target)
        if self.updater.current_id(self.inbox) in self.updater.bridging:
            await self.updater.close_bridge(self.inbox, self.profile)
        self.build.verified = True
