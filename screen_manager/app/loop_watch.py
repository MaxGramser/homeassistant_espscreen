"""What keeps the app from answering: its one event loop, watched from a thread beside it.

Everything the app does for Home Assistant, the screens and the editor takes turns on one loop. A piece of work that holds
it for half a second holds an alarm's state for as long (2026-12-13). The loop beats every BEAT seconds; when a beat is
LATE, the thread looks where the loop stands and keeps that place with how long it stood there. Once a SAY seconds the log
names the places that held it longest, so a report says what to make faster instead of that the app is slow.
"""
import asyncio
import logging
import sys
import threading
import time
from collections import Counter
from pathlib import Path

LOG = logging.getLogger('screen_manager')
BEAT, LATE, SAY = 0.05, 0.25, 600
FIRST = 120  # the first time after a start, which has work of its own
HERE = str(Path(__file__).parent)


def place(frame):
    """Where a thread stands, in this app's own words: "screens.py:screens < delivery.py:sync_rounds", the innermost first."""
    own = []
    while frame is not None:
        code = frame.f_code
        if code.co_filename.startswith(HERE) and code.co_filename != __file__:
            own.append(f'{Path(code.co_filename).name}:{code.co_name}')
        frame = frame.f_back
    return ' < '.join(own[:4]) or 'outside the app'


class LoopWatch:
    def __init__(self, clock=time.monotonic, late=LATE):
        self.clock, self.late = clock, late
        self.beat, self.thread, self.ended = clock(), None, threading.Event()
        self.looked = self.beat
        self.held, self.worst = Counter(), {}

    def look(self, now, frame):
        """One look of the thread: counts the time since its last one for the place, when the loop is late. The time and
        not the looks: on a busy machine the thread itself gets fewer turns."""
        since, self.looked = now - max(self.looked, self.beat), now
        if now - self.beat < self.late:
            return
        where = place(frame)
        self.held[where] += since
        self.worst[where] = max(self.worst.get(where, 0), now - self.beat)

    def said(self):
        """The places that held the loop since it was last asked, the longest first, and forgets them."""
        rows = [(where, round(total, 1), round(self.worst[where], 1)) for where, total in self.held.most_common(5) if total >= 0.5]
        self.held, self.worst = Counter(), {}
        return rows

    async def run(self):
        main = threading.get_ident()

        def watch():
            while not self.ended.wait(BEAT):
                self.look(self.clock(), sys._current_frames().get(main))
        self.beat = self.looked = self.clock()
        self.thread = threading.Thread(target=watch, name='loop watch', daemon=True)
        self.thread.start()
        told = self.clock() - SAY + FIRST
        try:
            while True:
                await asyncio.sleep(BEAT)
                self.beat = self.clock()
                if self.beat - told >= SAY:
                    told = self.beat
                    for where, total, worst in self.said():
                        LOG.info('The app was held for %s s in all, %s s at most, by %s', total, worst, where)
        finally:
            self.ended.set()
