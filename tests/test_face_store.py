"""The editor's pictures kept in the app for every browser (screen_manager/app/face_store.py,
docs/EMULATOR_ARCHITECTURE.md "Kept in the app"). The editor's side is web/tests/shared-faces.spec.ts, which holds
name() to the same numbers."""
import base64
import importlib.util
import json
import struct
import sys
import tempfile
import threading
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import face_store  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp.test_utils import TestClient, TestServer
    from manager import Manager
    from server import create_app
    from test_screen_owned_settings import fake_ha

GLASS = 'text.hall:480x480:2x3:170:light:en'


def a_png(width=4, height=2, fill=b'\x10'):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\x00' + fill * 3 * width for _ in range(height))
    return face_store.PNG + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b'')


def key_of(entity='light.lamp', glass=GLASS):
    return json.dumps([glass, 'firmware:abc', entity, 1, 1, False, '', {}])


def a_face(entity='light.lamp', png=None, **more):
    return {'key': key_of(entity), 'width': 218, 'height': 118, 'columns': 1, 'rows': 1,
            'png': base64.b64encode(png if png is not None else a_png()).decode(), **more}


class FaceStoreTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.clock = [1_000_000.0]
        self.store = face_store.FaceStore(self.folder.name, now=lambda: self.clock[0])

    def test_the_name_of_a_text_is_the_editors(self):
        # web/tests/shared-faces.spec.ts holds faceName() to the same three.
        self.assertEqual(face_store.name(''), '811c9dc59747b28c')
        self.assertEqual(face_store.name('abc'), '1a47e90bf9ad166d')
        self.assertEqual(face_store.name('Küche ☀'), 'f076ff5332d44878')
        self.assertEqual(len(face_store.name(key_of())), 16)
        self.assertNotEqual(face_store.name(key_of('light.a')), face_store.name(key_of('light.b')))

    def test_keeps_a_picture_and_gives_it_to_the_next_browser_as_it_came(self):
        parts = {'name': {'x': 1, 'y': 2, 'w': 3, 'h': 4}}
        self.assertEqual(self.store.keep(GLASS, [a_face(parts=parts)]), 1)
        self.assertEqual(self.store.names(GLASS), [face_store.name(key_of())])
        [found] = self.store.look(GLASS, [key_of(), key_of('light.other')])
        self.assertEqual(found['key'], key_of())
        self.assertEqual((found['width'], found['height'], found['columns'], found['rows']), (218, 118, 1, 1))
        self.assertEqual(found['parts'], parts)
        self.assertEqual(base64.b64decode(found['png']), a_png())
        # Another store on the same folder (the app restarted) has it too.
        again = face_store.FaceStore(self.folder.name)
        self.assertEqual(again.names(GLASS), [face_store.name(key_of())])
        self.assertEqual(len(again.look(GLASS, [key_of()])), 1)

    def test_a_glass_has_its_own_pictures(self):
        self.store.keep(GLASS, [a_face()])
        self.assertEqual(self.store.names('overview'), [])
        self.assertEqual(self.store.look('overview', [key_of()]), [])

    def test_never_a_cameras_or_an_images_card_nor_a_drafts_page(self):
        faces = [a_face('camera.door'), a_face('image.map'), {**a_face(), 'key': json.dumps([GLASS, 'page', 'p1'])}, a_face('light.ok')]
        self.assertEqual(self.store.keep(GLASS, faces), 1)
        self.assertEqual(self.store.names(GLASS), [face_store.name(key_of('light.ok'))])
        self.assertEqual(self.store.look(GLASS, [key_of('camera.door')]), [])
        self.assertFalse(face_store.shareable(key_of('camera.door')))
        self.assertFalse(face_store.shareable(key_of('image.s8')))
        self.assertTrue(face_store.shareable(key_of('media_player.tv')))
        # Nor a card that shows a camera another way: a plugin's tile of one, an option that names one.
        self.assertFalse(face_store.shareable(json.dumps([GLASS, 'frame@1.0.0#abc', 'plugin:frame.photo', 2, 2, False, '', {'plugin': {'entity': 'camera.door'}}])))
        self.assertFalse(face_store.shareable(json.dumps([GLASS, 'firmware:abc', 'screen.button', 1, 1, False, '', {'button': {'picture': 'image.garden'}}])))
        self.assertTrue(face_store.shareable(json.dumps([GLASS, 'firmware:abc', 'light.camera_lamp', 1, 1, False, 'camera.', {}])))
        self.assertTrue(face_store.shareable(json.dumps(['overview', 'text.hall', 'guition', 480, 480, 2, 3, None, False, 'abcd1234'])))

    def test_takes_only_what_is_a_picture_of_a_key(self):
        bad = [
            a_face(png=b'not a png'),
            a_face(png=a_png()[:20]),
            {**a_face(), 'png': '%%%'},
            {**a_face(), 'key': 'no json'},
            {**a_face(), 'key': 'x' * 5000},
            {**a_face(), 'width': '218'},
            {**a_face(), 'rows': -1},
            'a string',
            {**a_face('light.big'), 'png': base64.b64encode(a_png() + b'\x00' * (face_store.MOST_FACE + 1)).decode()},
        ]
        self.assertEqual(self.store.keep(GLASS, bad), 0)
        self.assertEqual(self.store.names(GLASS), [])
        with self.assertRaises(ValueError):
            self.store.keep('', [a_face()])
        with self.assertRaises(ValueError):
            self.store.keep(GLASS, 'faces')

    def test_a_file_that_is_not_the_keys_picture_is_not_given(self):
        self.store.keep(GLASS, [a_face()])
        path = self.store._path(GLASS, key_of())
        path.write_bytes(b'{"key": "another"}\n' + a_png())
        self.assertEqual(self.store.look(GLASS, [key_of()]), [])
        path.write_bytes(b'junk')
        self.assertEqual(self.store.look(GLASS, [key_of()]), [])

    def test_the_oldest_go_when_the_room_is_full_and_what_is_used_stays(self):
        one = len(json.dumps({'key': key_of('light.l0'), 'width': 218, 'height': 118, 'columns': 1, 'rows': 1}, separators=(',', ':'))) + 1 + len(a_png())
        store = face_store.FaceStore(self.folder.name, most=one * 5, now=lambda: self.clock[0])
        for index in range(5):
            self.clock[0] += 10
            store.keep(GLASS, [a_face(f'light.l{index}')])
        self.assertEqual(len(store.names(GLASS)), 5)
        # The first is looked at two days later: it counts as used then.
        self.clock[0] += 2 * 86400
        self.assertEqual(len(store.look(GLASS, [key_of('light.l0')])), 1)
        self.clock[0] += 10
        store.keep(GLASS, [a_face('light.l5')])
        names = store.names(GLASS)
        self.assertIn(face_store.name(key_of('light.l0')), names)
        self.assertIn(face_store.name(key_of('light.l5')), names)
        self.assertNotIn(face_store.name(key_of('light.l1')), names)
        self.assertLessEqual(len(names), 5)

    def test_what_nobody_asked_for_in_a_month_goes(self):
        self.store.keep(GLASS, [a_face('light.old')])
        self.clock[0] += (face_store.KEEP_DAYS + 1) * 86400
        self.store.keep(GLASS, [a_face('light.new')])
        self.assertEqual(self.store.names(GLASS), [face_store.name(key_of('light.new'))])

    def test_an_empty_or_cut_file_after_a_power_cut_is_no_picture(self):
        # Kept without waiting for the disk (atomic.write_bytes, durable=False): the reader is what makes that safe.
        self.store.keep(GLASS, [a_face()])
        path = self.store._path(GLASS, key_of())
        for left in (b'', path.read_bytes()[:40]):
            path.write_bytes(left)
            self.assertEqual(self.store.look(GLASS, [key_of()]), [])
        self.assertEqual(self.store.keep(GLASS, [a_face()]), 1)
        self.assertEqual(len(self.store.look(GLASS, [key_of()])), 1)
        self.assertEqual([p.name for p in path.parent.iterdir()], [path.name], 'nothing temporary is left')

    def test_two_browsers_at_once(self):
        # Each request is a thread: one hands pictures in and has the oldest go, while another asks for the names.
        every = sys.getswitchinterval()
        sys.setswitchinterval(1e-6)
        self.addCleanup(sys.setswitchinterval, every)
        store, failed, done = face_store.FaceStore(self.folder.name, most=12_000), [], threading.Event()

        def ask():
            while not done.is_set():
                try:
                    store.names(GLASS)
                    store.look(GLASS, [key_of('light.a_1')])
                except Exception as error:  # noqa: BLE001 - whatever it is, a browser got no answer
                    failed.append(repr(error))
                    return

        def hand(which):
            for number in range(250):
                store.keep(GLASS, [a_face(f'light.{which}_{number}')])
        asking = [threading.Thread(target=ask) for _ in range(2)]
        handing = [threading.Thread(target=hand, args=(which,)) for which in 'ab']
        for thread in asking + handing:
            thread.start()
        for thread in handing:
            thread.join()
        done.set()
        for thread in asking:
            thread.join()
        self.assertEqual(failed, [])
        self.assertLessEqual(sum(size for size, _ in store._all().values()), 12_000)

    def test_a_question_reads_no_more_than_its_share_of_keys(self):
        many = [a_face(f'light.l{index}') for index in range(face_store.MOST_KEYS + 5)]
        self.assertEqual(self.store.keep(GLASS, many), len(many))
        self.assertEqual(len(self.store.look(GLASS, [face['key'] for face in many])), face_store.MOST_KEYS)


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class TheAppsTwoRoutes(unittest.IsolatedAsyncioTestCase):
    async def test_one_browser_hands_a_picture_in_and_the_next_gets_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'screens.json').write_text(json.dumps({'version': 1, 'screens': {}}))
            manager = Manager(fake_ha(), Path(tmp) / 'screens.json')
            async with TestClient(TestServer(create_app(manager, True))) as client:
                csrf = {'X-Screen-CSRF': (await (await client.get('/api/inventory?light=1')).json())['csrf']}
                # Nothing yet.
                answer = await (await client.post('/api/faces/look', json={'glass': GLASS}, headers=csrf)).json()
                self.assertEqual(answer, {'have': []})
                # Two pictures of 150 KB each: past the app's limit for one request, read in parts.
                large = a_png() + b'\x00' * 150_000
                kept = await client.post('/api/faces/keep', json={'glass': GLASS, 'faces': [a_face('light.a', large), a_face('light.b', large), a_face('camera.door')]}, headers=csrf)
                self.assertEqual((kept.status, await kept.json()), (200, {'kept': 2}))
                answer = await (await client.post('/api/faces/look', json={'glass': GLASS}, headers=csrf)).json()
                self.assertEqual(sorted(answer['have']), sorted(face_store.name(key_of(entity)) for entity in ('light.a', 'light.b')))
                answer = await (await client.post('/api/faces/look', json={'glass': GLASS, 'keys': [key_of('light.a'), key_of('camera.door')]}, headers=csrf)).json()
                self.assertEqual([face['key'] for face in answer['faces']], [key_of('light.a')])
                self.assertEqual(base64.b64decode(answer['faces'][0]['png']), large)
                # In the app's data, beside its other files.
                self.assertTrue((Path(tmp) / 'faces' / face_store.name(GLASS) / face_store.name(key_of('light.a'))).is_file())

    async def test_refuses_what_is_not_a_question_or_too_much(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'screens.json').write_text(json.dumps({'version': 1, 'screens': {}}))
            manager = Manager(fake_ha(), Path(tmp) / 'screens.json')
            async with TestClient(TestServer(create_app(manager, True))) as client:
                csrf = {'X-Screen-CSRF': (await (await client.get('/api/inventory?light=1')).json())['csrf']}
                self.assertEqual((await client.post('/api/faces/look', json={'glass': GLASS})).status, 403)
                self.assertEqual((await client.post('/api/faces/look', json={'glass': ''}, headers=csrf)).status, 400)
                self.assertEqual((await client.post('/api/faces/look', json={'glass': GLASS, 'keys': 'all'}, headers=csrf)).status, 400)
                self.assertEqual((await client.post('/api/faces/keep', json={'glass': GLASS, 'faces': 'x'}, headers=csrf)).status, 400)
                huge = await client.post('/api/faces/keep', data=b'{"glass": "' + b'x' * (face_store.MOST_REQUEST + 10) + b'"}', headers=csrf)
                self.assertEqual(huge.status, 413)


if __name__ == '__main__':
    unittest.main()
