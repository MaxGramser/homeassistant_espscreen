"""The memory of the app as a process, on the Linux a Raspberry Pi runs it on.

Python lets a photo go, but Linux's own allocator (glibc) keeps what it had for it: its rule for what is a large block
grows to 32 MB as large blocks come and go, so a decoder's buffers of some 10 MB end up between the small ones and stay.
After a few photos of an iPhone that was 200 MB nothing used (docs/STORAGE.md, "What was measured")."""
import ctypes

# glibc's mallopt: from this size on a block is taken from the system by itself, and is the system's again the moment it
# is let go. A page of the editor or a tile's picture is smaller and costs nothing more.
M_MMAP_THRESHOLD, LARGE = -3, 1024 * 1024


def large_apart():
    """Once, as the app starts. False on a system with another allocator, where nothing changes."""
    try:
        return bool(ctypes.CDLL(None).mallopt(M_MMAP_THRESHOLD, LARGE))
    except (OSError, AttributeError):
        return False
