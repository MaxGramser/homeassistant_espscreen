"""A screen that does not answer holds up nobody but itself (Manager.start_pass, the sync loop of screen_manager/app/server.py).

The app once went over its screens in one line, and a screen that was unplugged held each of the others for its time-out:
the keypad of an alarm that counted down came four seconds late on them, or after the code was no longer asked
(2026-12-13). Run through the real loop, with a screen that hangs and one that is there."""
import asyncio
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    from server import Manager
    from test_alert_broadcast import fake_ha
    HAS_AIOHTTP = True
except ImportError:
    HAS_AIOHTTP = False
HALL, KITCHEN, ALARM = 'text.d2_tiles', 'text.d1_tiles', 'alarm_control_panel.home'


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class Passes(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.m = Manager(fake_ha(), Path(tmp.name) / 'screens.json')
        self.m.ha.dirty = set()
        self.hangs, self.got = asyncio.Event(), []

        async def nothing(*_args, **_more):
            return False

        async def sync_one(inbox, layout, force=False, screen=None, dirty=None):
            self.got.append((inbox, None if dirty is None else frozenset(dirty), time.monotonic()))
            if inbox == KITCHEN and not self.hangs.is_set():
                await self.hangs.wait()
            return False
        self.m.sync_one, self.m.sync_saver, self.m.ping = sync_one, nothing, nothing
        self.m.sync_templates = self.m.sync_todos = self.m.publish_layouts = nothing
        patch = mock.patch.object(Manager, 'layouts', {HALL: {'tiles': []}, KITCHEN: {'tiles': []}})
        patch.start()
        self.addCleanup(patch.stop)
        self.m.supports_ping = lambda *_: False
        self.m._seen_registry = self.m.ha.registry
        self.loop = asyncio.ensure_future(self.m.run())

    async def asyncTearDown(self):
        self.loop.cancel()
        with self.assertRaises(asyncio.CancelledError):
            await self.loop
        await asyncio.sleep(0)
        self.assertFalse([t for t in self.m.passes.values() if not t.cancelled() and not t.done()], 'no pass outlives the loop')

    def change(self, entity):
        self.m.ha.dirty.add(entity)
        self.m.ha.changed.set()
        return time.monotonic()

    async def until(self, inbox, entity, seconds=2):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for who, dirty, at in self.got:
                if who == inbox and dirty and entity in dirty:
                    return at
            await asyncio.sleep(0.005)
        self.fail(f'{inbox} never heard of {entity}: {self.got}')

    async def test_one_that_hangs_holds_nobody_else(self):
        self.change('light.hall')
        await self.until(KITCHEN, 'light.hall')  # the kitchen's screen is in its pass, and stays there
        for n in range(3):
            since = self.change(ALARM)
            at = await self.until(HALL, ALARM)
            self.assertLess(at - since, 0.2, 'the alarm is at the other screen at once, without the short wait either')
            self.got.clear()
        # What the screen that hung missed comes to it once, all of it, when it answers again.
        self.change('switch.fan')
        await self.until(HALL, 'switch.fan')
        self.assertFalse([row for row in self.got if row[0] == KITCHEN])
        self.hangs.set()
        await self.until(KITCHEN, ALARM)
        mine = [dirty for who, dirty, _ in self.got if who == KITCHEN]
        self.assertEqual(mine, [frozenset({ALARM, 'switch.fan'})])

    async def test_other_changes_still_come_together(self):
        self.hangs.set()
        self.change('light.hall')
        await asyncio.sleep(0.05)
        self.change('light.stairs')
        await self.until(HALL, 'light.stairs')
        self.assertEqual([dirty for who, dirty, _ in self.got if who == HALL], [frozenset({'light.hall', 'light.stairs'})])


if __name__ == '__main__':
    unittest.main()
