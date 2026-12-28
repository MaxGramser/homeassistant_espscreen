"""What a camera gives (docs/CAMERA.md, "Live on the P4 boards"; docs/PICTURE_ARCHITECTURE.md, section 4): its newest
picture and its sound, for every screen that watches it live.

Most of the work a live camera costs lands on Home Assistant's host, often a Raspberry Pi, so each kind of camera takes
the cheapest road there is (measured 2026-10-10 on an EZVIZ, 1080p main stream and 512 x 288 substream):

- A camera with a stream (an RTSP camera through generic, ONVIF, Reolink, UniFi and others) comes through Home
  Assistant's own WebRTC (its built-in go2rtc relays the camera's H.264 as it is): 0.12 s behind the camera, frame by
  frame, where Home Assistant's LL-HLS was 0.6 to 1.2 s behind and came in bursts of a second. The H.264 is decoded
  here (aiortc, PyAV), the only place that can: the P4 has an H.264 encoder, no decoder. Decoding costs what the
  camera's resolution costs, so a camera's low-resolution stream (its substream entity) is the light one. Its JPEG is
  made straight from the decoder's YUV with ffmpeg's encoder, at the camera's own size (1 ms for 512 x 288 on a PC,
  where Pillow from RGB took 3), or scaled down to the room where the camera is larger (7 ms for 1080p to 720p, Pillow
  19). Until WebRTC's first frame (it waits for the camera's next key frame, seconds on some cameras) the screen gets
  the camera's still, each such part marked `X-Picture: still`: the screen turns a loader over it until the first part
  without the mark (live_view.h, "Until it is live"). A screen that knows no mark shows it as any picture.
- Any other camera (a snapshot camera, an ESPHome camera, a picture an integration draws) gives its snapshot, asked
  again as soon as the last came. A JPEG the P4 decodes as it is (baseline, at most MAX_SIDE a side) goes out untouched,
  which costs this app nothing; anything else is made into one.

One source per camera, shared by every screen that watches it; it stops a few seconds after the last one stops. What a
screen gets of a frame is live_pictures', how it travels live_stream's.

Every decoded WebRTC frame is looked at before a screen gets it (FrameWatch): one the decoder marks corrupt is left out
and the one before stays; a gap in the frames' timestamps, a frame much brighter than the one before and the one after
(a "flash"), the packets lost on the way, the NACKs and PLIs this app sent back and the frames live_pictures could not
make into a JPEG the screen takes are counted, and said every FRAME_REPORT_SECONDS when any is not 0. With the file
DUMP_MARK in Home Assistant's config folder, each flagged frame and the two before and after it are kept as JPEGs.
"""
import asyncio
import logging
import time

import app_memory
import camera_rtc
import catalogue
from frame_watch import DUMP_MARK, FrameDump, FrameWatch
import live_pictures
from redaction import without_login

LOG = logging.getLogger(__name__)


def webrtc_here():
    """Whether this install can take WebRTC at all (aiortc): without it a camera's snapshots never try it again."""
    try:
        import aiortc  # noqa: F401
    except ImportError:
        return False
    return True


LINGER_SECONDS = 5        # a camera nobody watches any more stops after this (a screen that asks again at once finds it)
SNAPSHOT_FPS = 15         # a camera without a stream is asked no more often than this
WEBRTC_RETRY_SECONDS = 60  # a camera on its snapshots while watched tries WebRTC again this often
# The first try again comes sooner: a camera that wakes slowly (a battery doorbell, about 20 s until its first frame)
# streams by then, and a doorbell's live view, opened for the ring, may not last until WEBRTC_RETRY_SECONDS.
WEBRTC_FIRST_RETRY_SECONDS = 5
STILL_SECONDS = 2          # the camera's still, again this often, until WebRTC's first frame (the screen's
                           # live_view::QUIET_MS closes a stream silent for 6 s)
DOOR_VOICE = 12           # of the high byte of a 16-bit sample: louder than this, someone speaks there
SOUND_RATE = 16000        # a full view's sound: 16-bit mono at this rate (the board's resampler makes it its bus's)
# A camera with a stream of its own (CameraEntityFeature.STREAM, by its name in Home Assistant's source).
STREAM_FEATURE = catalogue.bits('camera', 'STREAM')
class Frame:
    """A camera's picture; `still` when it is the camera's still from before its stream came."""
    __slots__ = ('number', 'jpeg', 'video', 'at', 'still')

    def __init__(self, number, jpeg=None, video=None, still=False):
        self.number, self.jpeg, self.video, self.at, self.still = number, jpeg, video, time.monotonic(), still


class Source:
    """The newest picture of one camera, for every screen that watches it."""

    def __init__(self, feed, entity, streams):
        self.feed, self.entity, self.streams = feed, entity, streams
        self.frame, self.number, self.viewers = None, 0, 0
        self.changed = asyncio.Condition()
        self.task, self.idle_since = None, None
        self.route = 'snapshot'
        # When the way to the first picture went by, in seconds after the source started (the log of the first picture).
        self.started, self.marks = time.monotonic(), {}
        # The screens that listen to the camera's sound (a queue each), its WebRTC session of its own, and whether the
        # pictures' session brings it along (a screen with a speaker watches: `wants_sound`).
        self.listeners, self.sound, self.quiet_since = set(), None, None
        self.wants_sound = self.sound_along = False
        self.resampler = None
        self.sound_dropped = 0  # parts of sound a listener's full queue lost since the last report (camera_rtc.Lag)
        self.watch, self.stills = None, 0  # the frame watch of its WebRTC pictures; the stills among them
        self.webrtc_tries = 0  # WebRTC sessions that gave no frame since it last did, while watched (run)
        self.snapshots_since = None  # when its snapshots took over from WebRTC
        self.loud_at = 0.0  # when its sound last held a voice (the Talk key turns the screen's microphone down meanwhile)

    def mark(self, what):
        self.marks.setdefault(what, time.monotonic() - self.started)

    async def publish(self, jpeg=None, video=None, still=False):
        # A still after the stream's first frame would stand between live pictures: counted (the frame watch says it).
        self.stills += bool(still and self.watch is not None and self.watch.total['frames'])
        self.number += 1
        self.frame = Frame(self.number, jpeg, video, still)
        async with self.changed:
            self.changed.notify_all()

    async def next(self, after, timeout):
        """The newest picture after `after`, or None when the camera gave none for `timeout` seconds."""
        try:
            async with self.changed:
                await asyncio.wait_for(self.changed.wait_for(lambda: self.frame and self.frame.number > after), timeout)
        except asyncio.TimeoutError:
            return None
        return self.frame

    def start(self):
        if self.task is None or self.task.done():
            self.started, self.marks = time.monotonic(), {}
            self.task = asyncio.create_task(self.run())

    async def run(self):
        """Pictures while anyone watches: WebRTC for a camera with a stream, its still until the first frame and if
        WebRTC fails; snapshots for any other camera. A camera whose WebRTC gave no frame sends its snapshots and tries
        WebRTC again every WEBRTC_RETRY_SECONDS while it is watched: a camera back from its privacy mode, or a go2rtc that
        came back, plays live again without anyone closing it. The first try again comes after
        WEBRTC_FIRST_RETRY_SECONDS, for a camera that was only slow to wake."""
        try:
            if not self.streams or not webrtc_here():
                await self.snapshots()
                return
            self.webrtc_tries = 0
            while not await self.webrtc():
                self.webrtc_tries += 1
                if self.webrtc_tries == 1:
                    self.snapshots_since = time.monotonic()
                wait = WEBRTC_FIRST_RETRY_SECONDS if self.webrtc_tries == 1 else WEBRTC_RETRY_SECONDS
                if not await self.snapshots(until=time.monotonic() + wait):
                    return
        except asyncio.CancelledError:
            raise
        except Exception as error:  # noqa: BLE001 - a camera that fails ends its streams; screens ask again
            LOG.warning('Live %s ended: %s', self.entity, without_login(error))
        finally:
            self.frame = None  # up to 3 MB for 1080p, and old by the time anyone watches again
            app_memory.give_back_soon()

    def watched(self):
        return self.viewers > 0 or (self.idle_since and time.monotonic() - self.idle_since < LINGER_SECONDS)

    async def snapshots(self, until=None, stop=None):
        """The camera's snapshots while it is watched, or `until` that time: True when it stopped for `until`. With
        `stop`, until that event: the snapshots of a camera that tries WebRTC again go on until its first frame."""
        if stop is None:
            self.route = 'snapshot'
        failures = 0
        while self.watched() and not (stop and stop.is_set()):
            if until is not None and time.monotonic() >= until:
                return True
            started = time.monotonic()
            try:
                raw = await self.feed.fetch(self.entity)
                failures = 0
                if raw and not (stop and stop.is_set()):
                    await self.publish(jpeg=raw)
            except asyncio.CancelledError:
                raise
            except Exception as error:  # noqa: BLE001 - tried again, a little later each time
                failures += 1
                if failures == 1:
                    LOG.info('Live %s: no snapshot (%s)', self.entity, type(error).__name__)
                await asyncio.sleep(min(10, failures))
            await asyncio.sleep(max(0.0, 1 / SNAPSHOT_FPS - (time.monotonic() - started)))
        return False

    async def webrtc(self):
        """Home Assistant's WebRTC of the camera's pictures until nobody watches; False when it gave no frame (no WebRTC
        here, no aiortc in this install, a camera go2rtc cannot relay): the snapshots take over. The camera's stills go
        first: WebRTC waits for the camera's next key frame."""
        first = asyncio.Event()
        # Until its first frame: the camera's still every STILL_SECONDS, or on a try again its snapshots as they went.
        still = asyncio.create_task(self.snapshots(stop=first) if self.webrtc_tries else self.stills_until(first))

        async def take(kind, frame):
            if kind == 'audio':
                self.heard(frame)
                return
            self.mark('first WebRTC frame')
            if not first.is_set() and self.webrtc_tries:
                LOG.info('Live %s: WebRTC works again at try %d, after %.0f s of snapshots', self.entity,
                         self.webrtc_tries + 1, time.monotonic() - self.snapshots_since)
            first.set()
            if self.watch.feed(frame):
                await self.publish(video=frame)
        try:
            self.route = 'webrtc'
            self.watch = FrameWatch(self.entity, dump=FrameDump(self.entity) if DUMP_MARK.exists() else None)
            live_pictures.refused.pop(self.entity, None)
            live_pictures.not_turned.pop(self.entity, None)
            self.stills = 0
            # The sound along in the same session when a screen with a speaker watches: the full view has it at once.
            self.sound_along = self.wants_sound
            # A session of the sound's own (hear, started by a listener while the pictures went without sound: a tile,
            # then the full view) ends now: with both, every listener got the sound twice, shifted, and heard small
            # snippets out of joint (a Guition 10.1 showing a reTerminal D1001 full screen, 2026-10-29).
            if self.sound_along and self.sound is not None and not self.sound.done():
                self.sound.cancel()
            # A try again after the first says nothing of its failure: the log said it once, and says it works again.
            return await self.rtc(('video', 'audio') if self.sound_along else ('video',), take, self.watched,
                                  quiet=self.webrtc_tries > 0)
        finally:
            self.sound_along = False
            still.cancel()
            # The sound went along with this session: listeners that stay get a session of the sound's own again.
            if self.listeners and self.streams and (self.sound is None or self.sound.done()):
                self.sound = asyncio.create_task(self.hear())

    async def rtc(self, kinds, take, keep, quiet=False):
        """One WebRTC session for the camera's `kinds` ('video', 'audio'): `take(kind, frame)` for each frame while
        `keep()`. False when it gave no frame; `quiet` leaves out the log line that says so."""
        if not webrtc_here():
            return False
        try:
            await camera_rtc.Session(self, kinds, take, keep).run()
        except camera_rtc.NoFrame as why:
            if not quiet:
                LOG.info('Live %s: no WebRTC %s (%s); its snapshots meanwhile, WebRTC again in %d s, then every %d s',
                         self.entity, kinds[0], why, WEBRTC_FIRST_RETRY_SECONDS, WEBRTC_RETRY_SECONDS)
            return False
        return True

    # ---- The camera's sound, for a full view with a speaker: 16-bit mono at SOUND_RATE, in parts as it comes ----
    def listening(self):
        return bool(self.listeners) or (self.quiet_since and time.monotonic() - self.quiet_since < LINGER_SECONDS)

    def listen(self, queue):
        self.listeners.add(queue)
        self.quiet_since = None
        # Sound that comes along with the pictures already needs no session of its own.
        if self.streams and not self.sound_along and (self.sound is None or self.sound.done()):
            self.sound = asyncio.create_task(self.hear())

    def heard(self, frame):
        """A frame of the camera's sound, made 16-bit mono at SOUND_RATE and handed to every listener; a listener that
        falls behind loses its oldest part. Nobody listening: dropped."""
        if not self.listeners:
            return
        if self.resampler is None:
            import av
            self.resampler = av.AudioResampler(format='s16', layout='mono', rate=SOUND_RATE)
        for out in self.resampler.resample(frame):
            data = bytes(out.planes[0])[:out.samples * 2]
            if len(data) >= 2 and max(data[1::2]) > DOOR_VOICE and min(data[1::2]) < 256 - DOOR_VOICE:
                self.loud_at = time.monotonic()  # someone speaks at the door (voice switching, docs/CALLS.md)
            for queue in list(self.listeners):
                if queue.full():
                    queue.get_nowait()
                    self.sound_dropped += 1
                queue.put_nowait(data)

    def unlisten(self, queue):
        self.listeners.discard(queue)
        if not self.listeners:
            self.quiet_since = time.monotonic()

    async def hear(self):
        """The camera's sound through Home Assistant's WebRTC (a session of its own, only while someone listens),
        made 16-bit mono at SOUND_RATE and handed to every listener; a listener that falls behind loses its oldest."""
        async def take(kind, frame):
            self.heard(frame)
        try:
            await self.rtc(('audio',), take, self.listening)
        except asyncio.CancelledError:
            raise
        except Exception as error:  # noqa: BLE001 - no sound, the pictures go on
            LOG.info('Live %s: no sound (%s)', self.entity, without_login(error))

    async def stills_until(self, first):
        """The camera's still, again every STILL_SECONDS, until WebRTC's first frame. A single still left the screen
        without a byte while a camera took longer for its key frame than the screen waits (live_view::QUIET_MS): it
        closed the stream, went black and asked again, over and over."""
        while not first.is_set():
            started = time.monotonic()
            try:
                raw = await self.feed.fetch(self.entity)
                self.mark('still')
                if raw and not first.is_set():
                    await self.publish(jpeg=raw, still=True)
            except asyncio.CancelledError:
                raise
            except Exception:  # noqa: BLE001 - only the pictures before the stream's; the next is tried
                pass
            await asyncio.sleep(max(0.0, STILL_SECONDS - (time.monotonic() - started)))
