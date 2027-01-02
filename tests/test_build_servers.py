"""Several build servers (build_server/servers.py, build_server/choice.py, docs/BUILDS.md "On a build server"): which one
takes a build, the file of the app that knew one server, and the whole build line with two of them: two screens at once,
a server that goes while it builds, a cancel, and a round whose screens still install in order. The servers are the small
receivers of test_build_server.py, ESPHome here is one that only pretends."""
import asyncio
import json
import os
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_build_server import HAS_DEPS, Receiver, tarball  # noqa: E402

if HAS_DEPS:
    import build_server
    from build_queue import BuildQueue, Round
    from build_server import BuildServers
    from build_server.choice import choose, Seen
    from firmware import Firmware
    from firmware.jobs import makes_firmware
    from test_firmware_download import fake_cli, PROFILE


@unittest.skipUnless(HAS_DEPS, 'needs aiohttp, noiseprotocol and PyYAML')
class TheChoice(unittest.TestCase):
    """Which computer compiles a screen: one pure function (choice.choose)."""

    def pick(self, *servers, **more):
        return tuple(choose(servers, **more))

    def test_the_first_in_the_persons_order_builds(self):
        self.assertEqual(self.pick(Seen('fast'), Seen('slow')), ('server', 'fast', None))
        self.assertEqual(self.pick(Seen('slow'), Seen('fast')), ('server', 'slow', None))

    def test_a_server_that_builds_leaves_it_to_the_next(self):
        self.assertEqual(self.pick(Seen('a', taken=True), Seen('b')), ('server', 'b', None))
        # Work of someone else's counts too, but is not waited for.
        self.assertEqual(self.pick(Seen('a', queued=True), Seen('b')), ('server', 'b', None))
        self.assertEqual(self.pick(Seen('a', queued=True), Seen('b', taken=True)), ('server', 'a', None))

    def test_all_taken_waits_for_the_first_to_come_free(self):
        for here in (True, False):
            self.assertEqual(self.pick(Seen('a', taken=True), Seen('b', taken=True), here=here), ('wait', 'a', 'busy'))
            self.assertEqual(self.pick(Seen('a', connection='offline'), Seen('b', taken=True), here=here), ('wait', 'b', 'busy'))

    def test_one_that_cannot_build_is_passed_by(self):
        for other in (Seen('a', wanted=False), Seen('a', connection='offline'), Seen('a', connection='refused'),
                      Seen('a', connection='mismatch'), Seen('a', fits=False)):
            self.assertEqual(self.pick(other, Seen('b')), ('server', 'b', None))
        # One that is only now being linked is there, after one that is.
        self.assertEqual(self.pick(Seen('a', connection='connecting')), ('server', 'a', None))
        self.assertEqual(self.pick(Seen('a', connection='connecting'), Seen('b')), ('server', 'b', None))

    def test_none_usable_builds_here_with_the_reason(self):
        self.assertEqual(self.pick(Seen('a', wanted=False), Seen('b', connection='offline')), ('here', None, 'offline'))
        self.assertEqual(self.pick(Seen('a', connection='refused')), ('here', None, 'refused'))
        self.assertEqual(self.pick(Seen('a', connection='mismatch')), ('here', None, 'mismatch'))
        self.assertEqual(self.pick(Seen('a', fits=False)), ('here', None, 'provision'))
        # Nobody asked for a server: there is nothing to say.
        self.assertEqual(self.pick(), ('here', None, None))
        self.assertEqual(self.pick(Seen('a', wanted=False)), ('here', None, None))

    def test_with_this_machine_off_it_waits_for_a_server_that_is_on(self):
        away = Seen('laptop', connection='offline')
        self.assertEqual(self.pick(away, here=False), ('wait', 'laptop', 'offline'))
        self.assertEqual(self.pick(Seen('mini', wanted=False), away, here=False), ('wait', 'laptop', 'offline'))
        self.assertEqual(self.pick(Seen('a', connection='refused'), here=False), ('wait', 'a', 'refused'))
        self.assertEqual(self.pick(Seen('a', fits=False), here=False), ('wait', 'a', 'provision'))
        self.assertEqual(self.pick(away, Seen('mini'), here=False), ('server', 'mini', None))
        # Nothing at all is on: never a build without a place to go.
        self.assertEqual(self.pick(Seen('a', wanted=False), here=False), ('here', None, None))

    def test_a_server_that_was_lost_counts_again_once_it_is_linked_anew(self):
        lost = {'a': 1}
        self.assertEqual(self.pick(Seen('a'), Seen('b'), tried=lost), ('server', 'b', None))
        self.assertEqual(self.pick(Seen('a', connection='offline'), tried=lost), ('here', None, None))
        self.assertEqual(self.pick(Seen('a', connection='offline'), tried=lost, here=False), ('wait', 'a', 'offline'))
        self.assertEqual(self.pick(Seen('a', link=2), tried=lost, here=False), ('server', 'a', None))

    def test_a_server_that_turned_it_down_is_asked_no_more(self):
        self.assertEqual(self.pick(Seen('a'), Seen('b'), tried={'a': None}), ('server', 'b', None))
        self.assertEqual(self.pick(Seen('a'), tried={'a': None}), ('here', None, None))
        self.assertEqual(self.pick(Seen('a'), tried={'a': None}, here=False), ('nowhere', None, None))
        self.assertEqual(self.pick(Seen('a'), Seen('b', connection='offline'), tried={'a': None}, here=False), ('wait', 'b', 'offline'))
        # No server can make it: its YAML does not pack.
        self.assertEqual(self.pick(Seen('a'), tried=None), ('here', None, None))
        self.assertEqual(self.pick(Seen('a'), tried=None, here=False), ('nowhere', None, None))


@unittest.skipUnless(HAS_DEPS, 'needs aiohttp, noiseprotocol and PyYAML')
class TheStoredFile(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.data = Path(folder.name)
        self.path = self.data / 'build-server.json'

    def write(self, **more):
        server = {'host': '192.0.2.7', 'port': 6055, 'pin': 'ab' * 32, 'name': 'Workshop PC', 'esphome': '2026.9.1',
                  'state': 'paired', 'since': 1700000000.0}
        last = {'file': 'kitchen.yaml', 'where': 'server', 'server': 'Workshop PC', 'seconds': 90, 'at': 1700000100.0}
        self.path.write_text(json.dumps({'version': 1, 'id': 'f' * 32, 'enabled': True, 'symbols': True, 'server': server,
                                         'last': last, **more}))
        (self.data / 'build-server.key').write_text('1' * 64)

    def test_the_one_server_of_an_older_app_is_taken_over(self):
        self.write()
        servers = BuildServers(self.data, version='2026.9.0')
        [server] = servers.servers
        self.assertEqual((servers.id, servers.private.hex(), servers.symbols, servers.here), ('f' * 32, '1' * 64, True, True))
        self.assertEqual((server.row['host'], server.row['pin'], server.row['state'], server.wanted()),
                         ('192.0.2.7', 'ab' * 32, 'paired', True))
        self.assertEqual(server.view()['last']['seconds'], 90)
        # Written in the new form with the first change, the old one beside it, and the same after a restart.
        before = self.path.read_bytes()
        servers.set_symbols(False)
        self.assertEqual(json.loads((self.data / 'build-server.v1.backup.json').read_text()), json.loads(before))
        stored = json.loads(self.path.read_text())
        self.assertEqual((stored['version'], len(stored['servers'])), (2, 1))
        again = BuildServers(self.data, version='2026.9.0')
        self.assertEqual((again.id, again.servers[0].row), (servers.id, server.row))

    def test_switched_off_or_without_a_server_stays_so(self):
        self.write(enabled=False)
        self.assertFalse(BuildServers(self.data, version='').wanted())
        self.write(server=None, last=None)
        servers = BuildServers(self.data, version='')
        self.assertEqual((servers.servers, servers.id), ([], 'f' * 32))


def install(line, file, action='install'):
    async def run(build):
        return 'success' if await line.step({'file': file, 'action': action, 'target': '192.0.2.50'}) else 'failed'
    return run


@unittest.skipUnless(HAS_DEPS, 'needs aiohttp, noiseprotocol and PyYAML')
class TwoServers(unittest.IsolatedAsyncioTestCase):
    """The app's own line, Firmware and link, with two receivers."""

    SCREENS = ('kitchen', 'hall', 'desk')

    async def asyncSetUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.tmp = Path(folder.name)
        environment = mock.patch.dict(os.environ, {**fake_cli(self.tmp), 'ESPHOME_FAKE_SLEEP': '0.05'})
        environment.start()
        self.addCleanup(environment.stop)
        self.firmware = Firmware(self.tmp / 'esphome', self.tmp / 'data')
        for name in self.SCREENS:
            self.firmware.create({**PROFILE, 'name': name, 'friendly_name': name.title()})
        self.manager = types.SimpleNamespace(firmware=self.firmware, notify=lambda: None)
        self.line = self.manager.build_queue = self.firmware.builds = BuildQueue(self.manager)
        self.servers = self.manager.build_servers = BuildServers(self.tmp / 'data', self.line.wake, version='2026.9.0')
        self.receivers = [Receiver('Workshop PC', 1), Receiver('Attic', 50)]
        self.esphome, self.at_once = [], 0   # what ran on this machine, and the most of it at one time
        self.watch_this_machine()
        for receiver in self.receivers:
            await receiver.start()
            await self.servers.preview('127.0.0.1', receiver.port)
            await self.servers.pair('127.0.0.1', receiver.port, receiver.key)
        await self.until(lambda: all(server.connection == 'online' for server in self.servers.servers))

    async def asyncTearDown(self):
        await self.line.close()
        await self.servers.stop()
        for receiver in self.receivers:
            receiver.awake.set()   # one that sleeps would hold up its own close for a minute
            await receiver.close()

    def watch_this_machine(self):
        """Every ESPHome command of this machine, packing a bundle among them: never two at once."""
        from firmware.job import Job
        running = []

        async def doing(what, work):
            running.append(what)
            self.esphome.append(what)
            self.at_once = max(self.at_once, len(running))
            await asyncio.sleep(0.02)
            try:
                return await work
            finally:
                running.remove(what)

        async def nothing():
            return 0, False

        async def command(job, stage, cmd, root, env):
            return await doing((stage, job.facts['file']), nothing())

        async def packed(name):
            return tarball({'manifest.json': b'{"manifest_version": 1}', name: f'esphome: {{name: {name}}}'.encode()})

        async def bundle(profile, root, env, log, symbols=False):
            return await doing(('bundle', profile.name), packed(profile.name))
        for patch in (mock.patch.object(Job, 'esphome', command), mock.patch.object(build_server.server_build, 'make_bundle', bundle)):
            patch.start()
            self.addCleanup(patch.stop)

    async def until(self, met, seconds=10):
        async with asyncio.timeout(seconds):
            while not met():
                await asyncio.sleep(0.01)

    def hold(self, *receivers):
        for receiver in receivers or self.receivers:
            receiver.outcome = 'hold'

    def add(self, name, **more):
        return self.line.add('update', f'{name}.yaml', more.pop('run', None) or install(self.line, f'{name}.yaml'), screen=name, **more)

    async def on_the_second(self, name):
        first = self.servers.servers[0].id
        self.servers.set_enabled(first, False)
        build = self.add(name)
        await self.until(self.receivers[1].running.is_set)
        self.servers.set_enabled(first, True)
        return build

    def where(self, build):
        return {key: self.line.view(build)[key] for key in ('where', 'server', 'fallback')}

    def compiled(self):
        return [what for what in self.esphome if what[0] == 'compile']

    async def test_two_screens_compile_at_the_same_time_and_the_third_takes_the_first_that_is_free(self):
        self.hold()
        kitchen, hall, desk = (self.add(name) for name in self.SCREENS)
        await self.until(lambda: [build.facts.get('remote') for build in (kitchen, hall)] == ['build', 'build'])
        self.assertEqual([receiver.files for receiver in self.receivers], [['kitchen.yaml'], ['hall.yaml']])
        self.assertEqual([build.state for build in (kitchen, hall, desk)], ['running', 'running', 'queued'])
        # The page says what each one is on, and what the third waits for.
        views = {view['file']: view for view in self.line.payload()}
        self.assertEqual([(views[f'{name}.yaml']['server'], views[f'{name}.yaml']['remote']) for name in ('kitchen', 'hall')],
                         [('Workshop PC', 'build'), ('Attic', 'build')])
        self.assertEqual((views['desk.yaml']['place'], views['desk.yaml']['after']), (1, 'kitchen.yaml'))
        self.assertEqual(views['desk.yaml']['waits'], {'id': self.servers.servers[0].id, 'name': 'Workshop PC', 'why': 'busy'})
        self.assertIsNone(views['kitchen.yaml']['waits'])
        self.assertEqual([server['building']['file'] for server in self.servers.view()['servers']], ['kitchen.yaml', 'hall.yaml'])
        self.assertEqual(set(self.line.logs()), {kitchen.id, hall.id})
        self.receivers[1].finish.set()
        await self.until(lambda: desk.state == 'running')
        self.receivers[0].finish.set()
        await self.line.idle()
        self.assertEqual([build.state for build in (kitchen, hall, desk)], ['success'] * 3)
        self.assertEqual(self.receivers[1].files, ['hall.yaml', 'desk.yaml'])
        self.assertEqual(self.where(desk), {'where': 'server', 'server': 'Attic', 'fallback': None})
        # Here: one thing at a time, and nothing was compiled.
        self.assertEqual((self.at_once, self.compiled()), (1, []))
        self.assertEqual(self.line.places.taken, {})
        # Each log is its own build's.
        self.assertFalse(any('hall' in line or 'Attic' in line for line in self.line.log(kitchen.id)['logs']))

    async def test_the_order_is_the_persons_and_is_kept(self):
        first, second = (server.id for server in self.servers.servers)
        self.assertEqual([server['name'] for server in self.servers.view()['servers']], ['Workshop PC', 'Attic'])   # as paired
        view = self.servers.set_order([second, 'unknown'])
        self.assertEqual([server['id'] for server in view['servers']], [second, first])
        kitchen = self.add('kitchen')
        await self.line.idle()
        self.assertEqual(self.where(kitchen)['server'], 'Attic')
        self.assertEqual([server.id for server in BuildServers(self.tmp / 'data', version='').servers], [second, first])

    async def test_a_screen_is_never_built_twice_at_once(self):
        self.hold()
        first = self.add('kitchen')
        again = self.add('kitchen', join=False)
        await self.until(self.receivers[0].running.is_set)
        await asyncio.sleep(0.1)
        self.assertEqual((again.state, self.receivers[1].files), ('queued', []))
        self.assertEqual(self.line.view(again)['after'], 'kitchen.yaml')
        with self.assertRaises(ValueError):   # nor past the line
            self.firmware.start({'file': 'kitchen.yaml', 'action': 'build'}, mock.Mock())
        for receiver in self.receivers:
            receiver.finish.set()
        await self.line.idle()
        self.assertGreaterEqual(again.started, first.finished)

    async def test_a_server_that_goes_while_it_builds_leaves_the_build_to_the_other(self):
        self.receivers[0].outcome = 'drop'
        kitchen = self.add('kitchen')
        await self.line.idle()
        self.assertEqual(kitchen.state, 'success')
        self.assertEqual(self.where(kitchen), {'where': 'server', 'server': 'Attic', 'fallback': None})
        self.assertEqual(([receiver.files for receiver in self.receivers], self.compiled()),
                         ([['kitchen.yaml'], ['kitchen.yaml']], []))
        self.assertTrue(any('Build server Workshop PC: the link' in line for line in self.line.log(kitchen.id)['logs']))

    async def test_when_every_server_goes_it_builds_here_once(self):
        for receiver in self.receivers:
            receiver.outcome = 'drop'
        kitchen = self.add('kitchen')
        await self.line.idle()
        self.assertEqual(kitchen.state, 'success')
        self.assertEqual(self.where(kitchen)['where'], 'here')
        self.assertEqual(self.where(kitchen)['fallback'], 'lost')
        self.assertEqual(([len(receiver.files) for receiver in self.receivers], self.compiled()),
                         ([1, 1], [('compile', 'kitchen.yaml')]))

    async def test_a_lost_server_while_the_other_builds_waits_for_it(self):
        self.hold(self.receivers[1])
        hall = await self.on_the_second('hall')
        self.receivers[0].outcome = 'drop'
        kitchen = self.add('kitchen')
        await self.until(lambda: self.line.places.asking)
        self.assertEqual((kitchen.state, kitchen in self.line.aside), ('running', True))
        self.receivers[1].finish.set()
        await self.line.idle()
        self.assertEqual((hall.state, kitchen.state, self.where(kitchen)['server']), ('success', 'success', 'Attic'))

    async def test_a_cancel_stops_that_build_on_its_own_server_and_no_other(self):
        self.hold()
        kitchen, hall = self.add('kitchen'), self.add('hall')
        await self.until(lambda: all(receiver.running.is_set() for receiver in self.receivers))
        self.line.cancel(kitchen.id)
        await kitchen.done.wait()
        await self.until(lambda: self.receivers[0].cancelled)
        self.assertEqual((kitchen.state, hall.state, self.receivers[1].cancelled), ('cancelled', 'running', []))
        self.assertEqual([server.connection for server in self.servers.servers], ['online', 'online'])
        # Its server takes the next build at once.
        desk = self.add('desk')
        self.assertEqual(desk.state, 'running')
        self.receivers[0].finish.set()
        self.receivers[1].finish.set()
        await self.line.idle()
        self.assertEqual((hall.state, desk.state), ('success', 'success'))

    async def test_a_cancel_while_it_waits_for_a_server_leaves_nothing_behind(self):
        self.hold(self.receivers[1])
        await self.on_the_second('hall')
        self.receivers[0].outcome = 'drop'
        kitchen = self.add('kitchen')
        await self.until(lambda: self.line.places.asking)
        self.line.cancel(kitchen.id)
        await kitchen.done.wait()
        self.assertEqual((kitchen.state, self.line.places.asking), ('cancelled', []))
        self.receivers[1].finish.set()
        await self.line.idle()

    async def test_a_round_compiles_side_by_side_and_installs_in_order(self):
        # The second is done first: it installs only once the first passed its check (Updater.turn).
        from updates import Updater
        updater = Updater(self.manager, self.tmp / 'data' / 'updates.json')
        self.manager.screen = lambda inbox: None
        self.hold(self.receivers[0])
        checked = asyncio.Event()

        async def update(build):
            installed = await updater.build_and_install(build.screen, build.file, '192.0.2.50', build)
            if installed is None:
                return 'skipped'
            self.line.handoff(build)
            if build.file == 'kitchen.yaml':
                await checked.wait()
            return 'success' if installed else 'failed'
        round = Round()
        builds = [self.add(name, run=update, round=round) for name in self.SCREENS]
        await self.until(self.receivers[0].running.is_set)
        # Hall and desk were built on the other server meanwhile, and touch nothing yet.
        await self.until(lambda: self.receivers[1].files == ['hall.yaml', 'desk.yaml'])
        await self.until(lambda: builds[2].phase == 'ready')
        uploads = lambda: [what[1] for what in self.esphome if what[0] == 'upload']
        self.assertEqual(uploads(), [])
        self.receivers[0].finish.set()
        await self.until(lambda: uploads() == ['kitchen.yaml'])
        await asyncio.sleep(0.1)
        self.assertEqual(uploads(), ['kitchen.yaml'], 'its screen is still being checked')
        checked.set()
        await round.wait()
        self.assertEqual(uploads(), ['kitchen.yaml', 'hall.yaml', 'desk.yaml'])
        self.assertEqual([build.state for build in builds], ['success'] * 3)
        self.assertEqual(self.at_once, 1)

    async def test_a_round_that_fails_keeps_what_was_built_beside_it_off_its_screens(self):
        from updates import Updater
        updater = Updater(self.manager, self.tmp / 'data' / 'updates.json')
        self.receivers[0].outcome = 'failed'
        self.hold(self.receivers[1])

        async def update(build):
            installed = await updater.build_and_install(build.screen, build.file, '192.0.2.50', build)
            return 'skipped' if installed is None else 'success' if installed else 'failed'
        round = Round()
        builds = [self.add(name, run=update, round=round) for name in self.SCREENS]
        await builds[0].done.wait()
        self.receivers[1].finish.set()
        await round.wait()
        self.assertEqual([build.state for build in builds], ['failed', 'skipped', 'skipped'])
        self.assertEqual([what for what in self.esphome if what[0] == 'upload'], [])

    async def test_without_a_usable_server_this_machine_builds_one_at_a_time(self):
        for server in self.servers.servers:
            await server.stop()
            server.connection = 'offline'
        kitchen, hall = self.add('kitchen'), self.add('hall')
        self.assertEqual((kitchen.state, hall.state), ('running', 'queued'))
        await self.line.idle()
        self.assertEqual(self.compiled(), [('compile', 'kitchen.yaml'), ('compile', 'hall.yaml')])
        self.assertEqual((self.where(hall)['where'], self.where(hall)['fallback'], self.at_once), ('here', 'offline', 1))
        self.assertIn('Building here instead.', self.line.log(hall.id)['logs'])

    async def test_a_server_switched_on_again_takes_what_waits_for_this_machine(self):
        first, second = self.servers.servers
        for server in (first, second):
            self.servers.set_enabled(server.id, False)
        held = asyncio.Event()

        async def holding(build):
            await held.wait()
            return 'success'
        self.add('kitchen', run=holding)
        hall = self.add('hall')
        self.assertEqual(hall.state, 'queued')
        self.servers.set_enabled(second.id, True)
        self.assertEqual(hall.state, 'running')
        held.set()
        await self.line.idle()
        self.assertEqual(self.where(hall), {'where': 'server', 'server': 'Attic', 'fallback': None})

    async def test_a_server_without_the_esphome_is_left_alone_until_it_links_again(self):
        self.receivers[0].outcome = 'provision'
        kitchen = self.add('kitchen')
        await self.line.idle()
        self.assertEqual(self.where(kitchen)['server'], 'Attic')
        self.add('hall')
        await self.line.idle()
        self.assertEqual(self.receivers[0].files, ['kitchen.yaml'])
        first = self.servers.servers[0]
        self.assertFalse(first.seen().fits)
        await first.stop()
        first.start()   # as after its update
        await self.until(lambda: first.connection == 'online')
        self.assertTrue(first.seen().fits)

    async def test_one_is_removed_and_the_other_goes_on(self):
        first, second = self.servers.servers
        view = await self.servers.forget(first.id)
        self.assertEqual([server['name'] for server in view['servers']], ['Attic'])
        self.assertEqual(second.connection, 'online')
        # Paired again, by the same key: one row, not two.
        for _ in range(2):
            await self.servers.preview('127.0.0.1', self.receivers[0].port)
            view = await self.servers.pair('127.0.0.1', self.receivers[0].port, self.receivers[0].key)
        self.assertEqual([server['name'] for server in view['servers']], ['Attic', 'Workshop PC'])

    async def asleep(self, *names):
        """The servers stop answering and nobody hears it: their links stay open, as a laptop's with its lid shut."""
        for receiver in self.receivers:
            if receiver.name in names:
                receiver.awake.clear()

    def quick(self):
        """The link's clocks, a hundred times as fast."""
        from build_server import link, server
        for patch in (mock.patch.object(link, 'PING_SECONDS', 0.15), mock.patch.object(link, 'DEAD_SECONDS', 0.45),
                      mock.patch.object(link, 'CLOSE_SECONDS', 0.05), mock.patch.object(link, 'STEP_SECONDS', 0.2),
                      mock.patch.object(server, 'RETRY_SECONDS', (0.05,))):
            patch.start()
            self.addCleanup(patch.stop)

    async def relink(self):
        for server in self.servers.servers:
            await server.stop()
            server.start()
        await self.until(lambda: all(server.connection == 'online' for server in self.servers.servers))

    async def test_a_server_that_falls_asleep_is_noticed_and_is_there_again_when_it_wakes(self):
        self.quick()
        await self.relink()
        await asyncio.sleep(0.6)   # a quiet link that answers stays
        first = self.servers.servers[0]
        self.assertEqual((first.connection, first.links), ('online', 2))
        await self.asleep('Workshop PC')
        await self.until(lambda: first.connection == 'offline', 3)
        self.assertEqual(self.servers.servers[1].connection, 'online')
        kitchen = self.add('kitchen')
        await self.line.idle()
        self.assertEqual(self.where(kitchen)['server'], 'Attic')
        self.receivers[0].awake.set()
        await self.until(lambda: first.connection == 'online', 3)
        hall = self.add('hall')
        await self.line.idle()
        self.assertEqual(self.where(hall)['server'], 'Workshop PC')

    async def test_a_server_that_falls_asleep_while_it_builds_leaves_the_build_to_the_next(self):
        self.quick()
        await self.relink()
        self.hold(self.receivers[0])
        kitchen = self.add('kitchen')
        await self.until(self.receivers[0].running.is_set)
        await asyncio.sleep(0.6)
        self.assertEqual(self.receivers[1].files, [], 'a build that says nothing for a while goes on')
        await self.asleep('Workshop PC')
        await asyncio.wait_for(kitchen.done.wait(), 5)
        self.assertEqual((kitchen.state, self.where(kitchen)['server']), ('success', 'Attic'))
        self.assertEqual([len(receiver.files) for receiver in self.receivers], [1, 1])

    async def test_a_build_that_moved_on_is_not_moved_back(self):
        self.receivers[0].outcome = 'drop'
        self.hold(self.receivers[1])
        kitchen = self.add('kitchen')
        await self.until(self.receivers[1].running.is_set)
        self.receivers[0].outcome = 'completed'
        await self.until(lambda: self.servers.servers[0].links == 2)
        self.assertEqual(self.line.view(kitchen)['server'], 'Attic')
        self.receivers[1].finish.set()
        await self.line.idle()
        self.assertEqual([len(receiver.files) for receiver in self.receivers], [1, 1])

    async def only(self, number):
        """Only this server is on: the others and this machine are switched off."""
        for index, server in enumerate(self.servers.servers):
            if index != number:
                self.servers.set_enabled(server.id, False)
        self.servers.set_here(False)
        return self.servers.servers[number]

    async def test_switched_off_a_server_keeps_its_link_and_finishes_what_it_builds(self):
        self.hold(self.receivers[0])
        kitchen = self.add('kitchen')
        await self.until(self.receivers[0].running.is_set)
        first = self.servers.servers[0]
        self.servers.set_enabled(first.id, False)
        hall = self.add('hall')
        await hall.done.wait()
        self.assertEqual((self.where(hall)['server'], first.connection, kitchen.state), ('Attic', 'online', 'running'))
        self.receivers[0].finish.set()
        await self.line.idle()
        self.assertEqual((kitchen.state, self.where(kitchen)['server']), ('success', 'Workshop PC'))

    async def test_builds_wait_in_line_for_the_one_server_that_is_on(self):
        laptop = await self.only(1)
        await laptop.stop()
        laptop.connection = 'offline'
        kitchen, hall = self.add('kitchen'), self.add('hall')
        await asyncio.sleep(0.1)
        self.assertEqual([build.state for build in (kitchen, hall)], ['queued', 'queued'])
        for build in (kitchen, hall):
            self.assertEqual(self.line.view(build)['waits'], {'id': laptop.id, 'name': 'Attic', 'why': 'offline'})
        # A check, and a screen that only gets what is built, need no server: they go on.
        check = self.line.attended({'file': 'desk.yaml', 'action': 'validate'})
        await check.done.wait()
        self.assertEqual(check.state, 'success')
        self.line.cancel(hall.id)
        self.assertEqual((hall.state, kitchen.state), ('cancelled', 'queued'))
        laptop.start()   # it is opened again
        await asyncio.wait_for(kitchen.done.wait(), 5)
        self.assertEqual((kitchen.state, self.where(kitchen)['server'], self.compiled()), ('success', 'Attic', []))

    async def test_a_server_or_this_machine_switched_on_takes_what_waits(self):
        laptop = await self.only(1)
        await laptop.stop()
        laptop.connection = 'offline'
        kitchen = self.add('kitchen')
        self.servers.set_enabled(self.servers.servers[0].id, True)
        await asyncio.wait_for(kitchen.done.wait(), 5)
        self.assertEqual(self.where(kitchen)['server'], 'Workshop PC')
        self.servers.set_enabled(self.servers.servers[0].id, False)
        hall = self.add('hall')
        self.assertEqual(hall.state, 'queued')
        self.servers.set_here(True)
        await asyncio.wait_for(hall.done.wait(), 5)
        self.assertEqual(self.where(hall), {'where': 'here', 'server': None, 'fallback': 'offline'})

    async def test_a_build_that_loses_the_one_server_that_is_on_waits_for_it(self):
        await self.only(0)
        self.receivers[0].outcome = 'drop'
        with mock.patch.object(build_server.server, 'RETRY_SECONDS', (0.3,)):
            kitchen = self.add('kitchen')
            await self.until(lambda: self.line.places.asking)
            self.assertEqual((self.line.view(kitchen)['waits']['why'], kitchen.state), ('offline', 'running'))
            self.receivers[0].outcome = 'completed'
            await asyncio.wait_for(kitchen.done.wait(), 5)
        self.assertEqual((kitchen.state, len(self.receivers[0].files), self.compiled()), ('success', 2, []))

    async def test_a_build_that_takes_its_server_down_every_time_ends(self):
        await self.only(0)
        self.receivers[0].outcome = 'drop'
        with mock.patch.object(build_server.server, 'RETRY_SECONDS', (0.02,)):
            kitchen = self.add('kitchen')
            await asyncio.wait_for(kitchen.done.wait(), 5)
        self.assertEqual((kitchen.state, len(self.receivers[0].files), self.compiled()), ('failed', 3, []))

    async def test_the_last_one_that_is_on_stays_on(self):
        first, second = (server.id for server in self.servers.servers)
        self.servers.set_enabled(first, False)
        self.servers.set_here(False)
        self.assertFalse(BuildServers(self.tmp / 'data', version='').here)
        with self.assertRaises(build_server.Refused) as caught:
            self.servers.set_enabled(second, False)
        self.assertEqual(caught.exception.args[0], 'last_on')
        # Removed, this machine builds again: a build always has somewhere to go.
        self.assertTrue((await self.servers.forget(second))['here'])
        with self.assertRaises(build_server.Refused):
            self.servers.set_here(False)

    def test_what_compiles_is_what_makes_firmware(self):
        # The line knows before a job starts whether it needs a place to compile (build_queue.need_of).
        from build_queue import need_of
        from firmware.jobs import ACTIONS
        self.assertEqual({action for action in ACTIONS if need_of(action) == 'compile'}, {action for action in ACTIONS if makes_firmware(action)})


if __name__ == '__main__':
    unittest.main()
