"""One WebRTC session of Home Assistant's for a camera: the offer, its answer, the frames as they come, and what the log
says of them (docs/CAMERA.md, "Live on the P4 boards"). What is done with a frame is camera_source's.
tests/test_camera_source.py"""
import asyncio
import logging
import re
import time

import live_pictures

LOG = logging.getLogger(__name__)
FIRST_SECONDS = 20        # a session without a frame by then gives way to the snapshots
LAG_REPORT_SECONDS = 60   # how often a camera's pictures say how far behind the camera they are (Lag)


NEST_PACKETS = 512        # the room a Nest camera's pictures start with (picture_buffer), a power of 2
CONFIG_SECONDS = 10       # how long Home Assistant gets to say what a camera's offer needs


def offered(kinds, channel):
    """The media of an offer for `kinds`, in its order. A camera that asks for a data channel (Google Nest, GitHub #611)
    refuses an offer without all of audio, video and that channel, in that order; any other gets just its `kinds`."""
    return ('audio', 'video') if channel else tuple(kinds)


def one_h264(transceiver):
    """Only one H.264 in the offer of a camera with a data channel (Google Nest, GitHub #611).

    aiortc offers H.264 twice, as 99 and 101. Google answers with 99 and sends on 101, as it may (RFC 3264 6.1), and
    aiortc before 1.17 listens to the answer's number alone: every picture was dropped without a word (aiortc #1486).
    With one H.264 there is one number. Baseline 42e01f is the one a real Nest was seen to play with there."""
    from aiortc import RTCRtpReceiver
    transceiver.setCodecPreferences([codec for codec in RTCRtpReceiver.getCapabilities('video').codecs
                                     if codec.mimeType.lower() == 'video/h264'
                                     and codec.parameters.get('profile-level-id') == '42e01f'])


class NoFrame(Exception):
    """The session never gave a frame: it could not start, was refused, or nothing came."""


class Lag:
    """How far a camera's pictures come behind the camera: the time since the first picture on this host's clock less
    the time since it on the camera's (a frame's `time`, which aiortc starts at 0 with the first frame). A frame that
    came ahead of the first one's pace (the camera's timestamps jumped, as after a new key frame) starts the count again.
    Measured first, before anything acts on it: whether the pictures fall behind a screen over hours (2026-10-25, a
    D1001 with two live tiles, by eye), and where (`waiting`: decoded frames aiortc holds for this app)."""

    def __init__(self, clock=time.monotonic):
        self.clock, self.origin, self.seen, self.reported = clock, None, [], clock()

    def feed(self, at):
        """The seconds behind the camera of a frame of camera time `at`."""
        now = self.clock()
        if self.origin is None:
            self.origin = (now, at)
        behind = (now - self.origin[0]) - (at - self.origin[1])
        if behind < 0:
            self.origin, behind = (now, at), 0.0
        self.seen.append(behind)
        return behind

    def report(self):
        """(average, most, pictures) since the last report once LAG_REPORT_SECONDS went by, else None."""
        if not self.seen or self.clock() - self.reported < LAG_REPORT_SECONDS:
            return None
        seen, self.seen, self.reported = self.seen, [], self.clock()
        return sum(seen) / len(seen), max(seen), len(seen)


def with_foundation(sdp):
    """`sdp`, an answer or one candidate, with a foundation in every candidate. Google leaves a Nest camera's empty
    ("candidate: 1 udp ..."), which browsers take and aiortc reads one word off: its component became "udp" (GitHub #611)."""
    return re.sub(r'(?m)^((?:a=)?candidate:)(?=[ \t])', r'\g<1>0', sdp)


class Session:
    """`take(kind, frame)` for each frame of the camera's `kinds` ('video', 'audio') while `keep()`. The first kind is
    the one the session is for: its first frame is the session's start."""

    def __init__(self, source, kinds, take, keep):
        self.source, self.entity = source, source.entity
        self.kinds, self.kind, self.take, self.keep = kinds, kinds[0], take, keep
        self.first = asyncio.Event()
        self.pulls = []
        self.drains = []  # the tracks a camera sends that nobody asked for (offered)
        self.connection = self.receiver = None
        self.watch = source.watch if self.kind == 'video' else None
        self.nacks = self.plis = 0

    async def run(self):
        """Until `keep` says no or the session ends; NoFrame when it never began."""
        try:
            async with self.source.feed.websocket() as ws:
                self.connect(await self.data_channel(ws))
                await self.connection.setLocalDescription(await self.connection.createOffer())
                self.mark('offer')
                await ws.send_json({'id': 2, 'type': 'camera/webrtc/offer', 'entity_id': self.entity,
                                    'offer': self.connection.localDescription.sdp})
                await self.play(asyncio.create_task(self.signals(ws)))
        except (ConnectionError, OSError, asyncio.TimeoutError) as error:
            raise NoFrame(error) from error
        finally:
            for task in self.pulls + self.drains:
                ended(task)
                task.cancel()
            if self.connection is not None:
                await self.connection.close()
                self.let_go()

    def let_go(self):
        """The pictures and packets of a closed session. aiortc's connection and this session point at each other, and
        Python finds such a ring only in its rare full clean-up: until then a camera opened and closed again kept what
        waited, up to 3 MB for each picture of 1080p."""
        for transceiver in self.connection.getTransceivers():
            receiver = transceiver.receiver
            buffer = receiver._RTCRtpReceiver__jitter_buffer
            buffer._packets = [None] * buffer.capacity
            waiting = getattr(receiver.track, '_queue', None)
            while waiting is not None and not waiting.empty():
                waiting.get_nowait()

    def mark(self, what):
        if self.kind == 'video':
            self.source.mark(what)

    async def data_channel(self, ws):
        """The name of the data channel this camera's offer needs, as Home Assistant tells its own frontend; None for a
        camera without one, and for a Home Assistant that does not know the question."""
        await ws.send_json({'id': 1, 'type': 'camera/webrtc/get_client_config', 'entity_id': self.entity})
        async with asyncio.timeout(CONFIG_SECONDS):
            async for message in ws:
                data = message.json()
                if data.get('id') == 1 and data.get('type') == 'result':
                    return (data.get('result') or {}).get('dataChannel') if data.get('success') else None
        raise ConnectionError('Home Assistant closed the connection')

    def connect(self, channel=None):
        from aiortc import RTCConfiguration, RTCPeerConnection
        import picture_buffer
        # No STUN server: this app and Home Assistant share a network (the Supervisor's, or the LAN), where the host's
        # own addresses reach each other. aiortc asks Google's STUN server by default and the offer waited for its answer,
        # about five seconds on a LAN without one, before every live camera started (2026-10-20, a full view and a tile).
        self.connection = RTCPeerConnection(RTCConfiguration(iceServers=[]))
        for kind in offered(self.kinds, channel):
            transceiver = self.connection.addTransceiver(kind, direction='recvonly')
            if kind == 'video':
                if channel:
                    one_h264(transceiver)
                transceiver.receiver._RTCRtpReceiver__jitter_buffer = picture_buffer.PictureBuffer(
                    NEST_PACKETS if channel else picture_buffer.SMALLEST, self.tell_grown)
            if kind == 'video' and self.watch is not None:
                self.receiver = transceiver.receiver
                self.count_asks()
        if channel:
            self.connection.createDataChannel(channel)  # aiortc puts it after the media
        self.connection.on('track', self.on_track)

    async def play(self, listening):
        """The first frame, or the end of the session before it: Home Assistant refuses the offer of a camera without
        WebRTC at once (a camera with HLS alone), and the snapshots take over then, not after FIRST_SECONDS."""
        arrived = asyncio.create_task(self.first.wait())
        try:
            await asyncio.wait((arrived, listening), timeout=FIRST_SECONDS, return_when=asyncio.FIRST_COMPLETED)
            if not self.first.is_set():
                raise NoFrame(ended(listening) or f'nothing in {FIRST_SECONDS} s; {await self.how_far()}')
            while self.keep() and not listening.done() and not any(pull.done() for pull in self.pulls):
                await asyncio.sleep(1)
                if self.watch is not None and self.watch.due():
                    await self.tell_watch()
            if why := ended(listening):
                LOG.info('Live %s: WebRTC %s ended (%s)', self.entity, self.kind, why)
        finally:
            arrived.cancel()
            listening.cancel()

    async def how_far(self):
        """How far a session without a frame came, for its line in the log: no connection, a connection nothing came
        over, or packets that never made a picture."""
        connection = self.connection
        try:
            stats = list((await connection.getStats()).values())
        except Exception:  # noqa: BLE001
            stats = []
        came = {each.id: each.packetsReceived for each in stats if each.type == 'transport'}
        media = {kind: sum(each.packetsReceived for each in stats if each.type == 'inbound-rtp' and each.kind == kind)
                 for kind in ('video', 'audio')}
        return (f'connection {connection.connectionState}, ICE {connection.iceConnectionState}, {sum(came.values())} packets '
                f'came, {media["video"]} read as video and {media["audio"]} as sound')

    # ----- What Home Assistant says of the session

    async def signals(self, ws):
        async for message in ws:
            data = message.json()
            if data.get('type') == 'result' and not data.get('success'):
                raise ConnectionError((data.get('error') or {}).get('message') or 'refused')
            event = data.get('event') or {}
            if event.get('type') == 'answer':
                await self.answered(event['answer'])
            elif event.get('type') == 'candidate':
                await self.add_candidate(event.get('candidate') or {})
            elif event.get('type') == 'error':
                raise ConnectionError(event.get('message') or 'error')

    async def answered(self, sdp):
        from aiortc import RTCSessionDescription
        self.mark('answer')
        await self.connection.setRemoteDescription(RTCSessionDescription(with_foundation(sdp), 'answer'))

    async def add_candidate(self, found):
        if not found.get('candidate'):
            return
        from aiortc.sdp import candidate_from_sdp
        candidate = candidate_from_sdp(with_foundation(found['candidate']).split(':', 1)[1])
        candidate.sdpMid, candidate.sdpMLineIndex = found.get('sdpMid'), found.get('sdpMLineIndex')
        await self.connection.addIceCandidate(candidate)

    # ----- The frames

    def on_track(self, track):
        if track.kind in self.kinds:
            self.pulls.append(asyncio.create_task(self.pull(track)))
        else:
            self.drains.append(asyncio.create_task(self.drain(track)))

    async def drain(self, track):
        """A track only the offer needed, read and dropped: aiortc keeps every decoded frame until someone takes it. Its
        end is not the session's."""
        from aiortc.mediastreams import MediaStreamError
        try:
            while True:
                await track.recv()
        except MediaStreamError:
            pass

    async def pull(self, track):
        lag = Lag()
        while True:
            frame = await track.recv()
            if track.kind == self.kind:
                self.first.set()
            # The sound measured as the pictures are: both behind together is this app (its loop) slow, the pictures
            # alone behind is the host's H.264 decoder. The sound is never skipped.
            if frame.time is not None:
                lag.feed(frame.time)
                if told := lag.report():
                    self.tell_lag(track, told)
            await self.take(track.kind, frame)
            frame = None  # not held while it waits for the next, nor by a session that ended

    def tell_lag(self, track, told):
        # aiortc's own queue of decoded frames, read for the log alone (no public way to it).
        waiting = getattr(track, '_queue', None)
        dropped = ''
        if track.kind == 'audio':
            dropped = f'; {self.source.sound_dropped} parts dropped for a screen that fell behind'
            self.source.sound_dropped = 0
        LOG.info('Live %s %s: %.2f s behind the camera on average, %.2f s at most, over %d frames; %s decoded waiting%s',
                 self.entity, 'video' if track.kind == 'video' else 'sound', *told,
                 waiting.qsize() if waiting is not None else '?', dropped)

    def tell_grown(self, packets):
        LOG.info('Live %s: large pictures, room for %d packets of one now', self.entity, packets)

    # ----- What the pictures' receiver asks back, for the frame watch's line

    def count_asks(self):
        """The NACKs (the packets it lost) and PLIs (a new key frame after a loss it could not mend; aiortc's jitter
        buffer asks one), counted through aiortc's own two senders."""
        receiver = self.receiver
        send_nack, send_pli = receiver._send_rtcp_nack, receiver._send_rtcp_pli

        async def nack(media_ssrc, lost):
            self.nacks += len(lost)
            await send_nack(media_ssrc, lost)

        async def pli(media_ssrc):
            self.plis += 1
            await send_pli(media_ssrc)
        receiver._send_rtcp_nack, receiver._send_rtcp_pli = nack, pli

    async def packets_lost(self):
        """Its inbound-rtp stats, only for the log."""
        try:
            stats = (await self.receiver.getStats()).values()
        except Exception:  # noqa: BLE001
            return 0
        return sum(max(0, getattr(each, 'packetsLost', 0) or 0) for each in stats if getattr(each, 'type', None) == 'inbound-rtp')

    async def tell_watch(self):
        told = self.watch.line(lost=await self.packets_lost(), nacks=self.nacks, plis=self.plis, stills=self.source.stills,
                               refused=live_pictures.refused.get(self.entity, 0),
                               not_turned=live_pictures.not_turned.get(self.entity, 0))
        if told:
            LOG.info('%s', told)


def ended(task):
    """What ended a finished task (its exception, read so asyncio never logs it as never retrieved); None while it runs,
    when it was cancelled or ended without one."""
    if not task.done() or task.cancelled():
        return None
    return task.exception()
