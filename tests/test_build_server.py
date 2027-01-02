"""Builds on a build server (build_server/, docs/BUILDS.md "On a build server"): pairing, the link, a build sent and
fetched back, every way it falls back to a build here, and how Firmware uses what came back. A small receiver in this
file speaks the server's side of Device Builder's peer link (Noise XX, then encrypted JSON frames)."""
import asyncio
import base64
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import time
import types
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))

HAS_DEPS = all(importlib.util.find_spec(name) is not None for name in ('aiohttp', 'noise', 'yaml'))

if HAS_DEPS:
    from aiohttp import web
    from noise.connection import Keypair, NoiseConnection
    import build_server
    from build_server import BuildServer, Failed, Fallback, Refused


def untar(data):
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tar:
        return {member.name: tar.extractfile(member).read() for member in tar.getmembers()}


def tarball(files):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w:gz') as tar:
        for name, payload in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(payload)
            tar.addfile(info, io.BytesIO(payload))
    return out.getvalue()


# What a build server sends when it could not install the app's ESPHome, shaped as one on ESPHome Device Builder
# 2026.10.1 sent it for ESPHome 2026.11.1 (2026-11-28): its own sentence, then the end of its pip run, which begins in
# the middle of a line, lists pages of what pip collected and says why it stopped in its last lines. The last lines
# here are made up (the real ones were cut off, which is what this holds against), and so is the index's password.
NO_INSTALL_WHY = "ERROR: Could not build wheels for example-package, which is required to install pyproject.toml-based projects"
NO_INSTALL = ('failed to install esphome==2026.11.1 for a remote build (exit 1): .7.2 (from esphome==2026.11.1)\n'
              '  Using cached argcomplete-3.8.0-py3-none-any.whl.metadata (16 kB)\n'
              'Looking in indexes: https://builder:hunter2@pypi.example.org/simple\n'
              + ''.join(f'Collecting package-{n}==1.{n}.0 (from esphome==2026.11.1)\n  Using cached package_{n}-1.{n}.0-py3-none-any.whl.metadata (4 kB)\n'
                        for n in range(40))
              + NO_INSTALL_WHY)

ARTIFACTS = {'storage.json': json.dumps({'name': 'kitchen'}).encode(), 'idedata.json': b'{}',
             'build/firmware.factory.bin': b'F' * 3000, 'build/kitchen.bin': b'O' * 2000,
             'build/firmware.elf': b'E' * 5000, 'build/partition_table/partition-table.bin': b'P' * 3072}


class Receiver:
    """The server's side: one static key, pairing by a one-time key or by a person (`accept`), and builds whose outcome
    the test chooses (`outcome`: completed, failed, provision, drop, or hold: it runs until the app cancels it)."""

    def __init__(self):
        self.private = bytes(range(1, 33))
        self.key, self.approved, self.pending = 'ABCD-EFGH-JKLM-NPQR', set(), set()
        self.window = True
        self.outcome, self.lines = 'completed', ['[1/2] Compiling', '\\033[32mINFO done\\033[0m']
        self.bundles, self.accept = [], asyncio.Event()
        self.version = '2026.9.1'
        self.targets = []
        self.jobs = []   # the target of each submitted job: compile, or clean first for a fresh build
        self.cancelled, self.running = [], asyncio.Event()   # the jobs the app cancelled (cancel_job); one runs

    @property
    def pin(self):
        from noise.backends.default.keypairs import KeyPair25519
        return hashlib.sha256(bytes(KeyPair25519.from_private_bytes(self.private).public_bytes)).hexdigest()

    async def start(self):
        app = web.Application()
        app.router.add_get(build_server.PATH, self.handle)
        self.runner = web.AppRunner(app)
        await self.runner.setup()
        site = web.TCPSite(self.runner, '127.0.0.1', 0)
        await site.start()
        self.port = site._server.sockets[0].getsockname()[1]

    async def close(self):
        await self.runner.cleanup()

    async def handle(self, request):
        ws = web.WebSocketResponse(max_msg_size=8 * 1024 * 1024)
        await ws.prepare(request)
        noise = NoiseConnection.from_name(build_server.PATTERN)
        noise.set_as_responder()
        noise.set_keypair_from_private_bytes(Keypair.STATIC, self.private)
        noise.start_handshake()
        state = noise.noise_protocol.handshake_state
        intent = json.loads(bytes(noise.read_message((await ws.receive()).data)))['intent']
        await ws.send_bytes(bytes(noise.write_message(b'')))
        third = await ws.receive()
        if not isinstance(third.data, bytes):   # the app went away after msg2: the key was not the one it checked
            return ws
        details = json.loads(bytes(noise.read_message(third.data)) or b'{}')
        peer = hashlib.sha256(bytes(state.rs.public_bytes)).hexdigest()

        async def answer(response, **extra):
            body = {'intent_response': response, 'esphome_version': self.version, 'friendly_name': 'Workshop PC',
                    'auto_provision_supported': True, **extra}
            await ws.send_bytes(bytes(noise.encrypt(json.dumps(body).encode())))
        if intent == 'preview':
            await answer('ok', requires_pairing_key=True)
        elif intent == 'pair_request':
            if details.get('pairing_key') == self.key:
                self.approved.add(peer)
                await answer('approved')
            elif not self.window:
                await answer('no_pairing_window')
            else:
                self.pending.add(peer)
                await answer('pending')
        elif intent == 'pair_status':
            await self.accept.wait()
            self.approved.add(peer)
            await answer('approved')
        elif intent == 'peer_link':
            if peer not in self.approved:
                await answer('rejected', reason='no_approved_peer')
            else:
                await answer('ok')
                await self.session(ws, noise)
        await ws.close()
        return ws

    async def session(self, ws, noise):
        async def send(frame):
            await ws.send_bytes(bytes(noise.encrypt(json.dumps(frame).encode())))
        await send({'type': 'queue_status', 'idle': True, 'running': False, 'queue_depth': 0})
        parts, header = [], None
        async for message in ws:
            frame = json.loads(bytes(noise.decrypt(message.data)))
            kind = frame['type']
            if kind == 'submit_job':
                header, parts = frame, []
                self.targets.append(frame.get('target_esphome_version'))
                self.jobs.append(frame.get('target'))
            elif kind == 'submit_job_chunk':
                parts.append(base64.b64decode(frame['data_b64']))
                if frame['is_last']:
                    bundle = b''.join(parts)
                    ok = hashlib.sha256(bundle).hexdigest() == header['bundle_sha256']
                    self.bundles.append(bundle)
                    await send({'type': 'submit_job_ack', 'job_id': header['job_id'], 'accepted': ok})
                    await send({'type': 'job_state_changed', 'job_id': header['job_id'], 'status': 'running', 'error_message': ''})
                    for line in self.lines:
                        await send({'type': 'job_output', 'job_id': header['job_id'], 'stream': 'stdout', 'line': line + '\n'})
                    if self.outcome == 'drop':
                        await ws.close()
                        return
                    if self.outcome == 'hold':
                        self.running.set()
                        continue
                    status = {'completed': 'completed', 'failed': 'failed', 'provision': 'failed'}[self.outcome]
                    await send({'type': 'job_state_changed', 'job_id': header['job_id'], 'status': status,
                                'error_message': NO_INSTALL if self.outcome == 'provision' else 'compile failed' if status == 'failed' else '',
                                **({'failure_reason': 'provision'} if self.outcome == 'provision' else {})})
            elif kind == 'cancel_job':
                self.cancelled.append(frame['job_id'])
                await send({'type': 'job_state_changed', 'job_id': frame['job_id'], 'status': 'cancelled', 'error_message': ''})
            elif kind == 'download_artifacts':
                data = tarball(ARTIFACTS)
                chunks = [data[i:i + 1000] for i in range(0, len(data), 1000)]
                await send({'type': 'artifacts_start', 'job_id': frame['job_id'], 'total_bytes': len(data),
                            'num_chunks': len(chunks), 'artifacts_sha256': hashlib.sha256(data).hexdigest(),
                            'firmware_offset': '0x10000'})
                for index, chunk in enumerate(chunks):
                    await send({'type': 'artifacts_chunk', 'job_id': frame['job_id'], 'chunk_index': index,
                                'data_b64': base64.b64encode(chunk).decode(), 'is_last': index == len(chunks) - 1})
                await send({'type': 'artifacts_end', 'job_id': frame['job_id'], 'accepted': True})


@unittest.skipUnless(HAS_DEPS, 'needs aiohttp, noiseprotocol and PyYAML')
class BuildServerTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.data = Path(self.folder.name)
        self.receiver = Receiver()
        await self.receiver.start()
        self.server = BuildServer(self.data, version='2026.9.0')
        self.bundle_calls = []

        async def bundle(profile, root, env, log, symbols=False):
            self.bundle_calls.append((profile.name, symbols))
            return tarball({'manifest.json': b'{"manifest_version": 1}', profile.name: b'esphome: {}'})
        self.original_bundle = build_server.server_build.make_bundle
        build_server.server_build.make_bundle = bundle

    async def asyncTearDown(self):
        build_server.server_build.make_bundle = self.original_bundle
        await self.server.stop()
        await self.receiver.close()
        self.folder.cleanup()

    async def paired(self):
        await self.server.preview('127.0.0.1', self.receiver.port)
        await self.server.pair('127.0.0.1', self.receiver.port, self.receiver.key)
        for _ in range(100):
            if self.server.connection == 'online':
                return
            await asyncio.sleep(0.02)
        self.fail(f'not linked: {self.server.connection} {self.server.error}')

    async def build(self, logs=None, phases=None, text='esphome: {}', fresh=False):
        profile = self.data / 'kitchen.yaml'
        profile.write_text(text)
        logs, phases = (logs if logs is not None else []), (phases if phases is not None else [])
        return await self.server.compile(profile, self.data, self.data, {}, logs.append, phases.append, fresh)

    def test_the_fingerprint_is_the_seven_emoji_device_builder_shows(self):
        # As a headless Device Builder printed it for this pin.
        names = [name for _, name in build_server.fingerprint('4954658d9bc4952eac4abace0900e42c740c1fe43832884e5924467431a065f9')]
        self.assertEqual(names, ['Mushroom', 'Cloud', 'Cactus', 'Umbrella', 'Santa', 'Strawberry', 'Key'])

    async def test_preview_shows_the_server_and_its_fingerprint(self):
        found = await self.server.preview('127.0.0.1', self.receiver.port)
        self.assertEqual(found['pin'], self.receiver.pin)
        self.assertEqual((found['name'], found['esphome'], found['needs_key']), ('Workshop PC', '2026.9.1', True))
        self.assertEqual(len(found['emoji']), 7)

    async def test_a_server_that_does_not_answer_is_said_in_words(self):
        with self.assertRaises(Refused) as caught:
            await self.server.preview('127.0.0.1', 1)
        self.assertEqual(caught.exception.args[0], 'unreachable')
        with self.assertRaises(Refused):
            await self.server.preview('bad host/x')

    async def test_pairing_needs_the_preview_and_then_links_at_once_with_the_key(self):
        with self.assertRaises(Refused) as caught:
            await self.server.pair('127.0.0.1', self.receiver.port, self.receiver.key)
        self.assertEqual(caught.exception.args[0], 'preview_first')
        await self.paired()
        view = self.server.view()
        self.assertTrue(view['enabled'])
        self.assertEqual(view['server']['state'], 'paired')
        self.assertEqual(view['connection'], 'online')
        # Stored: a restarted app knows the server and its key, and keeps its own identity.
        again = BuildServer(self.data, version='2026.9.0')
        self.assertEqual(again.server['pin'], self.receiver.pin)
        self.assertEqual((again.id, again.pin), (self.server.id, self.server.pin))

    async def test_a_pairing_waits_for_the_person_to_accept_it_on_the_server(self):
        await self.server.preview('127.0.0.1', self.receiver.port)
        view = await self.server.pair('127.0.0.1', self.receiver.port)
        self.assertEqual(view['server']['state'], 'pending')
        self.assertFalse(view['enabled'])
        self.receiver.accept.set()
        for _ in range(100):
            if self.server.connection == 'online':
                break
            await asyncio.sleep(0.02)
        self.assertEqual(self.server.server['state'], 'paired')
        self.assertTrue(self.server.enabled)

    async def test_a_closed_pairing_window_is_said(self):
        self.receiver.window = False
        await self.server.preview('127.0.0.1', self.receiver.port)
        with self.assertRaises(Refused) as caught:
            await self.server.pair('127.0.0.1', self.receiver.port)
        self.assertEqual(caught.exception.args[0], 'no_window')

    async def test_a_server_with_another_key_than_the_one_checked_gets_nothing(self):
        await self.server.preview('127.0.0.1', self.receiver.port)
        self.receiver.private = bytes(range(2, 34))   # reinstalled, or someone else at that address
        with self.assertRaises(Refused) as caught:
            await self.server.pair('127.0.0.1', self.receiver.port, self.receiver.key)
        self.assertEqual(caught.exception.args[0], 'mismatch')
        self.assertFalse(self.receiver.approved)

    async def test_a_fresh_build_empties_the_server_folder_first(self):
        """A plugin part changed (screen camera's Video): the server runs `esphome clean` for the screen before the
        compile, so a component the earlier build left behind does not shadow the real one. A build that is not fresh
        sends one job, as before."""
        await self.paired()
        await self.build()
        self.assertEqual(self.receiver.jobs, ['compile'])
        logs = []
        images = await self.build(logs, text='esphome: {name: changed}', fresh=True)
        self.assertEqual(self.receiver.jobs, ['compile', 'clean', 'compile'])
        self.assertTrue(any('empties its build folder' in line for line in logs))
        self.assertEqual(images['ota'].read_bytes(), b'O' * 2000)

    async def test_a_build_goes_there_and_its_images_come_back_where_the_app_looks(self):
        await self.paired()
        logs, phases = [], []
        images = await self.build(logs, phases)
        self.assertEqual(phases, ['bundle', 'send', 'queued', 'build', 'fetch'])
        self.assertEqual(self.receiver.targets, ['2026.9.0'])   # the server builds with the app's ESPHome
        staged = self.data / 'build' / 'kitchen' / 'server'
        self.assertEqual(images['factory'], staged / 'build' / 'firmware.factory.bin')
        self.assertEqual(images['ota'].read_bytes(), b'O' * 2000)   # build/<node>.bin under the name the app reads
        self.assertEqual(images['ota'].name, 'firmware.ota.bin')
        self.assertEqual(images['table'].stat().st_size, 3072)
        self.assertFalse((staged / 'build' / 'firmware.elf').exists())   # the debug symbols stay on the server
        self.assertIn('INFO done', [line.strip() for line in logs])   # the colour codes, written out, are gone
        self.assertEqual(self.server.last['where'], 'server')
        self.assertIsNone(self.server.building)

    async def test_with_debug_information_kept_the_elf_comes_back_where_a_crash_is_read(self):
        from reports.crashes import Decoder
        await self.paired()
        await self.build()
        self.assertEqual((self.server.view()['symbols'], self.server.view()['kept']), (False, []))
        self.assertTrue(self.server.set_symbols(True)['symbols'])
        self.assertTrue(BuildServer(self.data, version='2026.9.0').symbols)   # stored
        await self.build(text='esphome: {name: again}')
        self.assertEqual([symbols for _, symbols in self.bundle_calls], [False, True])
        elf = self.server.symbols_of('kitchen')
        self.assertEqual(elf.read_bytes(), ARTIFACTS['build/firmware.elf'])
        self.assertEqual(Decoder(self.data).elf('kitchen'), elf)
        self.assertEqual(self.server.view()['kept'], [{'name': 'kitchen', 'bytes': elf.stat().st_size}])
        for other in ('..', '../kitchen', 'porch', ''):
            self.assertIsNone(self.server.symbols_of(other))
        # Off again: the next build leaves none, and the old one goes with its images.
        self.server.set_symbols(False)
        await self.build(text='esphome: {name: third}')
        self.assertIsNone(self.server.symbols_of('kitchen'))

    async def test_a_flood_of_lines_leaves_the_app_its_turn(self):
        # A server that compiled ahead of a slow network sends hundreds of lines at once. An alarm waits for none of it:
        # at home they held the app for 1.1 s (2026-12-13). Neither a frame nor a line that is already here may be taken
        # without the loop going round.
        async def longest_wait(work):
            waits, done = [0.0], asyncio.ensure_future(work)
            while not done.done():
                begun = time.monotonic()
                await asyncio.sleep(0)
                waits.append(time.monotonic() - begun)
            await done
            return max(waits)

        class Here:   # a websocket whose frames are all in already: taking one never waits
            def __init__(self, frames):
                self.frames = iter(frames)

            def __aiter__(self):
                return self

            async def __anext__(self):
                for frame in self.frames:
                    return types.SimpleNamespace(type=build_server.link.aiohttp.WSMsgType.BINARY, data=frame)
                raise StopAsyncIteration

            async def close(self):
                pass

        def slowly(value):
            time.sleep(0.002)
            return value
        frames = [b'{}'] * 150
        link = build_server.Link(Here(frames), types.SimpleNamespace(decrypt=lambda data: slowly({'type': 'job_output'})), {})
        self.assertLess(await longest_wait(link.run(lambda: None)), 0.1, 'frames')
        job = types.SimpleNamespace(events=asyncio.Queue())
        for number in range(150):
            job.events.put_nowait(('output', f'line {number}'))
        job.events.put_nowait(('state', {'status': 'completed'}))
        logs = []
        build = object.__new__(build_server.server_build.ServerBuild)
        build.name, build.log = 'Workshop PC', lambda line: logs.append(slowly(line))
        self.assertLess(await longest_wait(build.follow(job, lambda step: None)), 0.1, 'lines')
        self.assertEqual(logs, [f'line {number}' for number in range(150)])

    async def test_the_same_yaml_again_takes_the_build_just_made(self):
        # An update builds, then installs: the second asks the server nothing when the YAML did not change.
        await self.paired()
        first = await self.build()
        logs = []
        second = await self.build(logs)
        self.assertEqual(len(self.receiver.bundles), 1)
        self.assertEqual(first, second)
        self.assertTrue(any('the same as in the build' in line for line in logs))

    async def test_a_yaml_on_a_branch_builds_again_after_the_update_it_was_built_for(self):
        # The same `ref: dev` is another firmware after a push: the server fetches the branch, the bundle has the YAML.
        await self.paired()
        on_dev = 'packages:\n  display:\n    url: https://github.com/example/screens\n    ref: dev\n'
        await self.build(text=on_dev)
        await self.build(text=on_dev)   # the install of the same update
        self.assertEqual(len(self.receiver.bundles), 1)
        digest, images, pin, at = self.server.built['kitchen.yaml']
        self.server.built['kitchen.yaml'] = (digest, images, pin, at - build_server.REUSE_MOVING_SECONDS - 1)
        logs = []
        await self.build(logs, text=on_dev)   # a reinstall later
        self.assertEqual(len(self.receiver.bundles), 2)
        self.assertFalse(any('the same as in the build' in line for line in logs))
        # A release tag builds the same whenever.
        tagged = on_dev.replace('ref: dev', 'ref: screens-v0.57.0')
        digest, images, pin, at = self.server.built['kitchen.yaml']
        self.server.built['kitchen.yaml'] = (digest, images, pin, at - 3600)
        await self.build(text=tagged)
        self.assertEqual(len(self.receiver.bundles), 2)

    async def test_a_release_candidate_pushed_anew_builds_again(self):
        # 2026-12-01: installs from release-candidate, pushed anew for every change of a release, ended well with the
        # firmware of the day before, because only main and dev counted as branches.
        await self.paired()
        candidate = ('substitutions:\n  GITHUB_REF: "release-candidate"\npackages:\n  display:\n'
                     '    url: https://github.com/example/screens\n    ref: release-candidate\n')
        await self.build(text=candidate)
        digest, images, pin, at = self.server.built['kitchen.yaml']
        self.server.built['kitchen.yaml'] = (digest, images, pin, at - build_server.REUSE_MOVING_SECONDS - 1)
        logs = []
        await self.build(logs, text=candidate)
        self.assertEqual(len(self.receiver.bundles), 2)
        self.assertFalse(any('the same as in the build' in line for line in logs))

    def test_a_ref_moves_unless_it_is_a_release_tag_or_a_full_commit(self):
        profile = self.data / 'ref.yaml'
        commit = '256c44ea0f3b9d1e5a7c8b6d4e2f0a1b3c5d7e9f'
        package = 'packages:\n  display:\n    url: https://github.com/example/screens\n    ref: {}\n'

        def moves(text):
            profile.write_text(text)
            return build_server.follows_branch(profile)

        for ref in ('main', 'dev', 'release-candidate', 'hotfix-blue-screen', 'someones-branch', '"dev"', "'main'",
                    'release-candidate   # the upgrade test', '${GITHUB_REF}', 'v1.2.3', 'screens-v', 'screens-v0.57.0-rc1',
                    commit[:7], commit[:12], commit[:39], commit + 'a', commit[:39] + 'g', ''):
            self.assertTrue(moves(package.format(ref)), ref)
        for ref in ('screens-v0.57.0', 'screens-v0.4.110', '"screens-v0.57.0"', "'screens-v0.57.0'",
                    'screens-v0.57.0   # the release this app is', commit, f'"{commit}"', f'{commit} # pinned by hand'):
            self.assertFalse(moves(package.format(ref)), ref)
        # Every ref the YAML names: the components and fonts come from GITHUB_REF.
        tagged = package.format('screens-v0.57.0')
        self.assertFalse(moves('substitutions:\n  GITHUB_REF: "screens-v0.57.0"\n' + tagged))
        self.assertTrue(moves('substitutions:\n  GITHUB_REF: "release-candidate"\n' + tagged))
        self.assertTrue(moves(tagged + '  plugin:\n    url: https://github.com/example/plugins\n    ref: main\n'))
        self.assertFalse(moves(tagged.replace('\n', '\r\n')))
        # A YAML that names no ref says nothing of its sources, and one that cannot be read neither.
        self.assertTrue(moves('esphome: {}'))
        self.assertTrue(moves('packages:\n  display: github://example/screens/packages/guition.yaml@dev\n'))
        self.assertTrue(build_server.follows_branch(self.data / 'gone.yaml'))
        profile.write_bytes(b'\xff\xfe ref: \xff')
        self.assertTrue(build_server.follows_branch(profile))

    async def test_a_build_that_fails_on_the_server_fails(self):
        await self.paired()
        self.receiver.outcome = 'failed'
        with self.assertRaises(Failed):
            await self.build()

    async def test_a_server_that_cannot_install_the_esphome_falls_back(self):
        await self.paired()
        self.receiver.outcome = 'provision'
        with self.assertRaises(Fallback) as caught:
            await self.build()
        self.assertEqual(caught.exception.reason, 'provision')
        self.assertEqual(self.server.last['where'], 'here')
        # What the server said goes to the card with the reason, whole: only that line says what the server lacks, and
        # the card's advice to update the server stands on it (BuildServerCard.vue).
        self.assertEqual(self.server.last['reason'], 'provision')
        said = self.server.last['detail']
        self.assertEqual(self.server.view()['last']['detail'], said)
        # Kept at both ends: the server's own sentence, and the last lines of its pip run, where the reason stands.
        # Cut at 300 characters from the start, all that was left was what pip had collected.
        self.assertTrue(said.startswith('failed to install esphome==2026.11.1 for a remote build (exit 1):'), said[:80])
        self.assertTrue(said.endswith(NO_INSTALL_WHY), said[-120:])
        self.assertLessEqual(len(said), build_server.SAID_MAX)
        self.assertGreater(len(NO_INSTALL), build_server.SAID_MAX, 'the sample is longer than what is kept')
        self.assertEqual(caught.exception.detail, said, "the build's log gets the same words")
        # A short message is kept whole, and a password in an index's address never reaches the page.
        self.assertEqual(build_server.said('  failed to install esphome==2026.11.1 (exit 1): no network  '),
                         'failed to install esphome==2026.11.1 (exit 1): no network')
        self.assertEqual(build_server.said('Looking in indexes: https://builder:hunter2@pypi.example.org/simple'),
                         'Looking in indexes: https://pypi.example.org/simple')
        self.assertNotIn('hunter2', build_server.said(NO_INSTALL[:build_server.SAID_MAX]))
        self.assertEqual(build_server.said(None), '')
        self.assertIn('update ESPHome on the build server', build_server.FALLBACK_NOTES['provision'])

    async def test_a_link_that_drops_during_the_build_falls_back(self):
        await self.paired()
        self.receiver.outcome = 'drop'
        with self.assertRaises(Fallback) as caught:
            await self.build()
        self.assertEqual(caught.exception.reason, 'lost')
        # Only a server that could not install ESPHome has its words kept for the card.
        self.assertNotIn('detail', self.server.last)

    async def test_a_build_cancelled_in_the_app_is_cancelled_on_the_server(self):
        """GitHub #499: a person cancels a build that runs on the server (BuildQueue.cancel stops its task); the server
        is told to cancel its job, and the link stays up for the next build."""
        await self.paired()
        self.receiver.outcome = 'hold'
        task = asyncio.get_running_loop().create_task(self.build())
        await asyncio.wait_for(self.receiver.running.wait(), 5)
        task.cancel()
        with self.assertRaises(asyncio.CancelledError):
            await task
        for _ in range(100):
            if self.receiver.cancelled:
                break
            await asyncio.sleep(0.02)
        self.assertEqual(len(self.receiver.cancelled), 1)
        self.assertIsNone(self.server.building)
        self.assertEqual(self.server.connection, 'online')
        self.receiver.outcome = 'completed'
        images = await self.build()
        self.assertTrue(images['factory'].is_file())

    async def test_off_or_away_the_build_falls_back(self):
        with self.assertRaises(Fallback) as caught:
            await self.build()
        self.assertEqual(caught.exception.reason, 'off')
        await self.paired()
        self.server.set_enabled(False)
        with self.assertRaises(Fallback):
            await self.build()
        self.server.set_enabled(True)
        # The server went away: the link is gone and the next try has not reached it.
        await self.server.stop()
        self.server.connection = 'offline'
        with self.assertRaises(Fallback) as caught:
            await self.build()
        self.assertEqual(caught.exception.reason, 'offline')

    async def test_a_server_that_forgot_the_app_says_pair_again(self):
        await self.paired()
        await self.server.stop()
        self.receiver.approved.clear()
        self.server.start()
        for _ in range(100):
            if self.server.connection == 'refused':
                break
            await asyncio.sleep(0.02)
        self.assertEqual(self.server.view()['connection'], 'refused')

    async def at_old_address(self, near, other=False):
        """The paired server, which the app still has at an address nothing answers at, or another server (`other`), and
        what Home Assistant sees on the network."""
        await self.paired()
        await self.server.stop()
        self.server.server.update(host='localhost' if other else '127.0.0.2')
        if other:
            self.server.server['pin'] = '0' * 64
        self.asked = 0

        async def neighbours():
            self.asked += 1
            return near
        self.server.neighbours = neighbours
        self.server.start()

    async def until(self, *connections):
        for _ in range(400):
            if self.server.connection in connections:
                return
            await asyncio.sleep(0.02)
        self.fail(f'{self.server.connection} {self.server.error}')

    async def test_a_server_at_a_new_address_is_found_again_by_its_fingerprint(self):
        with mock.patch.object(build_server.server, 'STEP_SECONDS', 0.3):
            await self.at_old_address([('Television', '127.0.0.9'), ('workshop-pc', '127.0.0.1')])
            await self.until('online')
        self.assertEqual(self.server.server['host'], '127.0.0.1')
        again = BuildServer(self.data, version='2026.9.0')
        self.assertEqual((again.server['host'], again.server['state']), ('127.0.0.1', 'paired'))

    async def test_another_server_with_the_same_name_is_never_taken(self):
        await self.at_old_address([('Workshop PC', '127.0.0.1')], other=True)
        await self.until('mismatch')
        self.assertEqual((self.server.server['host'], self.asked), ('localhost', 1))

    async def test_a_server_that_is_off_is_looked_for_once_in_a_while(self):
        with mock.patch.object(build_server.server, 'STEP_SECONDS', 0.1), \
                mock.patch.object(build_server.server, 'RETRY_SECONDS', (0.01,)):
            await self.at_old_address([('Television', '127.0.0.1')])
            await self.until('offline')
            await asyncio.sleep(0.5)
        self.assertEqual((self.server.server['host'], self.asked), ('127.0.0.2', 1))

    def test_what_home_assistant_sees_as_names_and_addresses(self):
        from home_assistant.neighbours import devices
        self.assertEqual(list(devices({'add': [
            {'mac_address': 'aa', 'hostname': 'Macmini', 'ip_address': '192.168.1.5'},
            {'name': 'Mac mini van Max._ssh._tcp.local.', 'ip_addresses': ['192.168.1.5', 'fe80::1%2']},
            {'hostname': '', 'ip_address': '192.168.1.6'}, {'hostname': 'odd'}]})),
            [('Macmini', '192.168.1.5'), ('Mac mini van Max', '192.168.1.5')])
        same = build_server.server.same_machine
        self.assertTrue(same('Mac-mini-van-Max', 'Mac mini van Max') and same('Mac-mini-van-Max', 'Macmini'))
        self.assertFalse(same('Mac-mini-van-Max', 'Mac') or same('Mac-mini-van-Max', 'Television') or same('', 'x'))

    async def test_forget_stops_sending_builds(self):
        await self.paired()
        view = await self.server.forget()
        self.assertIsNone(view['server'])
        self.assertFalse(view['enabled'])
        with self.assertRaises(Refused):
            self.server.set_enabled(True)


@unittest.skipUnless(HAS_DEPS, 'needs aiohttp, noiseprotocol and PyYAML')
class BundleTest(unittest.TestCase):
    def test_plugins_from_the_folder_beside_esphome_go_inside_the_bundle(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder) / 'esphome'
            plugin = Path(folder) / 'tessera-plugins' / 'clock'
            (plugin / 'components' / 'clock').mkdir(parents=True)
            root.mkdir()
            (plugin / 'plugin.yaml').write_text('logger: {}')
            (plugin / 'components' / 'clock' / '__init__.py').write_text('# a component')
            sidecar = ('packages:\n  plugin_clock: !include ../tessera-plugins/clock/plugin.yaml\nexternal_components:\n'
                       '  - source: {type: local, path: ../tessera-plugins/clock/components}\n')
            bundle = tarball({'manifest.json': json.dumps({'manifest_version': 1, 'files': ['k.yaml']}).encode(),
                              'k.yaml': b'esphome: {}', 'k.plugins.yaml': sidecar.encode()})
            out = build_server.bundle_folder_plugins(bundle, root, 'k')
            with tarfile.open(fileobj=io.BytesIO(out)) as tar:
                names = tar.getnames()
                text = tar.extractfile('k.plugins.yaml').read().decode()
                manifest = json.loads(tar.extractfile('manifest.json').read())
            self.assertIn('tessera-plugins/clock/plugin.yaml', names)
            self.assertIn('tessera-plugins/clock/components/clock/__init__.py', names)
            self.assertNotIn('../', text)
            self.assertIn('tessera-plugins/clock/plugin.yaml', manifest['files'])
            # A screen without such plugins keeps ESPHome's bundle as it is.
            plain = tarball({'manifest.json': b'{}', 'k.yaml': b''})
            self.assertEqual(build_server.bundle_folder_plugins(plain, root, 'k'), plain)

    def test_the_server_links_without_debug_symbols_and_the_screens_own_yaml_stays(self):
        # Device Builder 1.30 packs the ELF twice and refuses over 256 MiB: every P4 build of ours was.
        flag = 'build_flags: ["-Wl,--strip-debug"]'
        text = 'substitutions:\n  A: "1"\n\nesphome:\n  name: "k"\n\npackages:\n  display: x\n'
        bundle = tarball({'manifest.json': b'{}', 'k.yaml': text.encode(), 'secrets.yaml': b'a: b\n'})
        files = untar(build_server.bundle.link_with(bundle, 'k.yaml', '-Wl,--strip-debug'))
        self.assertEqual(files['k.yaml'].decode(), text.replace('esphome:\n', f'esphome:\n  {flag}\n'))
        self.assertEqual((files['manifest.json'], files['secrets.yaml']), (b'{}', b'a: b\n'))
        def flagged(text):
            return build_server.bundle.with_link_flag(text, '-Wl,--strip-debug')
        self.assertEqual(flagged('esphome: # mine\n\n  # the name\n    name: k\n'),
                         f'esphome: # mine\n\n  # the name\n    {flag}\n    name: k\n')
        # Build flags further on, of something else, are not the screen's own.
        self.assertIn(flag, flagged('esphome:\n  name: k\n  platformio_options:\n    build_flags: [-DA]\n'))
        # What it does not know it leaves alone, and the build goes as it is.
        for other in ('esphome:\n  name: k\n  build_flags:\n    - -DA\n', 'esphome: !include e.yaml\n', 'packages:\n  a: b\n',
                      'esphome:\napi:\n  port: 1\n'):
            self.assertEqual(flagged(other), other)
        self.assertEqual(build_server.bundle.link_with(bundle, 'other.yaml', '-Wl,--strip-debug'), bundle)

    def test_only_plain_files_inside_the_folder_are_staged(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / 'server'
            images = build_server.stage_artifacts(tarball({**ARTIFACTS, '../escape.bin': b'x', '/abs.bin': b'x'}), target)
            self.assertFalse((Path(folder) / 'escape.bin').exists())
            self.assertTrue(images['factory'].is_file())
            with self.assertRaises(Fallback):
                build_server.stage_artifacts(tarball({'storage.json': b'{}'}), target)


@unittest.skipUnless(HAS_DEPS, 'needs aiohttp, noiseprotocol and PyYAML')
class FirmwareTest(unittest.IsolatedAsyncioTestCase):
    """How a job uses the server: its images for the upload, and the reason it builds here when it does."""

    async def asyncSetUp(self):
        from firmware import Firmware
        self.folder = tempfile.TemporaryDirectory()
        base = Path(self.folder.name)
        (base / 'esphome').mkdir()
        self.profile = base / 'esphome' / 'kitchen.yaml'
        self.profile.write_text('esphome: {name: kitchen}')
        self.firmware = Firmware(base / 'esphome', base / 'data')
        self.firmware.job = {'file': 'kitchen.yaml', 'state': 'running'}
        self.firmware._secret_values = set()
        images = build_server.stage_artifacts(tarball(ARTIFACTS), base / 'data' / 'build' / 'kitchen' / 'server')

        class Server:
            server = {'name': 'Workshop PC'}
            outcome = images

            def wanted(self):
                return True

            fresh = []

            async def compile(self, profile, root, data, env, log, phase, fresh=False):
                self.fresh.append(fresh)
                phase('build')
                log('[3/9] Compiling \\033[32mok\\033[0m')
                if isinstance(self.outcome, Exception):
                    raise self.outcome
                return self.outcome
        self.server = self.firmware.server = Server()

        async def seed(profile, env):
            self.seeded = True
        self.seeded = False
        self.firmware.seed_cache = seed

    async def asyncTearDown(self):
        self.folder.cleanup()

    async def test_a_cleaned_build_folder_is_cleaned_on_the_server_too(self):
        """Firmware.clean_build (a plugin part changed) marks the profile; its next build on the server is fresh, the one
        after it is not."""
        profile = self.firmware.profile('kitchen.yaml')
        await self.firmware.clean_build('kitchen.yaml')
        self.assertTrue(await self.firmware.compile_on_server(profile, {}))
        self.assertTrue(await self.firmware.compile_on_server(profile, {}))
        self.assertEqual(self.server.fresh, [True, False])

    async def test_the_upload_sends_what_the_server_built(self):
        self.assertTrue(await self.firmware.compile_on_server(self.firmware.profile('kitchen.yaml'), {}))
        self.assertEqual(self.firmware.job['where'], 'server')
        profile = self.firmware.profile('kitchen.yaml')
        ota = self.firmware.served_file(profile, 'install', '192.168.1.20')
        usb = self.firmware.served_file(profile, 'install', '/dev/ttyUSB0')
        table = self.firmware.served_file(profile, 'widen', '192.168.1.20')
        self.assertTrue(ota[1].endswith('build/firmware.ota.bin'))
        self.assertTrue(usb[1].endswith('build/firmware.factory.bin'))
        self.assertTrue(table[1].endswith('partition-table.bin'))
        # The app's own lookups read the server's build as one made here.
        self.assertEqual(self.firmware.factory_image(profile), Path(usb[1]))
        self.assertEqual(self.firmware.image_size('kitchen.yaml'), 2000)

    async def test_a_fallback_builds_here_and_says_why(self):
        self.server.outcome = Fallback('offline')
        self.assertFalse(await self.firmware.compile_on_server(self.firmware.profile('kitchen.yaml'), {}))
        self.assertEqual((self.firmware.job['where'], self.firmware.job['fallback']), ('here', 'offline'))
        self.assertTrue(self.seeded)   # the compile cache a build here starts from
        self.assertTrue(any('Building here instead' in line for line in self.firmware.logs))
        self.assertEqual(self.firmware.served_file(self.firmware.profile('kitchen.yaml'), 'install', 'host'), [])

    async def sent_to(self, target, addresses):
        """Where an install goes whose screen is at each of `addresses` in turn: before the build, then after it."""
        places, sent = iter(addresses), []
        self.firmware.address_of = lambda file: next(places)
        self.firmware.build_env = lambda profile: {}

        async def command(profile, stage, before, after, env, options=()):
            sent.append(after[1])
        self.firmware.command = command
        await self.firmware.carry_out(self.firmware.profile('kitchen.yaml'), 'install', target)
        return sent

    async def test_an_install_goes_to_where_the_screen_is_after_the_build(self):
        self.assertEqual(await self.sent_to('192.168.1.20', ['192.168.1.20', '192.168.1.31']), ['192.168.1.31'])
        self.assertEqual(self.firmware.job['target'], '192.168.1.31')
        # Away for Home Assistant just now, or an address a person chose: as asked.
        self.assertEqual(await self.sent_to('192.168.1.20', ['192.168.1.20', None]), ['192.168.1.20'])
        self.assertEqual(await self.sent_to('192.168.1.99', ['192.168.1.20', '192.168.1.31']), ['192.168.1.99'])

    async def test_a_failure_on_the_server_fails_the_job(self):
        self.server.outcome = Failed('The build failed on Workshop PC')
        with self.assertRaises(RuntimeError):
            await self.firmware.compile_on_server(self.firmware.profile('kitchen.yaml'), {})


if __name__ == '__main__':
    unittest.main()
