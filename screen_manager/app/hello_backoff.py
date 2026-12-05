"""The pause before a screen is greeted again after a round with it failed (docs/PAGES.md, "A screen that keeps failing").

A round with a screen of protocol 2 opens with a hello (page_delivery.Sender._hello), and a round that fails (a hello
without a session, an answer that did not come, a packet the screen did not take) ends its session, so the next round
greets it again. The run loop wakes on every change of an entity it watches, the screen's own among them, so without a
pause a screen that keeps failing was greeted two or three times a second, each an action call that Home Assistant
writes to its database (some 100 000 a day). The pause starts at FIRST_SECONDS, doubles with every failure in a row up
to MOST_SECONDS, and starts over once a round with the screen goes through.

Knows nothing of screens or Home Assistant: a key, a clock and the failures in a row. Tested in tests/test_hello_backoff.py.
"""
import time

FIRST_SECONDS = 5
MOST_SECONDS = 300


class HelloBackoff:
    def __init__(self, first=FIRST_SECONDS, most=MOST_SECONDS, clock=time.monotonic):
        self.first, self.most, self.clock = first, most, clock
        self._failures = {}
        self._due = {}

    def waiting(self, key):
        """Seconds before `key` may be greeted again, 0 when it may be now."""
        due = self._due.get(key)
        return max(0.0, due - self.clock()) if due is not None else 0.0

    def failed(self, key):
        """A round with `key` failed: the pause before its next hello, doubled for each failure before it in a row."""
        failures = self._failures.get(key, 0)
        pause = min(self.most, self.first * 2 ** failures)
        self._failures[key] = failures + 1
        self._due[key] = self.clock() + pause
        return pause

    def answered(self, key):
        """A round with `key` went through: its next failure waits FIRST_SECONDS again."""
        self._failures.pop(key, None)
        self._due.pop(key, None)

    def failures(self, key):
        """How many rounds with `key` failed in a row."""
        return self._failures.get(key, 0)
