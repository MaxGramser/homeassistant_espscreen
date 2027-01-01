"""The settings a new screen starts with on its glass (screen_starts.py): kept until the screen is there, set once, forgotten."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import core  # noqa: E402
import screen_starts  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp.test_utils import TestClient, TestServer
    from firmware import Firmware
    from manager_fixtures import with_screen_grid
    from manager import Manager
    from server import create_app
    from test_screen_owned_settings import ENTITY_IDS, fake_ha

LARGE, SMALL, PAPER = 'reterminald1001', 'guition', 'reterminale1001'
DOCK = {'dock_standing': True}


class WhatABoardStartsWith(unittest.TestCase):
    def test_the_dock_stands_on_every_lit_glass_from_seven_inches(self):
        for board, shape in core.SHAPES.items():
            large = shape['catalog']['inch'] >= 7 and not core.is_paper({'board': board})
            self.assertEqual(screen_starts.start_of(board), DOCK if large else {}, board)
        self.assertEqual([screen_starts.start_of(board) for board in (LARGE, SMALL, PAPER, 'no_such_board', None)], [DOCK, {}, {}, {}, {}])

    def test_every_start_is_a_setting_with_another_value_than_the_firmwares(self):
        for _, settings in screen_starts.START:
            for key, value in settings.items():
                self.assertNotEqual(core.SETTING_RULES[key][0], value, key)
                self.assertIn(key, core.SETTING_ENTITIES)


class TheStart(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / 'screen-starts.json'
        self.starts, self.changed = screen_starts.ScreenStarts(self.path), []
        self.shown = {'owner': 'screen', 'keys': ['brightness', 'dock_standing'], 'unavailable': []}

    async def look(self, online=True, there=True, nodes=('hall',)):
        async def change(inbox, settings):
            self.changed.append((inbox, settings))
        await self.starts.settle({'hall': {'id': 'text.hall', 'online': online}} if there else {}, set(nodes),
                                 lambda screen: self.shown, change)

    async def test_set_once_and_then_the_persons(self):
        self.starts.ask('hall', LARGE)
        await self.look(there=False)
        self.assertEqual(self.changed, [], 'not in Home Assistant yet')
        self.starts = screen_starts.ScreenStarts(self.path)   # the app started again meanwhile
        await self.look()
        await self.look()
        self.assertEqual(self.changed, [('text.hall', DOCK)])
        self.assertEqual(screen_starts.ScreenStarts(self.path).boards, {})

    async def test_it_waits_until_the_setting_can_be_changed(self):
        self.starts.ask('hall', LARGE)
        await self.look(online=False)
        for shown in ({'owner': 'layout', 'keys': ['brightness'], 'unavailable': []}, {'owner': 'screen', 'keys': ['brightness'], 'unavailable': []},
                      {'owner': 'screen', 'keys': ['dock_standing'], 'unavailable': ['dock_standing']}):
            self.shown = shown
            await self.look()
        self.assertEqual((self.changed, self.starts.boards), ([], {'hall': LARGE}))

    async def test_trouble_keeps_it_for_the_next_look(self):
        self.starts.ask('hall', LARGE)

        async def away(inbox, settings):
            raise ConnectionError('away')
        with self.assertRaises(ConnectionError):
            await self.starts.settle({'hall': {'id': 'text.hall', 'online': True}}, {'hall'}, lambda screen: self.shown, away)
        await self.look()
        self.assertEqual(self.changed, [('text.hall', DOCK)])

    async def test_nothing_is_kept_for_a_small_glass_or_a_profile_that_went(self):
        self.starts.ask('hall', SMALL)
        self.assertEqual(self.starts.boards, {})
        self.starts.ask('hall', LARGE)
        self.starts.ask('hall', SMALL)   # made again on another board
        self.assertEqual(self.starts.boards, {})
        self.starts.ask('hall', LARGE)
        await self.look(there=False, nodes=())
        self.assertEqual((self.starts.boards, self.changed), ({}, []))


@unittest.skipUnless(HAS_AIOHTTP, 'needs aiohttp')
class ThroughTheApp(unittest.IsolatedAsyncioTestCase):
    async def made(self, board):
        """What Home Assistant is asked to do for a screen New screen makes on `board`, and for one that was there already."""
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'screens.json').write_text(json.dumps({'version': 1, 'screens': {}}))
            ha = with_screen_grid(fake_ha(core.FIRMWARE_VERSION))
            ha.floors = []
            manager = Manager(ha, Path(tmp) / 'screens.json')
            manager.firmware = Firmware(Path(tmp) / 'esphome', Path(tmp) / 'data')
            await manager.settle_starts()
            self.assertEqual(ha.calls, [], 'a screen that was there keeps what it has')
            async with TestClient(TestServer(create_app(manager, True))) as client:
                csrf = (await (await client.get('/api/inventory?light=1')).json())['csrf']
                made = await client.post('/api/firmware/profiles', headers={'X-Screen-CSRF': csrf}, json={
                    'board': board, 'name': 'pantry-1', 'friendly_name': 'Pantry 1', 'wifi_ssid': 's', 'wifi_password': 'password'})
                self.assertEqual(made.status, 200, await made.text())
                await manager.settle_starts()
                self.assertEqual(ha.calls, [], 'the new one is not there yet')
                ha.states['sensor.node']['state'], ha.states['sensor.board']['state'] = 'pantry-1', board
                await manager.settle_starts()
                await manager.settle_starts()
            return ha.calls

    async def test_a_new_large_screen_gets_the_dock_and_a_small_one_does_not(self):
        self.assertEqual(await self.made(LARGE), [('switch.turn_on', {'entity_id': ENTITY_IDS['dock_standing']})])
        self.assertEqual(await self.made(SMALL), [])


if __name__ == '__main__':
    unittest.main()
