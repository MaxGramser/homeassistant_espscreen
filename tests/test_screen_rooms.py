"""The room New screen asks for (screen_rooms.py): kept until Home Assistant has the screen, set there once, forgotten."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import screen_rooms  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp.test_utils import TestClient, TestServer
    from firmware import Firmware
    from manager_fixtures import with_screen_grid
    from manager import Manager
    from server import create_app
    from test_screen_owned_settings import fake_ha


class No(ConnectionError):
    detail = 'not today'


class Registry:
    """Home Assistant's area and device registry, as its websocket commands answer."""

    def __init__(self, areas=()):
        self.areas = [dict(area) for area in areas]
        self.devices, self.calls, self.fails = {}, [], {}

    async def request(self, kind, **data):
        self.calls.append(kind)
        if self.fails.get(kind):
            raise self.fails[kind].pop(0) if len(self.fails[kind]) == 1 else self.fails[kind][0]
        if kind == 'config/area_registry/list':
            return [dict(area) for area in self.areas]
        if kind == 'config/area_registry/create':
            self.areas.append({'area_id': data['name'].lower().replace(' ', '_'), 'name': data['name']})
            return dict(self.areas[-1])
        if kind == 'config/device_registry/update':
            self.devices[data['device_id']] = data['area_id']
            return {}
        raise AssertionError(kind)


class TheRoom(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / 'screen-rooms.json'
        self.rooms = screen_rooms.ScreenRooms(self.path)
        self.ha = Registry([{'area_id': 'kitchen', 'name': 'Kitchen'}, {'area_id': 'living_room', 'name': 'Living room'}])

    async def look(self, screens, nodes=('hall',)):
        await self.rooms.settle(self.ha, screens, set(nodes), No)

    async def test_it_waits_for_the_screen_over_a_restart_and_is_set_once(self):
        self.rooms.ask('hall', {'id': 'kitchen'})
        self.rooms = screen_rooms.ScreenRooms(self.path)
        await self.look({'other': 'd9'})
        self.assertEqual(self.ha.calls, [])
        await self.look({'hall': 'd1'})
        self.assertEqual(self.ha.devices, {'d1': 'kitchen'})
        # Moved in Home Assistant afterwards, it stays where it was put.
        self.ha.devices['d1'] = 'living_room'
        await self.look({'hall': 'd1'})
        self.assertEqual(self.ha.devices, {'d1': 'living_room'})
        self.assertEqual(screen_rooms.ScreenRooms(self.path).rooms, {})

    async def test_a_new_room_is_made_when_the_screen_is_there(self):
        self.rooms.ask('hall', {'name': '  The   pantry '})
        await self.look({})
        self.assertEqual(len(self.ha.areas), 2)
        await self.look({'hall': 'd1'})
        self.assertEqual(self.ha.areas[-1]['name'], 'The pantry')
        self.assertEqual(self.ha.devices, {'d1': 'the_pantry'})

    async def test_a_room_made_meanwhile_is_not_made_twice(self):
        self.rooms.ask('hall', {'name': 'livingRoom'})
        await self.look({'hall': 'd1'})
        self.assertEqual(len(self.ha.areas), 2)
        self.assertEqual(self.ha.devices, {'d1': 'living_room'})

    async def test_a_lost_connection_is_tried_again_and_a_no_is_not(self):
        self.rooms.ask('hall', {'id': 'kitchen'})
        self.ha.fails['config/device_registry/update'] = [TimeoutError()]
        with self.assertRaises(TimeoutError):
            await self.look({'hall': 'd1'})
        self.ha.fails.clear()
        await self.look({'hall': 'd1'})
        self.assertEqual(self.ha.devices, {'d1': 'kitchen'})
        self.rooms.ask('hall', {'name': 'Attic'})
        self.ha.fails['config/area_registry/create'] = [No()]
        with self.assertLogs(screen_rooms.LOG, 'WARNING') as said:
            await self.look({'hall': 'd1'})
        self.assertIn('not today', said.output[0])
        self.assertEqual(self.rooms.rooms, {})

    async def test_a_room_that_is_gone_is_not_made_again(self):
        self.rooms.ask('hall', {'id': 'attic'})
        await self.look({'hall': 'd1'})
        self.assertEqual((self.ha.devices, len(self.ha.areas), self.rooms.rooms), ({}, 2, {}))

    def test_the_room_counts_by_name_while_it_waits(self):
        self.rooms.ask('hall', {'id': 'kitchen'})
        self.rooms.ask('attic', {'name': 'The attic'})
        self.assertEqual([self.rooms.named(node, self.ha.areas) for node in ('hall', 'attic', 'other', None)],
                         ['Kitchen', 'The attic', '', ''])
        self.rooms.ask('hall', {'id': 'gone'})
        self.assertEqual(self.rooms.named('hall', self.ha.areas), '')

    async def test_no_room_and_a_removed_profile_forget_the_answer(self):
        self.rooms.ask('hall', {'id': 'kitchen'})
        self.rooms.ask('hall', None)
        self.assertEqual(self.rooms.rooms, {})
        self.rooms.ask('hall', {'id': 'kitchen'})
        await self.look({}, nodes=())
        self.assertEqual(self.rooms.rooms, {})
        for wrong in ('kitchen', {}, {'name': '  '}, {'id': 3}, []):
            self.assertIsNone(screen_rooms.answer(wrong), wrong)

    def test_the_list_keeps_home_assistants_order_and_names_the_floor(self):
        self.assertEqual(screen_rooms.listed([{'area_id': 'b', 'name': 'B', 'floor_id': 'up'}, {'area_id': 'a', 'name': 'A'}, None],
                                             [{'floor_id': 'up', 'name': 'Upstairs'}]),
                         [{'id': 'b', 'name': 'B', 'floor': 'Upstairs'}, {'id': 'a', 'name': 'A'}])


@unittest.skipUnless(HAS_AIOHTTP, 'needs aiohttp')
class ThroughTheApp(unittest.IsolatedAsyncioTestCase):
    async def test_new_screens_answer_reaches_the_device(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'screens.json').write_text(json.dumps({'version': 1, 'screens': {}}))
            ha, registry = with_screen_grid(fake_ha()), Registry([{'area_id': 'kitchen', 'name': 'Kitchen'}])
            ha.areas, ha.floors, ha.request = registry.areas, [], registry.request
            manager = Manager(ha, Path(tmp) / 'screens.json')
            manager.firmware = Firmware(Path(tmp) / 'esphome', Path(tmp) / 'data')
            async with TestClient(TestServer(create_app(manager, True))) as client:
                csrf = (await (await client.get('/api/inventory?light=1')).json())['csrf']
                self.assertEqual((await (await client.get('/api/firmware')).json())['areas'], [{'id': 'kitchen', 'name': 'Kitchen'}])
                made = await client.post('/api/firmware/profiles', headers={'X-Screen-CSRF': csrf}, json={
                    'board': 'cyd', 'name': 'pantry-1', 'friendly_name': 'Pantry 1', 'wifi_ssid': 's', 'wifi_password': 'password',
                    'area': {'name': 'Pantry'}})
                self.assertEqual(made.status, 200, await made.text())
                await manager.settle_rooms()
                self.assertEqual(registry.devices, {})
                manager.screens = lambda: [{'node': 'pantry-1', 'device_id': 'd7'}]
                await manager.settle_rooms()
                self.assertEqual(registry.devices, {'d7': 'pantry'})


if __name__ == '__main__':
    unittest.main()
