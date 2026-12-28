"""The memory of the app as a process, on the Linux a Raspberry Pi runs it on.

Python lets a photo go, but Linux's own allocator (glibc) keeps what it had for it: its rule for what is a large block
grows to 32 MB as large blocks come and go, so a decoder's buffers of some 10 MB end up between the small ones and stay.
After a few photos of an iPhone that was 200 MB nothing used (docs/STORAGE.md, "What was measured").

A live camera's pictures are smaller blocks, taken by a thread of their own for every session, and glibc keeps a pool for
each thread. Opening and closing three cameras eight times left some 400 MB nothing used (docs/CAMERA.md, "Memory of the
app"), so a while after a camera ends the app asks glibc for what is free."""
import asyncio
import ctypes
import logging
import time

LOG = logging.getLogger(__name__)
GIVE_BACK_SECONDS = 5   # a page of cameras closes together: one time for all of them
TOLD_MB = 20            # less than this given back is no line in the log

# glibc's mallopt: from this size on a block is taken from the system by itself, and is the system's again the moment it
# is let go. A page of the editor or a tile's picture is smaller and costs nothing more.
M_MMAP_THRESHOLD, LARGE = -3, 1024 * 1024


def large_apart():
    """Once, as the app starts. False on a system with another allocator, where nothing changes."""
    try:
        return bool(ctypes.CDLL(None).mallopt(M_MMAP_THRESHOLD, LARGE))
    except (OSError, AttributeError):
        return False


def in_use():
    """The MB of memory this process has in use, or None on a system without /proc."""
    try:
        with open('/proc/self/status', encoding='ascii') as status:
            return next(int(line.split()[1]) // 1024 for line in status if line.startswith('VmRSS:'))
    except (OSError, StopIteration, ValueError):
        return None


def give_back():
    """What glibc holds and nothing uses goes back to the system. In a thread: it takes some milliseconds."""
    before, started = in_use(), time.monotonic()
    try:
        ctypes.CDLL(None).malloc_trim(0)
    except (OSError, AttributeError):
        return
    after, took = in_use(), (time.monotonic() - started) * 1000
    if before is not None and after is not None and before - after >= TOLD_MB:
        LOG.info('Memory: %d MB given back, %d MB in use (%.0f ms)', before - after, after, took)


waiting = None  # the loop that gives back in a moment


def give_back_soon():
    """give_back once, GIVE_BACK_SECONDS from the first call."""
    global waiting
    loop = asyncio.get_running_loop()
    if waiting is loop:
        return
    waiting = loop

    def now():
        global waiting
        waiting = None
        loop.run_in_executor(None, give_back)
    loop.call_later(GIVE_BACK_SECONDS, now)
