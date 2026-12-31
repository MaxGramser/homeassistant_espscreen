"""The boards other people keep up (docs/OWN_BOARDS.md, "On the Boards page"): the list the app reads and what it does
without one (community_boards.py), a screen on such a board and its updates (own_boards.py, updates.py), and what a maker
puts on GitHub (tools/own_board.py photo, share and listing)."""
import io
import json
import subprocess
import sys
import tempfile
import types
import unittest
from pathlib import Path

import yaml
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import community_boards  # noqa: E402
import core  # noqa: E402
import own_boards  # noqa: E402
from firmware import Firmware  # noqa: E402
from plugins.github import NotThere  # noqa: E402
from updates import Updater  # noqa: E402

BOARD = (ROOT / 'packages/boards/guition-4848s040.yaml').read_text()
SCREEN = {'board': 'own-proto', 'name': 'kitchen', 'friendly_name': 'Kitchen', 'wifi_ssid': 'net', 'wifi_password': 'a password'}
OLD, NEW = 'a' * 40, 'b' * 40


def about(**changes):
    return yaml.safe_dump({'tessera_board': 1, 'id': 'proto', 'name': 'Proto', 'model': 'P-4', 'maker': 'Someone', 'version': '0.1',
                           'works': ['Picture'], 'does_not_work': [], 'not_tested': ['Sound'], **changes})


def listed(sha=OLD, version='0.1', **changes):
    return {'id': 'proto', 'repo': 'https://github.com/maker/boards', 'path': 'proto', 'maintainer': 'maker', 'photo': 'photo.jpg',
            'release': {'version': version, 'sha': sha, 'date': '2026-12-31', 'tag': 'v1'}, 'chip': 'ESP32-S3', 'touch': 'GT911',
            'about': {'name': 'Proto', 'model': 'P-4', 'works': ['Picture'], 'does_not_work': [], 'not_tested': ['Sound']},
            'glass': {'width': 480, 'height': 480, 'columns': 2, 'rows': 3, 'inch': 4}, 'built': {'tessera': '0.4.138'},
            'changelog': f'## {version}\n- Better\n\n## 0.1\n- The first\n' if version != '0.1' else '## 0.1\n- The first\n', **changes}


def published(*boards, **more):
    return {'format': 1, 'boards': list(boards), **more}


def picture(kind='JPEG', size=(1200, 800), **more):
    out = io.BytesIO()
    Image.new('RGB', size, 'navy').save(out, kind, **more)
    return out.getvalue()


class Home(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home = Path(home.name)
        (self.home / 'esphome').mkdir()
        self.github, self.lists, self.pictures, self.asked = {}, {}, {}, []
        self.put(OLD)
        self.start()
        self.addCleanup(lambda: [core.SHAPES.pop(key) for key in list(core.SHAPES) if key.startswith('own-')])

    def put(self, sha, **changes):
        raw = f'https://raw.githubusercontent.com/maker/boards/{sha}/proto/'
        self.github |= {raw + 'tessera-board.yaml': about(**changes), raw + 'board.yaml': BOARD}

    def start(self):
        async def ask(url, text=False):
            if url not in self.github:
                raise NotThere('nothing there')
            return self.github[url]

        async def read(url, kept, limit):
            self.asked.append(url)
            found = self.lists.get(url.split('/')[-2])
            if found is not None:
                kept['etag'] = 'x'
            return found

        async def fetch(url, limit):
            return self.pictures.get(url)
        self.firmware = Firmware(self.home / 'esphome', self.home / 'data')
        self.list = community_boards.CommunityBoards(self.home / 'data', read, fetch)
        self.boards = own_boards.OwnBoards(self.home / 'data', self.home / 'esphome', self.firmware, ask, self.list)


class TheList(Home):
    async def test_it_is_read_and_stays_without_the_internet(self):
        self.lists['main'] = published(listed())
        await self.list.refresh()
        (board,) = self.list.view(set())
        self.assertEqual((board['id'], board['key'], board['maintainer'], board['added']), ('proto', 'own-proto', 'maker', False))
        self.assertEqual(board['link'], f'https://github.com/maker/boards/tree/{OLD}/proto')
        self.lists.clear()
        self.start()
        await self.list.refresh()
        self.assertEqual([b['id'] for b in self.list.view({'own-proto'})], ['proto'])

    async def test_a_broken_list_changes_nothing_and_a_broken_board_only_itself(self):
        self.lists['main'] = published(listed())
        await self.list.refresh()
        for wrong in ([], {'format': 2, 'boards': []}, {'format': 1}, 'x'):
            self.lists['main'] = wrong
            await self.list.refresh(force=True)
            self.assertEqual(list(self.list.boards), ['proto'])
        self.lists['main'] = published(listed(), listed(id='../x'), listed(id='other', repo='https://example.org/x'), {'id': 'third'}, None,
                                       listed(id='fourth', path='../../x'), listed(id='fifth', photo='../x.jpg'))
        await self.list.refresh(force=True)
        self.assertEqual(list(self.list.boards), ['proto'])

    async def test_the_dev_app_reads_dev_and_main_while_dev_has_none(self):
        self.lists['main'] = published(listed())
        channel, core.release._CHANNEL = core.release._CHANNEL, 'dev'
        self.addCleanup(setattr, core.release, '_CHANNEL', channel)
        await self.list.refresh()
        self.assertEqual([url.split('/')[-2] for url in self.asked], ['dev', 'main'])
        self.assertEqual(list(self.list.boards), ['proto'])

    async def test_a_photo_is_kept_and_only_a_picture_is_shown(self):
        self.lists['main'] = published(listed())
        await self.list.refresh()
        url = f'https://raw.githubusercontent.com/maker/boards/{OLD}/proto/photo.jpg'
        self.pictures[url] = b'<svg/>'
        self.assertIsNone(await self.list.photo('proto'))
        self.pictures[url] = picture()
        self.assertEqual((await self.list.photo('proto'))[1], 'image/jpeg')
        self.pictures.clear()
        self.assertIsNotNone(await self.list.photo('proto'))
        self.assertIsNone(await self.list.photo('nothing'))


class OnAScreen(Home):
    async def screen(self):
        self.lists['main'] = published(listed())
        await self.list.refresh()
        added = await self.boards.add({'community': 'proto'})
        self.assertEqual((added['source'], added['ref'], added['maintainer']), ('index', OLD, 'maker'))
        self.firmware.create(dict(SCREEN))

    async def test_a_newer_release_waits_for_its_owner_and_says_what_changed(self):
        await self.screen()
        beside = self.home / 'esphome/kitchen.board.yaml'
        before = beside.read_text()
        self.put(NEW, version='0.2')
        self.lists['main'] = published(listed(NEW, '0.2'))
        self.assertTrue(await self.boards.refresh('own-proto', force=True))
        state = self.boards.on_screen('own-proto', 'kitchen.yaml')
        self.assertEqual((state['version'], state['newest'], state['update'], state['held']), ('0.1', '0.2', True, None))
        self.assertEqual(state['changes'], [{'version': '0.2', 'text': '- Better'}])
        self.assertEqual(beside.read_text(), before)

    async def test_without_a_list_a_screen_keeps_its_board(self):
        await self.screen()
        for found in (None, [], published()):
            self.lists['main'] = found
            self.assertFalse(await self.boards.refresh('own-proto', force=True))
            self.assertFalse(self.boards.on_screen('own-proto', 'kitchen.yaml')['update'])
        core.SHAPES.pop('own-proto')
        self.start()
        self.assertIn('own-proto', core.SHAPES)

    async def test_another_place_under_the_same_id_is_no_update(self):
        await self.screen()
        self.lists['main'] = published(listed(NEW, '0.2', repo='https://github.com/another/boards'))
        self.assertFalse(await self.boards.refresh('own-proto', force=True))
        with self.assertRaisesRegex(ValueError, 'Proto'):
            self.github |= {url.replace('maker/boards', 'another/boards').replace(OLD, NEW): text for url, text in self.github.items()}
            await self.boards.add({'community': 'proto'})

    async def test_a_screen_waits_while_the_new_tessera_does_not_build_for_it(self):
        await self.screen()
        manager = types.SimpleNamespace(firmware=self.firmware, own_boards=self.boards)
        held = lambda updating=False: Updater.held(types.SimpleNamespace(manager=manager), 'kitchen.yaml', self.firmware.profile_names(), updating)
        self.addCleanup(core.release.set_version, core.release.app_version())
        self.lists['main'] = published(listed(waits={'tessera': '0.4.139'}))
        await self.list.refresh(force=True)
        core.release.set_version('0.4.138')
        self.assertIsNone(held())
        core.release.set_version('0.4.139')
        self.assertIn('maker', held())
        self.lists['main'] = published(listed(built={'tessera': '0.4.139'}))
        await self.list.refresh(force=True)
        self.assertIsNone(held())
        # Mended in a newer release: the new Tessera is known to build with that one only, so they go together.
        self.put(NEW, version='0.2')
        self.lists['main'] = published(listed(NEW, '0.2', since={'tessera': '0.4.139'}))
        self.assertTrue(await self.boards.refresh('own-proto', force=True))
        self.assertIn('0.2', held())
        self.assertIsNone(held(updating=True))
        self.firmware.save_board('kitchen.yaml', 'own-proto')
        self.assertIsNone(held())

    async def test_a_stopped_release_is_neither_offered_nor_built(self):
        await self.screen()
        self.lists['main'] = published(listed(), blocked=[{'board': 'proto', 'sha': OLD, 'reason': 'It heats up.'}])
        await self.list.refresh(force=True)
        self.assertEqual(self.list.view(set()), [])
        self.assertIn('It heats up.', self.boards.held('own-proto', 'kitchen.yaml'))
        with self.assertRaisesRegex(ValueError, 'It heats up'):
            await self.boards.add({'community': 'proto'})


class TheMaker(unittest.TestCase):
    def setUp(self):
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home = Path(home.name)
        self.board = self.home / 'my-board'
        self.board.mkdir()
        (self.board / 'tessera-board.yaml').write_text(about())
        (self.board / 'board.yaml').write_text(BOARD)
        (self.board / 'CHANGELOG.md').write_text('# Changes\n\n## 0.1\n- The first\n')
        (self.board / 'photo.jpg').write_bytes(picture())

    def run_tool(self, *args):
        found = subprocess.run([sys.executable, str(ROOT / 'tools/own_board.py'), *map(str, args)], capture_output=True, text=True)
        return found.returncode, found.stdout, found.stderr.strip().splitlines()[-1:] or ['']

    def test_what_it_shares_is_a_board_everyone_may_find(self):
        code, _, said = self.run_tool('share', self.board, self.home / 'out', '--github', 'maker')
        self.assertEqual(code, 0, said)
        repository = self.home / 'out/tessera-board-proto'
        self.assertEqual(sorted(path.name for path in repository.iterdir()),
                         ['CHANGELOG.md', 'README.md', 'board.yaml', 'photo.jpg', 'tessera-board.yaml'])
        self.assertEqual(yaml.safe_load((self.home / 'out/boards/proto.yaml').read_text()),
                         {'repo': 'https://github.com/maker/tessera-board-proto', 'path': '.', 'maintainer': 'maker'})
        code, out, said = self.run_tool('listing', repository)
        self.assertEqual(code, 0, said)
        self.assertEqual((json.loads(out)['photo'], json.loads(out)['shape']['own']['id']), ('photo.jpg', 'proto'))

    def test_what_is_missing_is_said(self):
        for file, body, word in (('photo.jpg', None, 'one photo'), ('photo.jpg', b'x', 'no picture'), ('photo.jpg', picture('PNG'), 'PNG inside'),
                                 ('photo.jpg', picture(size=(800, 1200)), 'lies down'), ('CHANGELOG.md', None, 'CHANGELOG'),
                                 ('CHANGELOG.md', b'## 0.0\n- x\n', '## 0.1'), ('CHANGELOG.md', b'## 0.1\n', 'nothing under'),
                                 ('tessera-board.yaml', about(works=[]).encode(), 'works is empty'),
                                 ('tessera-board.yaml', about(name='Brand').encode(), 'name is still')):
            path = self.board / file
            before = path.read_bytes()
            path.unlink() if body is None else path.write_bytes(body)
            code, _, (said,) = self.run_tool('listing', self.board)
            with self.subTest(word):
                self.assertEqual(code, 1)
                self.assertIn(word, said)
            path.write_bytes(before)

    def test_a_photo_loses_where_it_was_taken(self):
        where = Image.Exif()
        where.get_ifd(0x8825)[2] = (52.0, 22.0, 0.0)
        where[0x0112] = 6   # held upright
        taken = self.home / 'IMG_1.jpg'
        taken.write_bytes(picture(size=(900, 1600), exif=where))
        (self.board / 'photo.jpg').write_bytes(taken.read_bytes())
        self.assertEqual(self.run_tool('listing', self.board)[0], 1)
        code, _, said = self.run_tool('photo', self.board, taken)
        self.assertEqual(code, 0, said)
        with Image.open(self.board / 'photo.jpg') as clean:
            self.assertEqual((clean.size, dict(clean.getexif())), ((1600, 900), {}))
        self.assertEqual(self.run_tool('listing', self.board)[0], 0)


if __name__ == '__main__':
    unittest.main()
