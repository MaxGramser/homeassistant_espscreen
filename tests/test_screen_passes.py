"""A screen that does not answer holds up nobody but itself (Manager.start_pass, the sync loop of screen_manager/app/manager/delivery.py).

The app once went over its screens in one line, and a screen that was unplugged held each of the others for its time-out:
the keypad of an alarm that counted down came four seconds late on them, or after the code was no longer asked
(2026-12-13). Run through the real loop, with a screen that hangs and one that is there."""
import asyncio
import sys
import tempfile
import time
import unittest
from copy import deepcopy
from datetime import datetime, timezone
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from core import Grid, state_message  # noqa: E402
from layout_migrations import migrate_legacy  # noqa: E402
from page_delivery import Sender  # noqa: E402
from page_layout import compile_tiles  # noqa: E402
from test_page_delivery import Screen  # noqa: E402
try:
    from home_assistant import HomeAssistant
    from manager import Manager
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
            self.assertLess(at - since, 0.5, 'the other screen hears of it in the next round')
            self.got.clear()
        # What the screen that hung missed comes to it once, all of it, when it answers again.
        self.change('switch.fan')
        await self.until(HALL, 'switch.fan')
        self.assertFalse([row for row in self.got if row[0] == KITCHEN])
        self.hangs.set()
        await self.until(KITCHEN, ALARM)
        mine = [dirty for who, dirty, _ in self.got if who == KITCHEN]
        self.assertEqual(mine, [frozenset({ALARM, 'switch.fan'})])

    async def test_an_alarm_goes_beside_the_rounds(self):
        # Home Assistant's event itself sends it, to each screen that has that alarm, with the loop asleep.
        sent = []

        def sender(name):
            async def hurry(index, tile, value, revision):
                sent.append((name, index, (await value())['state'], revision))
                return 0, 1, 2
            return mock.Mock(hurry=hurry, features=set())

        async def value():
            return {'state': 'pending'}
        mine = {4: ({'entity': ALARM}, value), 5: ({'entity': 'alarm_control_panel.shed'}, value)}
        self.m.page_senders = {HALL: sender('hall'), KITCHEN: sender('kitchen')}
        self.m.page_values = {HALL: {'rev': 'r1', 'urgent': mine}, KITCHEN: {'rev': 'r2', 'urgent': {}}}
        # The way Home Assistant says it (its entities subscription), through the app's own reader: a test that called
        # alarm_now itself passed while nothing ever did (2026-12-13).
        now = datetime.now(timezone.utc).timestamp()
        reader = HomeAssistant.__new__(HomeAssistant)
        reader.entities_ready = asyncio.get_running_loop().create_future()
        reader.states, reader.relevant, reader.dirty, reader.changed = {}, {ALARM}, set(), asyncio.Event()
        reader.state_events, reader.on_alarm = mock.Mock(), self.m.ha.on_alarm
        reader.take_entities({'a': {ALARM: {'s': 'armed_away', 'a': {}, 'lc': now}}})
        await asyncio.sleep(0.02)
        self.assertEqual(sent, [], 'the first message is the whole list, which the next round brings')
        self.m.ha.states.update(reader.states)
        reader.states = self.m.ha.states
        with self.assertLogs('screen_manager', 'INFO') as logs:
            reader.take_entities({'c': {ALARM: {'+': {'s': 'pending', 'lc': now}}}})
            await asyncio.sleep(0.02)
        self.assertEqual(reader.dirty, {ALARM})
        self.assertRegex(logs.output[0], r'Alarm on .*: here after \d+ ms, its turn 0, made 1, answered 2')
        self.assertEqual(sent, [('hall', 4, 'pending', 'r1')])

    async def test_one_that_keeps_failing_is_asked_ever_less(self):
        # GitHub PR 535: a screen that is on but never answers got a round a second, day and night.
        rounds, slept = [], []

        async def fails(*_args, **_more):
            rounds.append(1)
            raise TimeoutError
        self.m.sync_one = fails
        hall = next(s for s in self.m.screens() if s['id'] == HALL)
        clock = [100.0]

        async def sleep(seconds):
            slept.append(seconds)
            clock[0] += seconds
        delivery = sys.modules[type(self.m).breathe.__module__]
        with mock.patch.object(delivery, 'asyncio', mock.Mock(sleep=sleep)), \
                mock.patch.object(delivery, 'time', mock.Mock(monotonic=lambda: clock[0])):
            pauses = []
            for _ in range(7):
                began = clock[0]
                with self.assertLogs('screen_manager', 'WARNING'):
                    await self.m.screen_pass(hall, None)
                pauses.append(clock[0] - began)
            self.assertEqual(pauses, [1, 2, 4, 8, 16, 30, 30], 'one late answer costs a second, as before')
            # It restarted: no waiting out a pause of half a minute.
            began = clock[0]
            back = dict(hall, status='Ready for tile configuration')
            with mock.patch.object(self.m, 'screen', lambda _inbox: back), self.assertLogs('screen_manager', 'WARNING'):
                await self.m.screen_pass(hall, None)
            self.assertEqual(clock[0] - began, 1)

            async def goes(*_args, **_more):
                return False
            self.m.sync_one = goes
            await self.m.screen_pass(hall, None)
        self.assertNotIn(HALL, self.m.failed_rounds, 'a round that went through starts it over')

    async def test_other_changes_still_come_together(self):
        self.hangs.set()
        self.change('light.hall')
        await asyncio.sleep(0.05)
        self.change('light.stairs')
        await self.until(HALL, 'light.stairs')
        self.assertEqual([dirty for who, dirty, _ in self.got if who == HALL], [frozenset({'light.hall', 'light.stairs'})])


class Lane(unittest.IsolatedAsyncioTestCase):
    """An alarm's state on its own lane (Sender.hurry, Manager.alarm_now): beside a round, never behind one."""

    async def asyncSetUp(self):
        self.record = migrate_legacy({'title': 'Hall', 'tiles': [
            {'entity': 'light.hall', 'name': 'Hall', 'slot': 0}, {'entity': ALARM, 'name': 'Alarm', 'slot': 1},
            {'entity': 'light.stairs', 'name': 'Stairs', 'slot': 2}]}, Grid(2, 3))
        tiles = compile_tiles(self.record['layout'], Grid(2, 3))
        self.values = [state_message(i, tile, {tile['entity']: {'state': 'armed_away' if tile['entity'] == ALARM else 'on', 'attributes': {}}})
                       for i, tile in enumerate(tiles)]
        self.screen = Screen()
        self.sender = Sender(self.screen.send)
        # The second tile is the alarm's: what Home Assistant says of it now, whatever a round worked out earlier.
        self.alarm, self.tile = deepcopy(self.values[1]), tiles[1]

        async def now():
            return deepcopy(self.alarm)
        self.now = now
        self.urgent = {1: (self.tile, now)}
        await self.sync(urgent=self.urgent)
        self.screen.messages.clear()

    async def sync(self, urgent):
        region = {'clock_24h': True, 'numbers': 'english', 'group_min': 1, 'percent_space': False, 'keepalive': 120}
        return await self.sender.synchronize(HALL, self.record, region, self.values, [[]], urgent=urgent)

    def sent(self):
        return [(m['op'], m.get('i'), m.get('state')) for m in self.screen.messages]

    async def test_it_goes_alone_and_once(self):
        self.alarm['state'] = 'pending'
        went = await self.sender.hurry(1, self.tile, self.now, self.sender.confirmed)
        self.assertEqual(len(went), 3, 'it says where its time went')
        self.assertEqual([row[1:] for row in self.sent()], [(1, 'pending')])
        # The round that follows has the same news and says nothing again.
        self.values[1] = deepcopy(self.alarm)
        await self.sync(urgent=self.urgent)
        self.assertEqual(len(self.screen.messages), 1)
        # Another layout on the screen: the round's business.
        self.alarm['state'] = 'disarmed'
        self.assertIsNone(await self.sender.hurry(1, self.tile, self.now, 'another'))

    async def test_a_round_that_is_behind_never_takes_it_back(self):
        # The round worked its values out before someone came in (it waited for a forecast), and sends them after.
        self.alarm['state'] = 'pending'
        await self.sender.hurry(1, self.tile, self.now, self.sender.confirmed)
        self.values[0]['state'] = 'other'
        await self.sync(urgent=self.urgent)  # its own value for the alarm is the old one still
        self.assertEqual([row[1:] for row in self.sent()], [(1, 'pending'), (0, 'other')])

    async def test_it_goes_between_the_messages_of_a_round(self):
        send = self.screen.send

        async def meanwhile(message):
            answer = await send(message)
            if message.get('i') == 0:
                self.alarm['state'] = 'pending'  # someone comes in while the round is on its way
            return answer
        self.sender.send = meanwhile
        for i in (0, 2):
            self.values[i]['state'] = 'other'
        await self.sync(urgent=self.urgent)
        self.assertEqual([row[1:] for row in self.sent()], [(0, 'other'), (1, 'pending'), (2, 'other')])

    async def test_a_screen_that_does_not_answer_starts_anew_with_the_round(self):
        self.alarm['state'] = 'pending'
        self.screen.failure = 'state'
        with self.assertRaises(TimeoutError):
            await self.sender.hurry(1, self.tile, self.now, self.sender.confirmed)
        self.assertIsNone(self.sender.session)
        self.values[1] = deepcopy(self.alarm)
        self.screen.messages.clear()
        await self.sync(urgent=self.urgent)
        self.assertIn((1, 'pending'), [row[1:] for row in self.sent()])


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class Missed(unittest.IsolatedAsyncioTestCase):
    """What changes in Home Assistant while a screen cannot be told is told once it is back. The values of its last good
    round are no answer for those: a player showed the song from before its screen's restart until the next song, and a
    light that changed once would have stood wrong until the hourly repeat (a CrowPanel, 2026-12-16)."""
    async def asyncSetUp(self):
        import test_portal
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.m = test_portal.ManagerTests.setup_manager(self, Path(tmp.name) / 'screens.json')
        self.m.ha.dirty = set()
        self.m.save('text.screen', {'title': 'Test', 'tiles': [{'entity': 'light.a', 'name': '', 'slot': 0}], 'pages': 2})
        self.info = {**self.m.screen('text.screen'), 'online': True}
        self.peer = Screen()

        async def send(message):
            return {**await self.peer.send(message), 'tile_sizes': ['single', 'wide', 'full', 'tall', 'square']}
        self.sender = self.m.page_sender('text.screen', self.info)
        self.sender.send = send

        async def nothing(*_args, **_more):
            return False
        self.m.sync_saver = self.m.ping = nothing
        self.m.supports_ping = lambda *_: True
        patch = mock.patch.object(self.m, 'answers', return_value=True)
        patch.start()
        self.addCleanup(patch.stop)
        await self.m.probe_pages('text.screen', self.info)
        await self.round(None)
        self.assertEqual(self.shown(), 'on')

    async def round(self, dirty, online=True):
        await self.m.screen_pass({**self.info, 'online': online}, dirty)

    def shown(self):
        """The light as the screen was last told, in whichever message."""
        said = [m['state'] for m in self.peer.messages if m['op'] in ('state', 'value', 'tile') and m.get('entity') == 'light.a' and 'state' in m]
        return said[-1] if said else None

    def restart(self):
        self.peer.active, self.peer.revision = False, '0' * 16
        self.peer.messages.clear()

    async def test_a_change_while_it_was_offline(self):
        await self.round(set(), online=False)
        self.m.ha.states['light.a']['state'] = 'off'
        await self.round({'light.a'}, online=False)
        self.restart()
        await self.round(set())
        self.assertEqual(self.shown(), 'off')

    async def test_a_change_in_a_round_that_failed(self):
        self.m.ha.states['light.a']['state'] = 'off'
        self.peer.failure = 'state'
        with self.assertLogs('screen_manager', 'WARNING'), mock.patch('server.asyncio.sleep', new=mock.AsyncMock()):
            await self.round({'light.a'})
        self.restart()
        await self.round(set())
        self.assertEqual(self.shown(), 'off')


if __name__ == '__main__':
    unittest.main()
