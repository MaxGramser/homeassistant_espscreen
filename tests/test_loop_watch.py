"""What holds the app's event loop is named (screen_manager/app/loop_watch.py)."""
import asyncio
import sys
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
import loop_watch  # noqa: E402


class Watch(unittest.IsolatedAsyncioTestCase):
    async def test_a_piece_of_work_that_holds_the_loop_is_named(self):
        watch = loop_watch.LoopWatch(late=0.1)
        task = asyncio.ensure_future(watch.run())
        await asyncio.sleep(0.15)
        self.assertEqual(watch.said(), [], 'a loop that keeps its beat has nothing to say')
        with mock.patch.object(loop_watch, 'HERE', str(Path(__file__).parent)):
            self.heavy()
        rows = watch.said()
        task.cancel()
        self.assertEqual(len(rows), 1)
        where, total, worst = rows[0]
        self.assertTrue(where.startswith('test_loop_watch.py:heavy'), where)
        self.assertGreaterEqual(total, 0.5)
        self.assertGreaterEqual(worst, 0.6)
        await asyncio.sleep(0.1)
        self.assertFalse(watch.thread.is_alive(), 'the thread ends with the loop')

    def test_a_thread_that_hardly_gets_a_turn_counts_the_time_and_not_its_looks(self):
        watch = loop_watch.LoopWatch(clock=lambda: 0.0)
        for now in (0.05, 0.10, 0.9, 1.6):
            watch.look(now, None)
        self.assertEqual(watch.said(), [('outside the app', 1.5, 1.6)])

    def heavy(self):
        end = time.monotonic() + 0.8
        while time.monotonic() < end:
            pass


if __name__ == '__main__':
    unittest.main()
