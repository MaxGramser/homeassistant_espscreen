"""The crash watch: a screen that reboots changes its "Last boot", and what it kept of the crash is read before anyone
asks. tests/test_reports.py"""
import asyncio
import logging
from pathlib import Path

from reports import live_log
from reports.crashes import crash_summary

LOG = logging.getLogger('screen_manager')

CRASH_SECONDS = 8            # to read the crash record and the reset reason after a reboot
CAPTURE_SPACING = 300
WATCH_INTERVAL = 30


class CrashWatch:
    """The part of Reports that looks at every screen's last boot."""

    def watch(self):
        if self.watch_task is None:
            self.watch_task = asyncio.ensure_future(self._watch_loop())

    async def _watch_loop(self):
        while True:
            try:
                await asyncio.sleep(WATCH_INTERVAL)
                await self._watch_once()
            except asyncio.CancelledError:
                return
            except Exception:  # noqa: BLE001 - the watch never stops the app
                LOG.exception('The crash watch failed once')

    def _boot_values(self):
        """{inbox: the "Last boot" state} of every screen, from Home Assistant's states."""
        out = {}
        registry = getattr(self.manager.ha, 'registry', []) or []
        boots = {}
        for item in registry:
            if isinstance(item, dict) and str(item.get('original_name') or '').lower() == 'last boot' and item.get('platform') == 'esphome':
                state = (self.manager.ha.states.get(item['entity_id']) or {}).get('state')
                if state not in (None, 'unknown', 'unavailable'):
                    boots[item.get('device_id')] = state
        for screen in self.manager.screens():
            value = boots.get(screen.get('device_id'))
            if value:
                out[screen['id']] = (value, screen)
        return out

    async def _watch_once(self):
        for inbox, (boot, screen) in self._boot_values().items():
            record = self.crashes.record(inbox)
            if record.get('boot') is None:
                record['boot'] = boot
                self.crashes.save()
                continue
            if record['boot'] == boot:
                continue
            record['boot'] = boot
            self.crashes.save()
            if self.clock() - (record.get('captured') or 0) < CAPTURE_SPACING or not screen.get('online'):
                continue
            record['captured'] = self.clock()
            await self._capture(inbox, screen)

    async def _capture(self, inbox, screen):
        profile, host = self.manager.updates.resolve(screen)
        if not host:
            return
        key = self.api_key(profile) if profile else None
        try:
            lines, _ = await live_log.screen_log(host, key, CRASH_SECONDS, name=inbox)
        except Exception as error:  # noqa: BLE001
            LOG.info('Reading the crash record of %s failed (%s)', inbox, type(error).__name__)
            return
        crash = crash_summary(lines, self.clock)
        if crash is None:
            return
        stem = Path(profile).stem if profile else None
        chip = self.chip_of(self.manager.feedback_board(screen) or screen.get('board'))
        crash['decoded'], _ = await self.decoder.decode(stem, chip, crash['lines'], crash.get('elf'))
        self.crashes.add(inbox, crash)
        LOG.warning('%s rebooted after a crash: %s', inbox, crash['reason'])
        self.manager.notify()
