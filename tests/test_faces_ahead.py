"""The editor's tiles drawn while nobody is there (screen_manager/app/faces_ahead.py, docs/EMULATOR_ARCHITECTURE.md "Drawn
ahead"): what an editor hands in is kept and drawn once, again under the new firmware's name after an update of the app, and
never in anybody's way. The editor's side is web/tests/library-ahead.spec.ts."""
import asyncio
import base64
import importlib.util
import json
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / 'screen_manager/app'
sys.path.insert(0, str(APP))
import face_drawer  # noqa: E402
import face_store  # noqa: E402
import faces_ahead  # noqa: E402
from test_face_drawer import A, GLASS as DRAWN_ON, real_node  # noqa: E402
from test_face_store import a_face, a_png  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp.test_utils import TestClient, TestServer
    from manager import Manager
    from server import create_app
    from test_screen_owned_settings import fake_ha

GLASS = 'text.hall:480x480:2x3:guition:light:en'
QUESTION = {'shape': {'width': 480, 'height': 480, 'columns': 2, 'rows': 3}, 'glass': DRAWN_ON, 'language': 'en', 'settings': {'name': 'Hall', 'values': {}}, 'offset': 0}


def key(entity='light.a', by='firmware:one.bin', glass=GLASS, columns=1, rows=1):
    """As the editor writes one (web/src/stores/faces.ts faceKey): JSON.stringify."""
    return json.dumps([glass, by, entity, columns, rows, False, '', {'name_scroll': 'off'}], ensure_ascii=False, separators=(',', ':'))


def a_batch(*entities, **more):
    """One layout with a tile for each of these, at the slots 0, 1, 2 and on."""
    return {'layout': {'title': 'Hall', 'homePageId': 'a', 'pages': [{'id': 'a', 'tiles': [
        {'content': {'kind': 'entity', 'entityId': entity}, 'placement': {'row': at // 2, 'column': at % 2, 'rows': 1, 'columns': 1}} for at, entity in enumerate(entities)]}]},
        'examples': [], 'faces': [[at, key(entity, **more)] for at, entity in enumerate(entities)]}


class Ahead(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.data, self.time, self.day = Path(folder.name), [10_000.0], [1_800_000_000.0]
        self.build('one.bin')
        self.faces = face_store.FaceStore(self.data, now=lambda: self.day[0])
        self.someone, self.memory, self.asked = False, 4000, []
        self.start()
        self.refuses, self.without_picture = {}, set()
        for name, value in (('REST', 0), ('EVERY', 0.01)):
            change = patch.object(faces_ahead, name, value)
            change.start()
            self.addCleanup(change.stop)
        quick = patch.object(faces_ahead, 'LEAST', 0)
        quick.start()
        self.addCleanup(quick.stop)

    def build(self, name, abi='abi1'):
        (self.data / 'drawer.json').write_text(json.dumps({'firmware': {'full': {'binary': f'assets/{name}'}}, 'plugin_abi': abi}))

    def start(self):
        """The app, as after a restart."""
        self.ahead = faces_ahead.FacesAhead(self.data, self.faces, A('/node'), self.data, busy=lambda: self.someone, free=lambda: self.memory,
                                            clock=lambda: self.time[0], now=lambda: self.day[0])
        self.ahead.draw, self.ahead.versions = self.draw, self.versions
        self.time[0] += faces_ahead.QUIET

    async def versions(self, screen, abi):
        return {'bus': '2.0.0'} if (screen, abi) == ('text.hall', 'abi1') else {}

    async def draw(self, question):
        self.asked.append(question)
        tiles = [tile for page in question['layout']['pages'] for tile in page['tiles']]
        wrong = {tile['placement']['row'] * 2 + tile['placement']['column']: 'no such entity' for tile in tiles if tile['content']['entityId'] in self.refuses}
        if wrong:
            return {'refused': wrong}
        cards = []
        for tile in tiles:
            slot = tile['placement']['row'] * 2 + tile['placement']['column']
            waits = tile['content']['entityId'] in self.without_picture
            cards.append({'slot': slot, 'w': 4, 'h': 2, **({'wait': True} if waits else {'png': base64.b64encode(a_png()).decode(), 'parts': {'icon': {'x': 1, 'y': 1, 'w': 2, 'h': 1}}})})
        return {'pages': [{'at': 0, 'cards': cards}]}

    def take(self, *batches, glass=GLASS, **more):
        return self.ahead.take({'glass': glass, 'question': {**QUESTION, **more}, 'batches': list(batches)})

    def kept(self, *keys):
        return [face['key'] for face in self.faces.look(GLASS, list(keys))]

    async def test_what_is_handed_in_is_drawn_once(self):
        self.assertEqual(self.take(a_batch('light.a', 'light.b'), a_batch('light.c')), 3)
        self.assertEqual(await self.ahead.view(), {'on': True, 'total': 3, 'ready': 0})
        self.assertEqual(await self.ahead.round(), 3)
        self.assertEqual(self.kept(key('light.a'), key('light.b'), key('light.c')), [key('light.a'), key('light.b'), key('light.c')])
        [face] = self.faces.look(GLASS, [key('light.a')])
        self.assertEqual({name: face[name] for name in ('width', 'height', 'columns', 'rows', 'parts')},
                         {'width': 4, 'height': 2, 'columns': 1, 'rows': 1, 'parts': {'icon': {'x': 1, 'y': 1, 'w': 2, 'h': 1}}})
        # Asked as a page somebody looks at is, with the cards' own pictures.
        self.assertEqual({name: self.asked[0][name] for name in ('shape', 'glass', 'patient', 'cards')},
                         {'shape': QUESTION['shape'], 'glass': DRAWN_ON, 'patient': True, 'cards': True})
        self.assertEqual((await self.ahead.round(), len(self.asked)), (0, 2))
        self.assertEqual((await self.ahead.view())['ready'], 3)
        # What a browser already handed in is not drawn either.
        self.take(a_batch('light.a', 'light.d'))
        self.faces.keep(GLASS, [{**a_face(), 'key': key('light.d')}])
        self.assertEqual(await self.ahead.round(), 0)

    async def test_after_an_update_all_of_it_is_drawn_under_the_new_firmwares_name(self):
        self.take(a_batch('light.a'), {**a_batch('plugin:bus.next', by='bus@1.0.0#abi0'), 'examples': [0]}, plugins={'screen': 'text.hall', 'abi': 'abi0', 'ids': ['bus']})
        await self.ahead.round()
        self.assertEqual(self.kept(key('light.a')), [key('light.a')])
        # The plugin's tile is asked for by the version the screen runs now and the number of this firmware.
        self.assertEqual(self.kept(key('plugin:bus.next', by='bus@2.0.0#abi1')), [key('plugin:bus.next', by='bus@2.0.0#abi1')])
        self.assertEqual(self.asked[-1]['examples'], [0])
        self.build('two.bin')
        self.start()
        self.assertEqual((await self.ahead.view())['ready'], 1, 'the plugin draws its own tile, whose name did not change')
        self.assertEqual(await self.ahead.round(), 1)
        self.assertEqual(self.kept(key('light.a', by='firmware:two.bin')), [key('light.a', by='firmware:two.bin')])
        self.assertEqual(self.kept(key('light.a')), [], 'nobody asks for what the firmware before drew')
        # A plugin the screen does not run any more has nothing that draws it.
        self.take(a_batch('plugin:gone.tile', by='gone@1.0.0#abi1'), plugins={'screen': 'text.hall', 'abi': 'abi1', 'ids': ['gone']})
        self.assertEqual((await self.ahead.view())['total'], 0)

    async def test_a_name_the_editor_wrote_stays_its_own_text(self):
        # JavaScript writes a number and a letter its own way; only what is another name is written anew.
        odd = f'["{GLASS}","firmware:one.bin","sensor.a",1,1,false,"Küche 🍳",{{"v":1e-7}}]'
        self.assertEqual(self.ahead.key_now(odd, {}), odd)
        self.build('two.bin')
        self.start()
        self.assertEqual(self.ahead.key_now(key('sensor.küche'), {}), key('sensor.küche', by='firmware:two.bin'))

    async def test_it_never_begins_while_somebody_is_there(self):
        self.take(a_batch('light.a'), a_batch('light.b'))
        self.ahead.touch()
        self.assertEqual(await self.ahead.round(), 0)
        self.time[0] += faces_ahead.QUIET - 1
        self.assertEqual(await self.ahead.round(), 0)
        self.time[0] += 1
        self.someone = True  # an editor that stands open, a screen that is being built
        self.assertEqual(await self.ahead.round(), 0)
        self.someone, self.memory = False, 500
        self.assertEqual(await self.ahead.round(), 0)
        self.memory = None  # a machine that does not say
        self.ahead.choice.set(False)
        self.assertEqual(await self.ahead.round(), 0)
        self.start()
        self.assertFalse(self.ahead.choice.on, 'off stays off')
        self.ahead.choice.set(True)
        self.assertEqual(await self.ahead.round(), 2)

    async def test_it_stops_at_the_next_piece_when_somebody_comes(self):
        self.take(a_batch('light.a'), a_batch('light.b'), a_batch('light.c'))
        drawn = self.ahead.draw

        async def someone_comes(question):
            if len(self.asked) == 1:
                self.ahead.touch()
            return await drawn(question)
        self.ahead.draw = someone_comes
        self.assertEqual(await self.ahead.round(), 2)
        self.assertEqual((await self.ahead.view())['ready'], 2)
        self.time[0] += faces_ahead.QUIET
        self.assertEqual(await self.ahead.round(), 1)

    async def test_it_rests_twice_as_long_as_it_worked(self):
        self.take(a_batch('light.a'), a_batch('light.b'))
        drawn, rests = self.ahead.draw, []

        async def slow(question):
            self.time[0] += 1.5
            return await drawn(question)

        async def sleep(seconds): rests.append(seconds)
        self.ahead.draw = slow
        with patch.object(faces_ahead, 'REST', 2), patch.object(faces_ahead, 'LEAST', 0.5), patch.object(faces_ahead.asyncio, 'sleep', sleep):
            await self.ahead.round()
        self.assertEqual(rests, [3.0, 3.0])

    async def test_a_tile_that_gives_no_picture_holds_up_no_other_and_waits_a_day(self):
        self.take(a_batch('light.a', 'sensor.gone', 'screen.map'))
        self.refuses, self.without_picture = {'sensor.gone'}, {'screen.map'}
        self.assertEqual(await self.ahead.round(), 1)
        self.assertEqual(self.kept(key('light.a'), key('sensor.gone'), key('screen.map')), [key('light.a')])
        asked = len(self.asked)
        self.assertEqual((await self.ahead.round(), len(self.asked)), (0, asked))
        self.without_picture = set()
        self.day[0] += faces_ahead.AGAIN + 1
        self.assertEqual(await self.ahead.round(), 1)
        self.assertEqual(self.kept(key('screen.map')), [key('screen.map')])

    async def test_nothing_is_drawn_without_node_which_is_fetched_meanwhile(self):
        self.take(a_batch('light.a'))
        wanted = []
        self.ahead.node = A(None)
        self.ahead.node.want = lambda: wanted.append(1) or ''
        self.assertEqual((await self.ahead.round(), len(wanted), self.asked), (0, 1, []))
        # A home without internet is not asked to fetch it all night long, only the next day again.
        self.assertEqual((await self.ahead.round(), len(wanted)), (0, 1))
        self.day[0] += faces_ahead.AGAIN + 1
        self.assertEqual((await self.ahead.round(), len(wanted)), (0, 2))
        self.ahead.node = A('/node')
        self.assertEqual(await self.ahead.round(), 1)

        async def cannot(_question): raise face_drawer.Unable('no memory')
        self.ahead.draw = cannot
        self.take(a_batch('light.z'))
        with self.assertLogs('screen_manager', 'INFO'):
            self.assertEqual(await self.ahead.round(), 0)
        self.assertFalse(self.ahead.working)

    async def test_what_nobody_looks_at_any_more_goes(self):
        other = GLASS.replace('hall', 'attic')
        self.take(a_batch('light.a'))
        self.take(a_batch('light.b', glass=other), glass=other)
        self.assertEqual((await self.ahead.view())['total'], 2)
        for _ in range(3):
            self.day[0] += 15 * 86400
            self.ahead.asked(GLASS)
        self.assertEqual((await self.ahead.view())['total'], 1)
        # The app's room for pictures is for what browsers hand in as well.
        self.faces.keep(GLASS, [a_face()])
        self.faces.most = self.faces.size()
        self.assertEqual(await self.ahead.round(), 0)

    async def test_a_phone_that_lists_its_library_leaves_anothers_as_it_is(self):
        shelf = {**a_batch('light.b', 'light.c'), 'library': True}
        self.assertEqual(self.ahead.take({'glass': GLASS, 'question': QUESTION, 'batches': [a_batch('light.a'), shelf], 'library': True}), 3)
        # Its pages are the newest there are, and the library another browser handed in stays worth drawing, once.
        for _ in range(2):
            self.assertEqual(self.ahead.take({'glass': GLASS, 'question': QUESTION, 'batches': [a_batch('light.d')], 'library': False}), 3)
        self.assertEqual(await self.ahead.round(), 3)
        self.assertEqual(self.kept(*map(key, ('light.a', 'light.b', 'light.c', 'light.d'))), [key('light.b'), key('light.c'), key('light.d')])
        # One that shows the library says what it holds now.
        self.assertEqual(self.ahead.take({'glass': GLASS, 'question': QUESTION, 'batches': [a_batch('light.a')], 'library': True}), 1)

    def test_only_what_an_editor_would_hand_in_is_taken(self):
        camera, foreign = a_batch('light.a', 'camera.door'), a_batch('light.b', glass='text.other:1x1')
        self.assertEqual(self.take(camera, foreign), 1, 'never a camera, nor a tile of another glass')
        self.assertEqual(self.take(a_batch('light.c')), 1)
        held = json.loads(next(self.ahead.folder.glob('*.json')).read_text())
        self.assertEqual([slot_key for batch in held['batches'] for slot_key in batch['faces']], [[0, key('light.c')]], 'the last one counts')
        for wrong in ({'glass': ''}, {'glass': 5}, {'question': None}, {'question': {'glass': {}}}, {'batches': 'x'}, {'batches': ['x']}, {'batches': [{}]}, {'batches': [{'layout': {}, 'faces': []}]}):
            with self.assertRaises(ValueError, msg=str(wrong)):
                self.ahead.take({'glass': GLASS, 'question': QUESTION, 'batches': [a_batch('light.a')], **wrong})
        with patch.object(faces_ahead, 'MOST_FACES', 1), self.assertRaises(ValueError):
            self.take(a_batch('light.a', 'light.b'))
        with patch.object(faces_ahead, 'MOST_GLASSES', 1):
            self.day[0] += 5
            self.take(a_batch('light.b', glass='text.b:1'), glass='text.b:1')
            self.assertEqual(len(list(self.ahead.folder.glob('*.json'))), 1)


@unittest.skipUnless(HAS_AIOHTTP and real_node(), 'needs aiohttp and Node 22.13 or newer')
class WithTheRealFirmware(unittest.IsolatedAsyncioTestCase):
    async def test_an_editors_library_stands_ready_for_the_next_one(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, DRAWER_NODE=real_node()), patch.object(faces_ahead, 'LEAST', 0):
            (Path(tmp) / 'screens.json').write_text(json.dumps({'version': 1, 'screens': {}}))
            manager = Manager(fake_ha(), Path(tmp) / 'screens.json')
            manager.ha.states.update({'light.a': {'state': 'on', 'attributes': {'friendly_name': 'Lamp', 'brightness': 128}}})
            async with TestClient(TestServer(create_app(manager, True))) as client:
                csrf = {'X-Screen-CSRF': (await (await client.get('/api/inventory?light=1')).json())['csrf']}
                name = f'firmware:{manager.ahead.build()[0]}'
                tile = {'id': 'a' * 16, 'content': {'kind': 'entity', 'entityId': 'light.a'}, 'interaction': {}, 'appearance': {'label': 'Desk'}, 'placement': {'row': 1, 'column': 1, 'columns': 1, 'rows': 1}}
                page = {'id': f'{1:016x}', 'navigation': {'excludeFromPagination': False}, 'tiles': [tile], 'topbar': {'leading': [], 'title': {'source': 'screen'}, 'trailing': []}}
                handed = {'glass': GLASS, 'question': QUESTION, 'batches': [{'layout': {'title': 'Hall', 'homePageId': page['id'], 'pages': [page]}, 'examples': [], 'faces': [[3, key(by=name)]]}]}
                answer = await client.post('/api/faces/ahead', json=handed, headers=csrf)
                self.assertEqual((answer.status, await answer.json()), (200, {'faces': 1}))
                self.assertEqual(await (await client.get('/api/faces/ahead')).json(), {'on': True, 'total': 1, 'ready': 0})
                # Every question is somebody who is there.
                self.assertEqual(await manager.ahead.round(), 0)
                manager.ahead.touched -= faces_ahead.QUIET
                self.assertEqual(await manager.ahead.round(), 1)
                self.assertEqual((await (await client.get('/api/faces/ahead')).json())['ready'], 1)
                answer = await (await client.post('/api/faces/look', json={'glass': GLASS, 'keys': [key(by=name)]}, headers=csrf)).json()
                [face] = answer['faces']
                body = base64.b64decode(face['png'])
                self.assertEqual(struct.unpack('>II', body[16:24]), (face['width'], face['height']))
                self.assertGreater(face['width'], 150)
                self.assertGreater(face['parts']['icon']['w'], 20)
                answer = await client.put('/api/faces/ahead', json={'on': False}, headers=csrf)
                self.assertEqual((await answer.json())['on'], False)
            self.assertIsNone(manager.drawer.process, 'it goes with the app')


if __name__ == '__main__':
    unittest.main()
