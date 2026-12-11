"""The add-on's log without the floods of the libraries it brings (installed at the start, server.py).

A camera's WebRTC (camera_source.py, aiortc) warns once for every packet its H.264 decoder cannot read: a stream that
breaks up writes thousands of the same line a minute, and a troubleshooting report's last 1500 lines held little else
(TR-ZFE8J8: 1078 of them). aioice writes every check of every candidate pair at INFO. The first of a repeated line still
shows, then one a minute at most with how many were left out; aioice says what goes wrong only.
"""
import logging
import time

# Loggers whose every line repeats: at most one of each message a minute, after the first.
REPEATING = ('aiortc.codecs.h264',)
# Loggers that speak at INFO of every step: their warnings only.
CHATTY = ('aioice.ice',)
EVERY_SECONDS = 60.0


class Repeats(logging.Filter):
    """Lets a message through the first time and then once per `every` seconds, saying how many were held back."""

    def __init__(self, every=EVERY_SECONDS, clock=time.monotonic):
        super().__init__()
        self.every, self.clock, self.seen = every, clock, {}

    def filter(self, record):
        key = (record.name, record.levelno, str(record.msg)[:60])
        now = self.clock()
        last, held = self.seen.get(key, (None, 0))
        if last is not None and now - last < self.every:
            self.seen[key] = (last, held + 1)
            return False
        if held:
            record.msg = f'{record.msg} ({held} more like it in the last minute)'
        self.seen[key] = (now, 0)
        if len(self.seen) > 64:
            self.seen.pop(next(iter(self.seen)))
        return True


def install():
    for name in REPEATING:
        logger = logging.getLogger(name)
        if not any(isinstance(item, Repeats) for item in logger.filters):
            logger.addFilter(Repeats())
    for name in CHATTY:
        logging.getLogger(name).setLevel(logging.WARNING)
