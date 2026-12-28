"""Room for a camera's large pictures (GitHub #540), for camera_rtc. It is imported there when a camera plays, since aiortc
is loaded only then. tests/test_camera_source.py

aiortc 1.15 holds 128 packets of a picture that is still coming in, about 150 KB. Of a larger one it threw the beginning
away: a camera whose key frames are larger was drawn over an old picture for minutes, in wrong colours, while it was asked
for a new key frame with every one that came. More room for every camera is no answer: after a packet that never comes
again the picture stands still until the buffer is full, which takes a small camera seconds."""
from aiortc.jitterbuffer import JitterBuffer, JitterFrame

import build_memory

SMALLEST = 128   # what aiortc holds, a power of 2 as every size here
LARGEST = 2048   # about 2.4 MB: a key frame of a 4K camera. Eight cameras at once (live_stream.MAX_STREAMS) hold 20 MB
FREE_MB = 100    # with less free on the host it does not grow: a wrong picture is better than an app Linux stops


class PictureBuffer(JitterBuffer):
    """aiortc's buffer, twice as large each time one picture alone fills it. `grown(capacity)` hears of it; `free` says
    how many MB the host has left, or None where that is not known."""

    def __init__(self, capacity=SMALLEST, grown=None, free=build_memory.available_mb):
        super().__init__(capacity=capacity, is_video=True)
        self.grown, self.free = grown, free
        self.start, self.length = None, 0  # the first picture's packets in a row, as far as they were looked at

    def add(self, packet):
        if self._origin is not None and self._capacity < LARGEST:
            ahead = (packet.sequence_number - self._origin) & 0xffff
            # Further ahead the numbers jumped, and what is held is of no use.
            if self._capacity <= ahead < 2 * self._capacity and self.one_picture() and self.room():
                self.grow()
        return super().add(packet)

    def one_picture(self):
        """Whether all it holds is of one picture. With a packet missing for good it soon holds several."""
        return len({held.timestamp for held in self._packets if held is not None}) == 1

    def room(self):
        free = self.free()
        return free is None or free >= FREE_MB

    def _remove_frame(self, sequence_number):
        """The first picture once the packet after it is here, as aiortc's own. That one starts at the first packet again
        for every packet that comes, which took a picture of 2000 packets half a second of the app; this goes on where it
        was."""
        if self.start != self._origin:
            self.start, self.length = self._origin, 0
        first = self._packets[self._origin % self._capacity]
        while self.length < self._capacity:
            packet = self._packets[(self._origin + self.length) % self._capacity]
            if packet is None:
                return None
            if packet.timestamp != first.timestamp:
                parts = [self._packets[(self._origin + at) % self._capacity]._data for at in range(self.length)]
                self.remove(self.length)
                return JitterFrame(data=b''.join(parts), timestamp=first.timestamp)
            self.length += 1
        return None

    def grow(self):
        held, self._capacity = self._packets, 2 * self._capacity
        self._packets = [None] * self._capacity
        for packet in held:
            if packet is not None:
                self._packets[packet.sequence_number % self._capacity] = packet
        if self.grown is not None:
            self.grown(self._capacity)
