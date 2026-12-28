"""What a camera gives (screen_manager/app/camera_source.py, docs/CAMERA.md "Live on the P4 boards"): a camera with a
stream until WebRTC's first frame, its stills first, and an offer Home Assistant refuses giving way to the snapshots."""
import asyncio
import contextlib
import importlib.util
import io
from pathlib import Path
import re
import sys
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import camera_rtc  # noqa: E402
import camera_source  # noqa: E402
import frame_watch  # noqa: E402
import live_stream  # noqa: E402
from PIL import Image  # noqa: E402


def jpeg(width, height, **options):
    out = io.BytesIO()
    Image.new('RGB', (width, height), (40, 120, 200)).save(out, 'JPEG', **options)
    return out.getvalue()


def home_assistant(answer):
    """A websocket of Home Assistant's (link.websocket): `answer(socket, data)` for each message sent, and what it says
    with `socket.say` is what the app reads."""
    class Message:
        def __init__(self, data):
            self.data = data

        def json(self):
            return self.data

    class Socket:
        def __init__(self):
            self.said = asyncio.Queue()

        def say(self, **data):
            self.said.put_nowait(Message(data))

        async def send_json(self, data):
            await answer(self, data)

        def __aiter__(self):
            return self

        async def __anext__(self):
            return await self.said.get()

    @contextlib.asynccontextmanager
    async def websocket():
        yield Socket()
    return websocket


class Picture:
    """A decoded frame as the watch reads it: its timestamp, the decoder's corrupt and key flags, and its brightness."""

    def __init__(self, pts, y=100.0, corrupt=False, key=False):
        self.pts, self.y, self.is_corrupt, self.key_frame = pts, y, corrupt, key


class FrameWatch(unittest.TestCase):
    """Every decoded WebRTC frame before a screen gets it (frame_watch.FrameWatch): corrupt ones left out, gaps in the
    timestamps and flash frames counted, and one line every FRAME_REPORT_SECONDS when anything was."""

    def watch(self):
        self.now = [0.0]
        return frame_watch.FrameWatch('camera.porch', clock=lambda: self.now[0], brightness=lambda frame: frame.y)

    def test_a_steady_stream_shows_every_frame_and_says_nothing(self):
        watch = self.watch()
        self.assertTrue(all(watch.feed(Picture(i * 6000, y=100 + (i % 3))) for i in range(30)))
        self.now[0] = frame_watch.FRAME_REPORT_SECONDS
        self.assertIsNone(watch.line(), 'quiet while only frames came')
        self.assertEqual((watch.total['frames'], watch.total['gaps'], watch.total['flashes']), (30, 0, 0))

    def test_a_corrupt_frame_is_left_out_and_counted(self):
        watch = self.watch()
        self.assertTrue(watch.feed(Picture(0)))
        with self.assertLogs(frame_watch.LOG, 'INFO'):
            self.assertFalse(watch.feed(Picture(6000, corrupt=True)))
        self.assertTrue(watch.feed(Picture(12000)))
        self.now[0] = frame_watch.FRAME_REPORT_SECONDS
        self.assertIn('1 corrupt', watch.line())

    def test_a_flash_is_a_bright_frame_or_a_second_of_them_that_falls_back(self):
        watch = self.watch()
        for i, y in enumerate((80, 80, 80, 130, 81, 80)):
            if y == 81:
                with self.assertLogs(frame_watch.LOG, 'WARNING') as said:
                    watch.feed(Picture(i * 6000, y=y))
                self.assertIn('flash at pts 18000, 1 frame(s)', said.output[0])
            else:
                watch.feed(Picture(i * 6000, y=y))
        self.assertEqual(watch.total['flashes'], 1)
        # Half a second of a brighter picture, as a camera's exposure jumps, then back.
        longer = self.watch()
        with self.assertLogs(frame_watch.LOG, 'WARNING') as said:
            for i, y in enumerate((70, 72, 71, 70, 110, 140, 150, 140, 120, 100, 80, 72, 71)):
                longer.feed(Picture(i * 6000, y=y))
        self.assertEqual(longer.total['flashes'], 1)
        self.assertIn('5 frame(s): brightness 71, up to 150, then 100', said.output[0])
        # A light that goes on and stays on is no flash; nor is a small step on a dark picture.
        steady = self.watch()
        for i, y in enumerate([80] * 5 + [130] * 30 + [20, 20, 20, 26, 20]):
            steady.feed(Picture(i * 6000, y=y))
        self.assertEqual(steady.total['flashes'], 0)

    def test_missing_frames_are_counted_from_the_usual_step(self):
        watch = self.watch()
        for i in range(10):
            watch.feed(Picture(i * 6000))
        watch.feed(Picture(9 * 6000 + 3 * 6000))  # two frames never came
        watch.feed(Picture(13 * 6000))
        self.assertEqual(watch.total['gaps'], 2)
        self.assertTrue(watch.feed(Picture(None)), 'a frame without a timestamp is shown and not measured')

    def test_the_line_has_the_transport_and_the_jpegs_and_the_totals_come_anyway(self):
        watch = self.watch()
        watch.feed(Picture(0, key=True))
        self.assertIsNone(watch.line(lost=3), 'not before its time')
        self.now[0] = frame_watch.FRAME_REPORT_SECONDS
        told = watch.line(lost=5, nacks=4, plis=1, refused=2, stills=1)
        self.assertIn('1 frames (1 key)', told)
        self.assertIn('5 packets lost, 4 NACKs and 1 PLIs sent; 2 JPEGs the screen would refuse, 1 stills', told)
        self.assertNotIn('not turned', told)
        self.now[0] += frame_watch.FRAME_REPORT_SECONDS
        self.assertIsNone(watch.line(lost=5, nacks=4, plis=1, refused=2, stills=1), 'nothing new: quiet')
        # Pictures for a turned glass that went upright (live_pictures.not_turned) are said when there are any.
        self.now[0] += frame_watch.FRAME_REPORT_SECONDS
        told = watch.line(lost=5, nacks=4, plis=1, refused=2, stills=1, not_turned=3)
        self.assertIn('0 stills, 3 pictures not turned for a turned glass in', told)
        self.now[0] = frame_watch.FRAME_TOTALS_SECONDS
        self.assertIn('since the stream began', watch.line(lost=5))

    def test_the_brightness_of_a_real_frame(self):
        try:
            import av
        except ImportError:
            self.skipTest('PyAV is not installed here (the add-on image has it)')
        dark = av.VideoFrame.from_image(Image.new('RGB', (1280, 720), (20, 20, 20)))
        bright = av.VideoFrame.from_image(Image.new('RGB', (1280, 720), (240, 240, 240)))
        self.assertLess(frame_watch.luma(dark), 40)
        self.assertGreater(frame_watch.luma(bright), 200)


class FrameDump(unittest.TestCase):
    """The evidence of a flagged frame: it, the two before it and the two after it as JPEGs, at most DUMP_MOST in all."""

    def test_a_flash_keeps_five_frames_and_the_oldest_go(self):
        try:
            import av
        except ImportError:
            self.skipTest('PyAV is not installed here (the add-on image has it)')
        import tempfile

        def frame(pts, grey):
            made = av.VideoFrame.from_image(Image.new('RGB', (64, 36), (grey, grey, grey)))
            made.pts = pts
            return made

        async def run(folder):
            dump = frame_watch.FrameDump('camera.porch', folder=folder, most=6)
            watch = frame_watch.FrameWatch('camera.porch', dump=dump)
            for i, grey in enumerate((60, 60, 60, 220, 60, 60, 60, 60)):
                watch.feed(frame(i, grey))
            # A frame of 1080p is kept small.
            self.assertEqual(dump.recent[-1].width, min(frame_watch.FrameDump.THUMB_WIDTH, 64))
            await asyncio.sleep(0.5)  # the JPEGs are written in a thread
            return watch

        with tempfile.TemporaryDirectory() as folder, self.assertLogs(frame_watch.LOG, 'WARNING'):
            watch = asyncio.run(run(folder))
            written = sorted(int(path.stem) for path in Path(folder).glob('camera_porch/*.jpg'))
        self.assertEqual(watch.total['flashes'], 1)
        self.assertEqual(written, [1, 2, 3, 4, 5, 6], 'the flash at 3, the two before, the frame it fell back on and two after')

    def test_aiortcs_receiver_has_the_two_senders_the_watch_counts(self):
        try:
            from aiortc import RTCRtpReceiver
        except ImportError:
            self.skipTest('aiortc is not installed here (the add-on image has it)')
        self.assertTrue(hasattr(RTCRtpReceiver, '_send_rtcp_nack') and hasattr(RTCRtpReceiver, '_send_rtcp_pli'))


class Lag(unittest.TestCase):
    """How far a camera's pictures come behind the camera (camera_rtc.Lag): this host's clock against the frames'."""

    def test_pictures_that_keep_up_are_not_behind_and_a_backlog_is(self):
        now = [100.0]
        lag = camera_rtc.Lag(clock=lambda: now[0])
        for i in range(10):  # 10 a second, as the camera makes them
            now[0] = 100.0 + i / 10
            self.assertAlmostEqual(lag.feed(i / 10), 0.0)
        now[0] += 2.0  # the app was busy: the frames of the second after come at once, two seconds late
        for i in range(10, 20):
            self.assertGreater(lag.feed(i / 10), 0.9)
        self.assertAlmostEqual(lag.feed(1.95), (now[0] - 100.0) - 1.95)

    def test_a_jump_of_the_cameras_clock_starts_the_count_again(self):
        now = [0.0]
        lag = camera_rtc.Lag(clock=lambda: now[0])
        lag.feed(0.0)
        now[0] = 1.0
        self.assertEqual(lag.feed(50.0), 0.0)  # timestamps leapt ahead (a new key frame): the new origin
        now[0] = 1.5
        self.assertAlmostEqual(lag.feed(50.5), 0.0)

    def test_it_reports_once_a_minute_with_the_average_and_the_most(self):
        now = [0.0]
        lag = camera_rtc.Lag(clock=lambda: now[0])
        lag.feed(0.0)
        now[0] = 2.0
        lag.feed(1.0)  # one second behind
        self.assertIsNone(lag.report())
        now[0] = camera_rtc.LAG_REPORT_SECONDS
        average, most, pictures = lag.report()
        self.assertEqual(pictures, 2)
        self.assertAlmostEqual(most, 1.0)
        self.assertAlmostEqual(average, 0.5)
        self.assertIsNone(lag.report())  # nothing new since


class WaitForWebRTC(unittest.TestCase):
    """A camera with a stream until WebRTC's first frame: its stills keep the screen's stream going (the screen closes one
    silent for 6 s, live_view::QUIET_MS), and an offer Home Assistant refuses gives way to the snapshots at once."""

    def test_the_still_comes_again_until_the_first_frame(self):
        async def main():
            stills = []

            async def fetch(entity):
                stills.append(entity)
                return jpeg(64, 36)

            source = camera_source.Source(live_stream.LiveFeed(fetch, None, lambda e: True), 'camera.door', True)
            source.viewers = 1

            async def rtc(kinds, take, keep, quiet=False):
                await asyncio.sleep(0.35)  # a camera's key frame that takes its time
                await take('video', object())
                return True
            source.rtc = rtc
            before = camera_source.STILL_SECONDS
            camera_source.STILL_SECONDS = 0.1
            try:
                self.assertTrue(await source.webrtc())
                came = len(stills)
                await asyncio.sleep(0.3)
            finally:
                camera_source.STILL_SECONDS = before
            # A still every STILL_SECONDS while WebRTC waited, the first at once; none once its frame came.
            self.assertGreaterEqual(came, 3)
            self.assertEqual(len(stills), came)
            self.assertIsNotNone(source.frame.video)

        asyncio.run(main())

    def test_the_first_try_again_comes_sooner_for_a_camera_slow_to_wake(self):
        """A camera whose first WebRTC session gave no frame (a battery doorbell still waking) gets its second try after
        WEBRTC_FIRST_RETRY_SECONDS, and only the tries after that wait WEBRTC_RETRY_SECONDS."""
        async def main():
            started = []

            async def fetch(entity):
                return jpeg(64, 36)

            source = camera_source.Source(live_stream.LiveFeed(fetch, None, lambda e: True), 'camera.door', True)
            source.viewers = 1

            async def rtc(kinds, take, keep, quiet=False):
                started.append(asyncio.get_running_loop().time())
                if len(started) < 3:
                    return False
                await take('video', object())
                return True
            source.rtc = rtc
            saved = (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS,
                     camera_source.webrtc_here)
            (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS,
             camera_source.webrtc_here) = 0.6, 0.1, lambda: True
            try:
                await source.run()
            finally:
                (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS,
                 camera_source.webrtc_here) = saved
            return started

        started = asyncio.run(main())
        self.assertEqual(len(started), 3)
        first_wait, second_wait = started[1] - started[0], started[2] - started[1]
        self.assertLess(first_wait, 0.4)
        self.assertGreaterEqual(second_wait, 0.55)

    def test_the_sooner_try_comes_once_each_time_the_camera_is_opened(self):
        """The short wait is the first try again of each opening (a ring opens the doorbell's page), never a loop of
        short tries: a camera that stays on its snapshots waits WEBRTC_RETRY_SECONDS after that, and the next opening
        starts with the short wait again (GitHub #494)."""
        async def main():
            waits = []

            async def fetch(entity):
                return jpeg(64, 36)

            source = camera_source.Source(live_stream.LiveFeed(fetch, None, lambda e: True), 'camera.door', True)
            source.viewers = 1
            tries = []

            async def rtc(kinds, take, keep, quiet=False):
                tries.append(asyncio.get_running_loop().time())
                if len(tries) % 3:
                    return False
                await take('video', object())
                return True
            source.rtc = rtc

            async def snapshots(until=None, stop=None):
                if until is not None:
                    waits.append(round(until - time.monotonic(), 1))
                return True
            source.snapshots = snapshots
            saved = (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS, camera_source.webrtc_here)
            (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS, camera_source.webrtc_here) = 60, 5, lambda: True
            try:
                await source.run()  # the page opens: two sessions without a frame, the third plays
                await source.run()  # it opens again
            finally:
                (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS, camera_source.webrtc_here) = saved
            return waits

        self.assertEqual(asyncio.run(main()), [5, 60, 5, 60])

    def test_a_camera_on_its_snapshots_tries_webrtc_again_and_says_once_that_it_works(self):
        """A camera whose WebRTC gave no frame (its privacy mode, a go2rtc that was away) sends its snapshots and tries
        WebRTC again every WEBRTC_RETRY_SECONDS while it is watched, its snapshots going on meanwhile; only the first
        failure is in the log, and one line says when it works again."""
        async def main():
            fetched, quiet_asked, shown = [], [], []

            async def fetch(entity):
                fetched.append(asyncio.get_running_loop().time())
                return jpeg(64, 36)

            source = camera_source.Source(live_stream.LiveFeed(fetch, None, lambda e: True), 'camera.door', True)
            source.viewers = 1

            async def rtc(kinds, take, keep, quiet=False):
                quiet_asked.append(quiet)
                await asyncio.sleep(0.1)
                if len(quiet_asked) < 3:
                    return False
                await take('video', object())
                shown.append(source.frame.video)
                return True
            source.rtc = rtc
            saved = (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS,
                     camera_source.webrtc_here)
            (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS,
             camera_source.webrtc_here) = 0.3, 0.3, lambda: True
            try:
                with self.assertLogs('camera_source', 'INFO') as logged:
                    await source.run()
            finally:
                (camera_source.WEBRTC_RETRY_SECONDS, camera_source.WEBRTC_FIRST_RETRY_SECONDS,
                 camera_source.webrtc_here) = saved
            return fetched, quiet_asked, logged.output, source, shown

        fetched, quiet_asked, output, source, shown = asyncio.run(main())
        self.assertEqual(quiet_asked, [False, True, True])
        works = [line for line in output if 'WebRTC works again' in line]
        self.assertEqual(len(works), 1, output)
        self.assertIn('Live camera.door: WebRTC works again at try 3, after', works[0])
        # Snapshots between the tries and during the last one, at the snapshots' pace, not a still every 2 s.
        self.assertGreater(len(fetched), 10)
        self.assertIsNotNone(shown[0])
        self.assertIsNone(source.frame, 'a camera nobody watches keeps no picture')

    def test_the_sounds_own_session_ends_when_the_pictures_bring_the_sound(self):
        """A tile first (pictures without sound), then the full view with sound: the listener's own sound session goes,
        so the sound comes once, not twice shifted (2026-10-29); it comes back when the pictures' session ends."""
        async def main():
            source = camera_source.Source(live_stream.LiveFeed(lambda e: None, None, lambda e: True), 'camera.door', True)
            source.viewers = 1
            sessions = []

            async def rtc(kinds, take, keep, quiet=False):
                sessions.append(kinds)
                if 'video' in kinds:
                    await take('video', object())
                    await asyncio.sleep(0.2)
                    return True
                await asyncio.sleep(10)  # the sound's own session, until it is cancelled
                return True
            source.rtc = rtc
            source.listen(asyncio.Queue(maxsize=4))
            await asyncio.sleep(0.05)
            self.assertEqual(sessions, [('audio',)])
            own = source.sound
            source.wants_sound = True
            self.assertTrue(await source.webrtc())
            self.assertTrue(own.cancelled() or own.done())
            self.assertEqual(sessions[1], ('video', 'audio'))
            await asyncio.sleep(0.05)
            # The pictures' session ended with a listener still there: the sound's own session again.
            self.assertEqual(sessions[2], ('audio',))
            source.sound.cancel()

        asyncio.run(main())

    @unittest.skipUnless(importlib.util.find_spec('aiortc'), 'needs aiortc (the app has it)')
    def test_a_refused_offer_gives_way_at_once(self):
        sent = []

        async def answer(socket, data):
            sent.append(asyncio.get_running_loop().time())
            # Both questions refused, as Home Assistant does for a camera without WebRTC.
            socket.say(id=data['id'], type='result', success=False, error={'message': 'Camera does not support WebRTC'})

        websocket = home_assistant(answer)

        async def main():
            source = camera_source.Source(live_stream.LiveFeed(None, websocket, lambda e: True), 'camera.door', True)
            started = asyncio.get_running_loop().time()
            with self.assertLogs('camera_source', 'INFO') as logged:
                gave = await source.rtc(('video',), None, lambda: True)
            done = asyncio.get_running_loop().time()
            return gave, sent[-1] - started, done - sent[-1], logged.output

        gave, offering, refused, output = asyncio.run(main())
        self.assertFalse(gave)
        # The offer goes out at once (no STUN server to wait for, about five seconds before), and the refusal ends the
        # session at once, not after camera_rtc.FIRST_SECONDS.
        self.assertLess(offering, 1.5)
        self.assertLess(refused, 1.5)
        self.assertTrue(any('Camera does not support WebRTC' in line for line in output), output)

    def test_only_a_camera_with_a_data_channel_gets_more_than_was_asked(self):
        self.assertEqual(camera_rtc.offered(('video',), None), ('video',))
        self.assertEqual(camera_rtc.offered(('video', 'audio'), None), ('video', 'audio'))
        for kinds in (('video',), ('video', 'audio'), ('audio',)):
            self.assertEqual(camera_rtc.offered(kinds, 'dataSendChannel'), ('audio', 'video'))

    def play(self, kinds, config, google=False):
        """One session against a camera of aiortc's own that sends picture and sound, until each of `kinds` came three
        times: (the offer's media in order, the kinds taken, the session). `config` is get_client_config's result; `google`
        answers as Google does: candidates without a foundation, in the answer and one more on its own, and H.264 sent on
        the offer's 101 while the answer names it 99 (aiortc #1486)."""
        from aiortc import RTCPeerConnection, RTCSessionDescription
        from aiortc.mediastreams import AudioStreamTrack, VideoStreamTrack
        offers, taken = [], []

        async def main():
            camera = RTCPeerConnection()

            async def answer(socket, data):
                if data['type'] == 'camera/webrtc/get_client_config':
                    if config is None:  # a Home Assistant from before the question
                        socket.say(id=data['id'], type='result', success=False, error={'code': 'unknown_command'})
                    else:
                        socket.say(id=data['id'], type='result', success=True, result=config)
                    return
                offers.append([line[2:].split()[0] for line in data['offer'].splitlines() if line.startswith('m=')])
                await camera.setRemoteDescription(RTCSessionDescription(data['offer'], 'offer'))
                for kind, track in (('audio', AudioStreamTrack), ('video', VideoStreamTrack)):
                    if kind in offers[0]:
                        camera.addTrack(track())
                if google:
                    video = next(each for each in camera.getTransceivers() if each.kind == 'video')
                    video._codecs = [codec for codec in video._codecs if codec.payloadType in (101, 102)]
                await camera.setLocalDescription(await camera.createAnswer())
                socket.say(id=data['id'], type='result', success=True, result=None)
                said = camera.localDescription.sdp
                if google:
                    said = re.sub(r'(?m)^a=candidate:\S+', 'a=candidate:', said)
                    self.assertIn('a=candidate: 1 udp ', said)
                    if re.search(r'(?m)^m=video .* 99 ', data['offer']):
                        said = re.sub(r'(?m)^(m=video .*SAVPF) .*$', r'\1 99 100', said)
                        said = re.sub(r'(?m)^(a=(?:rtpmap|fmtp|rtcp-fb):)10([12])', lambda m: m[1] + {'1': '99', '2': '100'}[m[2]], said)
                        said = said.replace('apt=101', 'apt=99')
                socket.say(id=data['id'], type='event', event={'type': 'answer', 'answer': said})
                if google:
                    late = re.search(r'(?m)^a=(candidate: 1 udp .*?)\r?$', said)[1]
                    socket.say(id=data['id'], type='event', event={
                        'type': 'candidate', 'candidate': {'candidate': late, 'sdpMid': '0', 'sdpMLineIndex': 0}})

            async def take(kind, frame):
                taken.append(kind)

            source = camera_source.Source(live_stream.LiveFeed(None, home_assistant(answer), lambda e: True), 'camera.nest', True)
            source.watch = frame_watch.FrameWatch('camera.nest')
            session = camera_rtc.Session(source, kinds, take, lambda: any(taken.count(kind) < 3 for kind in kinds))
            try:
                await asyncio.wait_for(session.run(), 30)
            finally:
                await camera.close()
            return session

        session = asyncio.run(main())
        return offers[0], set(taken), session

    @unittest.skipUnless(importlib.util.find_spec('aiortc'), 'needs aiortc (the app has it)')
    def test_a_nest_camera_gets_audio_video_and_a_data_channel_in_that_order(self):
        # GitHub #611: Google refuses any other offer, whatever of it a screen wants.
        for kinds in (('video',), ('video', 'audio'), ('audio',)):
            with self.subTest(kinds=kinds):
                offer, taken, session = self.play(kinds, {'configuration': {}, 'dataChannel': 'dataSendChannel'})
                self.assertEqual(offer, ['audio', 'video', 'application'])
                self.assertEqual(taken, set(kinds), 'a track nobody asked for goes to no one')
                self.assertEqual(len(session.drains), 2 - len(kinds))
                if 'video' in kinds:  # the frame watch counts the pictures' receiver, not the sound's before it
                    self.assertEqual(session.receiver.track.kind, 'video')

    @unittest.skipUnless(importlib.util.find_spec('aiortc'), 'needs aiortc (the app has it)')
    def test_a_nest_camera_plays_though_googles_candidates_have_no_foundation(self):
        # GitHub #611: "invalid literal for int() with base 10: 'udp'", and the tile stayed black.
        _, taken, _ = self.play(('video',), {'configuration': {}, 'dataChannel': 'dataSendChannel'}, google=True)
        self.assertEqual(taken, {'video'})

    @unittest.skipUnless(importlib.util.find_spec('aiortc'), 'needs aiortc (the app has it)')
    def test_only_a_camera_with_a_data_channel_gets_one_h264_and_starts_with_a_larger_buffer(self):
        async def offer(channel):
            source = camera_source.Source(live_stream.LiveFeed(None, None, lambda e: True), 'camera.nest', True)
            session = camera_rtc.Session(source, ('video',), None, None)
            session.connect(channel)
            try:
                await session.connection.setLocalDescription(await session.connection.createOffer())
                told = await session.how_far()
                video = next(each for each in session.connection.getTransceivers() if each.kind == 'video')
                return (session.connection.localDescription.sdp.count(' H264/90000'),
                        video.receiver._RTCRtpReceiver__jitter_buffer.capacity, told)
            finally:
                await session.connection.close()

        nest, other = asyncio.run(offer('dataSendChannel')), asyncio.run(offer(None))
        self.assertEqual(nest[:2], (1, 512))
        self.assertEqual(other[:2], (2, 128))
        self.assertEqual(nest[2], 'connection new, ICE new, 0 packets came, 0 read as video and 0 as sound')

    def test_only_an_empty_foundation_is_filled_in(self):
        google = 'candidate: 1 udp 2113939711 192.0.2.1 19305 typ host generation 0'
        other = 'candidate:842163049 1 udp 1677729535 192.0.2.2 46154 typ srflx raddr 10.0.0.2 rport 46154'
        self.assertEqual(camera_rtc.with_foundation(google), google.replace('candidate:', 'candidate:0'))
        self.assertEqual(camera_rtc.with_foundation(other), other)
        answer = f'v=0\r\na={google}\r\na={other}\r\na=end-of-candidates\r\n'
        self.assertEqual(camera_rtc.with_foundation(answer), answer.replace('candidate: 1', 'candidate:0 1'))

    @unittest.skipUnless(importlib.util.find_spec('aiortc'), 'needs aiortc (the app has it)')
    def test_any_other_camera_gets_the_offer_it_had(self):
        for config in ({'configuration': {}}, None):
            with self.subTest(config=config):
                offer, taken, session = self.play(('video',), config)
                self.assertEqual((offer, taken, session.drains), (['video'], {'video'}, []))


@unittest.skipUnless(importlib.util.find_spec('aiortc'), 'needs aiortc (the app has it)')
class LargePictures(unittest.TestCase):
    """The buffer a camera's pictures come in through (picture_buffer.py, GitHub #540)."""

    def play(self, sizes, lost=(), first=65000, free=None):
        """The camera's pictures of `sizes` packets through a buffer: (the pictures that came out whole, how many came out
        in all, the key frames asked for, the room it has at the end). `lost`: packets that never come, or by number the
        packet they come after. The numbers go over the end of 16 bits, as a camera's do."""
        from aiortc.rtp import RtpPacket
        import picture_buffer
        grown = []
        buffer = picture_buffer.PictureBuffer(grown=grown.append, free=lambda: free)
        packets = [(picture, part) for picture, size in enumerate(sizes) for part in range(size)]
        order = [at for at in range(len(packets)) if at not in lost]
        for at, after in (lost.items() if isinstance(lost, dict) else ()):
            order.insert(order.index(after) + 1, at)
        out, asked = [], 0
        for at in order:
            picture, part = packets[at]
            packet = RtpPacket(payload_type=99, sequence_number=(first + at) & 0xffff, timestamp=picture * 3600)
            packet._data = b'%d.%d ' % (picture, part)
            pli, frame = buffer.add(packet)
            asked += pli
            if frame is not None:
                out.append((frame.timestamp // 3600, frame.data.split()))
        self.assertEqual(grown, [2 ** n for n in range(8, buffer.capacity.bit_length())])
        whole = [picture for picture, parts in out if parts == [b'%d.%d' % (picture, part) for part in range(sizes[picture])]]
        return whole, len(out), asked, buffer.capacity

    def test_a_key_frame_of_any_size_comes_out_whole(self):
        # The first packet of the next picture says that one is whole, so it needs room too; the last picture waits for it.
        for size, room in ((127, 128), (128, 256), (129, 256), (200, 256), (800, 1024), (2000, 2048)):
            with self.subTest(size=size):
                sizes = ([size] + [4] * 49) * 3
                self.assertEqual(self.play(sizes), (list(range(149)), 149, 0, room))

    def test_what_aiortc_did_with_it(self):
        # Fails once aiortc's own buffer takes it: then this one may go (screen_manager/requirements.txt).
        import picture_buffer
        from unittest import mock
        with mock.patch.object(picture_buffer.PictureBuffer, 'one_picture', lambda self: False):
            whole, _, asked, _ = self.play([4] * 5 + [200] + [4] * 49)
        self.assertNotIn(5, whole)
        self.assertGreater(asked, 0)

    def test_a_small_camera_that_loses_a_packet_keeps_its_small_buffer(self):
        # A larger one would hold its picture still for longer.
        whole, _, asked, room = self.play([4] * 200, lost=(202,))
        self.assertEqual((room, asked), (128, 1))
        self.assertEqual(whole[-1], 198)
        self.assertLess(len([picture for picture in range(199) if picture not in whole]), 128 // 4 + 1)

    def test_a_packet_of_a_large_picture_sent_again_is_in_time(self):
        sizes = [4] * 5 + [300] + [4] * 49
        self.assertEqual(self.play(sizes, lost={60: 160}), (list(range(54)), 54, 0, 512))

    def test_it_gives_what_aiortcs_own_gives(self):
        # The same pictures, key frames asked for and packets held, step by step, with packets lost, late and twice.
        import random
        from aiortc.jitterbuffer import JitterBuffer
        from aiortc.rtp import RtpPacket
        import picture_buffer
        for seed in range(40):
            dice = random.Random(seed)
            packets, number = [], dice.randrange(1 << 16)
            for picture in range(120):
                for part in range(dice.choice((1, 3, 9, 40))):
                    packet = RtpPacket(payload_type=99, sequence_number=number & 0xffff, timestamp=picture * 3600)
                    packet._data = b'%d.%d ' % (picture, part)
                    packets.append(packet)
                    number += 1 if dice.random() > 0.002 else dice.choice((90, 300, 5000, 40000))
            order = [at + dice.choice((0, 0, 0, 0, 3, 30)) for at in range(len(packets))]
            packets = [packets[at] for at in sorted(range(len(packets)), key=order.__getitem__) if dice.random() > 0.01]
            packets += packets[-3:]
            own = JitterBuffer(capacity=128, is_video=True)
            ours = picture_buffer.PictureBuffer(free=lambda: 0)
            for step, packet in enumerate(packets):
                (asked, frame), (asks, picture) = own.add(packet), ours.add(packet)
                self.assertEqual((asked, frame and (frame.timestamp, frame.data), own._origin, own._packets),
                                 (asks, picture and (picture.timestamp, picture.data), ours._origin, ours._packets), (seed, step))

    def test_each_packet_is_looked_at_once(self):
        # aiortc's own looks at all it holds for every packet: 2000 of them made the app stand still.
        import picture_buffer
        looked = []

        class Counted(list):
            def __getitem__(self, at):
                looked.append(at)
                return super().__getitem__(at)
        buffer = picture_buffer.PictureBuffer(capacity=2048)
        buffer._packets = Counted(buffer._packets)
        from aiortc.rtp import RtpPacket
        for number in range(2000):
            packet = RtpPacket(payload_type=99, sequence_number=number, timestamp=0)
            packet._data = b''
            buffer.add(packet)
        self.assertLess(len(looked), 2000 * 5)

    def test_without_memory_to_spare_it_stays_small(self):
        import picture_buffer
        for free, room in ((picture_buffer.FREE_MB - 1, 128), (picture_buffer.FREE_MB, 256), (None, 256)):
            with self.subTest(free=free):
                self.assertEqual(self.play([4] * 5 + [200] + [4] * 49, free=free)[3], room)

    def test_a_session_that_ends_gives_its_room_back(self):
        import gc
        import weakref

        async def ended():
            session = camera_rtc.Session(camera_source.Source(live_stream.LiveFeed(None, None, lambda e: True), 'camera.a', True),
                                         ('video',), None, None)
            session.connect()
            receiver = session.connection.getTransceivers()[0].receiver
            buffer = weakref.ref(receiver._RTCRtpReceiver__jitter_buffer)
            self.assertEqual(type(buffer()).__name__, 'PictureBuffer')
            await session.connection.close()
            return buffer
        buffer = asyncio.run(ended())
        gc.collect()
        self.assertIsNone(buffer())

    def test_a_closed_session_holds_no_picture_and_no_packet(self):
        # Before Python's full clean-up, which may be minutes away in an app with a large heap.
        async def closed():
            session = camera_rtc.Session(camera_source.Source(live_stream.LiveFeed(None, None, lambda e: True), 'camera.a', True),
                                         ('video', 'audio'), None, None)
            session.connect()
            receivers = [each.receiver for each in session.connection.getTransceivers()]
            for receiver in receivers:
                receiver._RTCRtpReceiver__jitter_buffer._packets[3] = object()
            from aiortc.rtcrtpreceiver import RemoteStreamTrack
            receivers[0]._track = RemoteStreamTrack(kind='video')  # the other camera never began: it has no track
            for each in (object(), object(), None):
                receivers[0].track._queue.put_nowait(each)
            await session.connection.close()
            session.let_go()
            return receivers
        for receiver in asyncio.run(closed()):
            self.assertEqual(set(receiver._RTCRtpReceiver__jitter_buffer._packets), {None})
            self.assertTrue(receiver.track is None or receiver.track._queue.empty())

    def test_a_picture_larger_than_the_largest_and_a_jump_of_the_numbers_do_not_make_it_grow_on(self):
        whole, _, asked, room = self.play([4] * 5 + [5000] + [4] * 1200)
        self.assertEqual((room, whole[-1], 5 in whole), (2048, 1204, False))
        self.assertGreater(asked, 0)
        self.assertEqual(self.play([4] * 200, lost=range(100, 600))[3], 128)


if __name__ == '__main__':
    unittest.main()
