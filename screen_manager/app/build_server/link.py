"""The link to a build server: Noise over a WebSocket, the handshake, and one session whose frames go to the job they
belong to. tests/test_build_server.py"""
import asyncio
import base64
import contextlib
import json

import aiohttp

from build_server.identity import pin_of
from build_server.words import Fallback, Refused, text_of

try:  # In the app's container through ESPHome (aioesphomeapi speaks Noise to every screen).
    from noise.connection import Keypair, NoiseConnection
except ImportError:  # pragma: no cover - a test environment without it skips this module's tests
    Keypair = NoiseConnection = None

PATTERN = b'Noise_XX_25519_ChaChaPoly_SHA256'
LARGE_FRAME = 16 * 1024     # decrypted beside the loop from here (Link.run)
STEP_SECONDS = 10           # one handshake message, as the receiver waits for it
# A computer that goes to sleep does not close its link, so it is asked now and then whether it is there. Three pings
# without one frame back is a dead link, also in the middle of a build.
PING_SECONDS = 15
DEAD_SECONDS = 45
CLOSE_SECONDS = 2           # a goodbye nobody answers
ARTIFACTS_MAX = 256 * 1024 * 1024


class Noise:
    """The initiator's side of one Noise XX session."""

    def __init__(self, private):
        if NoiseConnection is None:
            raise Fallback('unavailable', 'the noise library is missing')
        self.connection = NoiseConnection.from_name(PATTERN)
        self.connection.set_as_initiator()
        self.connection.set_keypair_from_private_bytes(Keypair.STATIC, private)
        self.connection.start_handshake()
        self.state = self.connection.noise_protocol.handshake_state
        self.remote = None

    def write(self, payload=b''):
        return bytes(self.connection.write_message(payload))

    def read(self, message):
        payload = bytes(self.connection.read_message(message))
        # The server's static key arrives with msg2; Noise forgets it once the handshake is done, so it is kept here.
        remote = getattr(self.state, 'rs', None)
        if self.remote is None and hasattr(remote, 'public_bytes'):
            self.remote = bytes(remote.public_bytes)
        return payload

    def encrypt(self, frame):
        return bytes(self.connection.encrypt(json.dumps(frame, separators=(',', ':')).encode()))

    def decrypt(self, data):
        return json.loads(bytes(self.connection.decrypt(data)))


async def receive(ws, seconds):
    message = await asyncio.wait_for(ws.receive(), seconds)
    if message.type != aiohttp.WSMsgType.BINARY:
        raise ConnectionError(f'the server closed the link ({message.type.name.lower()})')
    return message.data


async def handshake(ws, private, intent, details=None, expect=None):
    """msg1 (the intent, in the clear), msg2 (the server's key), msg3 (our details, encrypted), then the server's answer.
    (noise, answer, the server's pin). With `expect`, a server whose key is another one gets nothing of msg3: a pairing
    key or our name never reaches a server the person did not check."""
    noise = Noise(private)
    await ws.send_bytes(noise.write(json.dumps({'intent': intent}).encode()))
    noise.read(await receive(ws, STEP_SECONDS))
    pin = pin_of(noise.remote or b'')
    if expect and pin != expect:
        raise Refused('mismatch')
    await ws.send_bytes(noise.write(json.dumps(details or {}).encode()))
    answer = noise.decrypt(await receive(ws, STEP_SECONDS))
    if not isinstance(answer, dict) or not isinstance(answer.get('intent_response'), str):
        raise ConnectionError('the server gave no answer to the handshake')
    return noise, answer, pin


class Job:
    """One build on the server, as its frames come in."""

    def __init__(self, number):
        self.id = number
        self.ack = asyncio.get_running_loop().create_future()
        self.events = asyncio.Queue()
        self.artifacts = None   # {'size', 'chunks', 'sha256', 'parts', 'done'} while they come


class Link:
    """The long-lived peer_link session: pings both ways, frames to the job they belong to, and the server's state."""

    def __init__(self, ws, noise, answer):
        self.ws, self.noise, self.answer = ws, noise, answer
        self.lock = asyncio.Lock()
        self.jobs = {}
        self.queue = {'idle': True, 'running': False, 'queue_depth': 0}
        self.closed = asyncio.Event()
        self.reason = ''

    async def send(self, frame):
        # To a computer that is gone a send waits for room that never comes.
        async with asyncio.timeout(DEAD_SECONDS), self.lock:
            await self.ws.send_bytes(self.noise.encrypt(frame))

    async def run(self, changed):
        """Until the link drops: every frame read, a ping now and then, the server's queue for the page."""
        pinger = asyncio.create_task(self._ping())
        try:
            while True:
                try:
                    message = await asyncio.wait_for(self.ws.receive(), DEAD_SECONDS)
                except asyncio.TimeoutError:
                    self.reason = 'silent'
                    break
                if message.type != aiohttp.WSMsgType.BINARY:
                    break
                # Frames already here follow each other without a wait, so without this the app stands still for all of
                # them: 1.1 s over a build's lines at home (2026-12-13), with an alarm waiting.
                await asyncio.sleep(0)
                try:
                    # A firmware's frames are large: decrypted in a thread.
                    frame = await asyncio.to_thread(self.noise.decrypt, message.data) if len(message.data) > LARGE_FRAME \
                        else self.noise.decrypt(message.data)
                except Exception:  # noqa: BLE001 - a frame we cannot read ends the session, as the server does
                    self.reason = 'malformed'
                    break
                kind = frame.get('type') if isinstance(frame, dict) else None
                if kind == 'ping':
                    await self.send({'type': 'pong', 'nonce': frame.get('nonce')})
                elif kind == 'terminate':
                    self.reason = text_of(frame.get('reason'), 40) or 'terminated'
                    break
                elif kind == 'queue_status':
                    self.queue = {key: frame.get(key) for key in ('idle', 'running', 'queue_depth')}
                    changed()
                else:
                    self._to_job(kind, frame)
        finally:
            pinger.cancel()
            self.reason = self.reason or 'closed'
            self.closed.set()
            for job in self.jobs.values():
                if not job.ack.done():
                    job.ack.set_exception(Fallback('lost', self.reason))
                job.events.put_nowait(('lost', self.reason))
            with contextlib.suppress(Exception):
                await asyncio.wait_for(self.ws.close(), CLOSE_SECONDS)

    async def _ping(self):
        nonce = 0
        while True:
            await asyncio.sleep(PING_SECONDS)
            nonce += 1
            with contextlib.suppress(Exception):
                await self.send({'type': 'ping', 'nonce': nonce})

    def _to_job(self, kind, frame):
        job = self.jobs.get(frame.get('job_id'))
        if job is None:
            return   # a frame of a job this app no longer follows, or one it does not know: ignored
        if kind == 'submit_job_ack' and not job.ack.done():
            job.ack.set_result(frame)
        elif kind == 'job_output':
            job.events.put_nowait(('output', frame.get('line')))
        elif kind == 'job_state_changed':
            job.events.put_nowait(('state', frame))
        elif kind == 'artifacts_start':
            job.artifacts = {'size': frame.get('total_bytes'), 'chunks': frame.get('num_chunks'),
                             'sha256': frame.get('artifacts_sha256'), 'parts': [], 'bytes': 0}
            if not isinstance(job.artifacts['size'], int) or not 0 < job.artifacts['size'] <= ARTIFACTS_MAX:
                job.events.put_nowait(('artifacts', {'accepted': False, 'reason': 'oversized'}))
                job.artifacts = None
            else:
                job.events.put_nowait(('fetching', job.artifacts['size']))
        elif kind == 'artifacts_chunk' and job.artifacts is not None:
            part = base64.b64decode(frame.get('data_b64') or '')
            if frame.get('chunk_index') != len(job.artifacts['parts']) or job.artifacts['bytes'] + len(part) > job.artifacts['size']:
                job.events.put_nowait(('artifacts', {'accepted': False, 'reason': 'out of order'}))
                job.artifacts = None
                return
            job.artifacts['parts'].append(part)
            job.artifacts['bytes'] += len(part)
        elif kind == 'artifacts_end':
            job.events.put_nowait(('artifacts', frame))
