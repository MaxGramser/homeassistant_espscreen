"""A screen that keeps failing is greeted again only after a pause that grows (hello_backoff.py, docs/PAGES.md).

On 2 and 3 December and on 5 December until about 13:30 one Waveshare ESP32-P4 got two or three hellos a second, some
100 000 calls of its screen_message action a day, and Home Assistant's database grew to 18 GB: every round with it
failed, and the run loop, woken by every change of an entity it watches, opened the next one with a new hello at once.
The pure pause is tested first, then the run loop itself, driven by state changes as in Home Assistant.
"""
import asyncio
import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import AsyncMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))
from hello_backoff import FIRST_SECONDS, MOST_SECONDS, HelloBackoff  # noqa: E402


class Clock:
    def __init__(self):
        self.now = 1000.0

    def __call__(self):
        return self.now


class PauseTests(unittest.TestCase):
    def test_the_pause_doubles_up_to_five_minutes_and_starts_over_after_an_answer(self):
        clock = Clock()
        backoff = HelloBackoff(clock=clock)
        self.assertEqual(backoff.waiting('text.screen'), 0, 'a screen never failed is greeted at once')
        pauses = [backoff.failed('text.screen') for _ in range(9)]
        self.assertEqual(pauses, [5, 10, 20, 40, 80, 160, 300, 300, 300])
        self.assertEqual((FIRST_SECONDS, MOST_SECONDS), (5, 300))
        self.assertEqual(backoff.waiting('text.screen'), 300)
        clock.now += 299
        self.assertEqual(backoff.waiting('text.screen'), 1)
        clock.now += 1
        self.assertEqual(backoff.waiting('text.screen'), 0)
        backoff.answered('text.screen')
        self.assertEqual(backoff.failures('text.screen'), 0)
        self.assertEqual(backoff.failed('text.screen'), 5, 'after an answer the pause starts over')

    def test_each_screen_has_its_own_pause(self):
        backoff = HelloBackoff(clock=Clock())
        backoff.failed('text.a')
        backoff.failed('text.a')
        self.assertEqual(backoff.waiting('text.b'), 0)
        self.assertEqual(backoff.failed('text.b'), 5)
        self.assertEqual(backoff.waiting('text.a'), 10)


@unittest.skipUnless(importlib.util.find_spec('aiohttp'), 'Run using .venv-portal/bin/python for server tests')
class RunLoopTests(unittest.IsolatedAsyncioTestCase):
    """Manager.run with a screen whose hello gets no session, while Home Assistant keeps reporting state changes."""

    async def asyncSetUp(self):
        import test_portal
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.manager = test_portal.ManagerTests.setup_manager(self, Path(self.temp.name) / 'screens.json')
        self.clock = Clock()
        self.manager.hello_backoff = HelloBackoff(clock=self.clock)
        self.hellos = []
        self.grant = False

    async def answer(self, inbox, message, action=None, respond=False):
        self.assertEqual(message['op'], 'hello')
        self.hellos.append(message)
        if self.grant:
            return {'protocol': 2, 'request': message['request'], 'session': 'a' * 16, 'status': 'Session:' + 'a' * 16}
        # An answer that grants no session (page_delivery: "The running screen's protocol could not be verified").
        return {'status': 'Error: busy'}

    async def changes(self):
        """What Home Assistant does all day: an entity the app watches changes, and the loop wakes."""
        while True:
            self.manager.ha.changed.set()
            await asyncio.sleep(0.05)

    async def until(self, condition, seconds=5):
        async def wait():
            while not condition():
                await asyncio.sleep(0.02)
        await asyncio.wait_for(wait(), seconds)

    async def running(self):
        tasks = [asyncio.create_task(self.manager.run()), asyncio.create_task(self.changes())]

        async def stop():
            for task in tasks:
                task.cancel()
            for task in tasks:
                with self.assertRaises(asyncio.CancelledError):
                    await task
        self.addAsyncCleanup(stop)

    async def test_a_hello_without_an_answer_waits_longer_each_time_and_starts_over_after_one(self):
        self.manager.store.forget('text.screen')  # a screen without tiles: each round is its hello (probe_pages)
        backoff = self.manager.hello_backoff
        with patch.object(self.manager, 'answers', return_value=True), \
                patch.object(self.manager.ha, 'send', new=AsyncMock(side_effect=self.answer)):
            await self.running()
            await self.until(lambda: len(self.hellos) == 1)
            # Not again at once: two seconds of state changes, ten wakes of the loop and more, and no second hello.
            await asyncio.sleep(2)
            self.assertEqual(len(self.hellos), 1, 'a hello without an answer is not repeated at once')
            self.assertEqual(backoff.failures('text.screen'), 1)
            self.assertEqual(backoff.waiting('text.screen'), 5)
            from i18n import english
            self.assertEqual(self.manager.status['text.screen'], english('addon.status.retrying'))
            # The pause grows: 5 s, then 10 s, then 20 s.
            for pause in (5, 10, 20):
                self.clock.now += pause - 0.5
                await asyncio.sleep(1.5)
                self.assertEqual(backoff.waiting('text.screen'), 0.5, f'no hello before the {pause} s are over')
                count = len(self.hellos)
                self.clock.now += 0.5
                await self.until(lambda: len(self.hellos) == count + 1)
                await self.until(lambda: backoff.waiting('text.screen') > 0)
                self.assertEqual(backoff.waiting('text.screen'), pause * 2)
            self.assertEqual(len(self.hellos), 4)
            # The screen answers: the next round goes through and the pause starts over.
            self.grant = True
            self.clock.now += 40
            await self.until(lambda: len(self.hellos) == 5)
            await self.until(lambda: backoff.failures('text.screen') == 0)
            self.assertEqual(backoff.waiting('text.screen'), 0)
            # A later failure (the screen went away and came back) waits the first pause again, not 80 s.
            self.grant = False
            self.manager.page_senders['text.screen'].disconnected()
            await self.until(lambda: len(self.hellos) == 6)
            await self.until(lambda: backoff.failures('text.screen') == 1)
            self.assertEqual(backoff.waiting('text.screen'), 5)

    async def test_a_screen_with_tiles_is_not_greeted_again_at_once_either(self):
        # A saved layout: the round's hello comes from _sync_screen (probe_pages, then Sender.synchronize).
        backoff = self.manager.hello_backoff
        with patch.object(self.manager, 'answers', return_value=True), \
                patch.object(self.manager.ha, 'send', new=AsyncMock(side_effect=self.answer)):
            self.manager.save('text.screen', {'title': 'Test', 'tiles': [{'entity': 'light.a', 'name': '', 'slot': 0}], 'pages': 2})
            await self.running()
            await self.until(lambda: len(self.hellos) == 1)
            await asyncio.sleep(2)
            self.assertEqual(len(self.hellos), 1)
            self.assertEqual(backoff.waiting('text.screen'), 5)
            self.clock.now += 5
            await self.until(lambda: len(self.hellos) == 2)
            await self.until(lambda: backoff.waiting('text.screen') == 10)


if __name__ == '__main__':
    unittest.main()
