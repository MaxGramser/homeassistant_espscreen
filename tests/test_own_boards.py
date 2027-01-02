"""A board of someone's own (docs/OWN_BOARDS.md): what a description and a board file may say (board_file.py), the board
kit in the app against this repository (tools/generate_board_kit.py), the shape worked out of it against boards.json, how
the app adds, keeps, renews and forgets one (own_boards.py) and builds a screen on it, and the helper package."""
import asyncio
import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager/app'), str(ROOT / 'tools')]
import board_file  # noqa: E402
import core  # noqa: E402
import own_boards  # noqa: E402
import prebuilt_variants  # noqa: E402
import profiles  # noqa: E402
from firmware import Firmware  # noqa: E402
from firmware.boards import offered  # noqa: E402
from plugins.github import NotThere  # noqa: E402

BOARD = (ROOT / 'packages/boards/guition-4848s040.yaml').read_text()
SCREEN = {'board': 'own-proto', 'name': 'kitchen', 'friendly_name': 'Kitchen', 'wifi_ssid': 'net', 'wifi_password': 'a password'}


def about(**changes):
    return yaml.safe_dump({'tessera_board': 1, 'id': 'proto', 'name': 'Proto', 'model': 'P-4', 'maker': 'Someone', 'version': '0.1',
                           'works': ['Picture'], 'does_not_work': [{'Sound': 'no speaker'}], 'not_tested': [], **changes})


def sendable(path):
    """A board file of Tessera's that someone could send as their own: not one with a line the app writes itself."""
    return not path.name.startswith('lab-') and '\n  CHIP_REVISION:' not in path.read_text()


def zipped(**files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w') as found:
        for name, text in files.items():
            found.writestr(name, text)
    return out.getvalue()


class TheTwoFiles(unittest.TestCase):
    def test_a_description_says_all_three_lists(self):
        found = board_file.description(about())
        self.assertEqual((found['key'], found['works'], found['does_not_work'], found['not_tested']),
                         ('own-proto', ['Picture'], ['Sound: no speaker'], []))
        for key in ('works', 'does_not_work', 'not_tested'):
            data = yaml.safe_load(about())
            del data[key]
            with self.subTest(key), self.assertRaisesRegex(board_file.BoardError, key):
                board_file.description(yaml.safe_dump(data))

    def test_a_wrong_description_says_where(self):
        for changes, word in (({'id': '../x'}, 'id'), ({'file': '../secrets.yaml'}, 'file'), ({'version': 'new'}, 'version'),
                              ({'colour': 'red'}, 'colour'), ({'tessera_board': 2}, 'tessera_board'),
                              ({'choices': {'BOARD_ID': ['guition']}}, 'choices'), ({'works': 'all'}, 'works')):
            with self.subTest(word), self.assertRaisesRegex(board_file.BoardError, word):
                board_file.description(about(**changes))

    def test_every_board_of_tessera_is_a_board_someone_could_send(self):
        for path in sorted((ROOT / 'packages/boards').glob('*.yaml')):
            if sendable(path):
                with self.subTest(path.name):
                    board_file.check(path.read_text())

    def test_a_board_may_choose_its_framework_version(self):
        # A chip newer than ESPHome's recommended ESP-IDF (the ESP32-S31 needs 6.1) names its release in the board file.
        before = """esp32:
  flash_size: 16MB
"""
        after = """esp32:
  flash_size: 16MB
  framework:
    version: "6.1.1"
"""
        text = BOARD.replace(before, after)
        self.assertNotEqual(text, BOARD)
        self.assertEqual(board_file.check(text)['esp32']['framework']['version'], '6.1.1')

    def test_what_reaches_past_the_screen_is_refused(self):
        for more, word in (('external_components:\n  - source: github://x/y\n', 'external_components'),
                           ('wifi:\n  ssid: x\n', 'wifi'), ('text_sensor:\n  - platform: template\n    name: !secret wifi_password\n', '!secret'),
                           ('script:\n  - id: x\n    then: !include other.yaml\n', '!include'),
                           ('esphome:\n  platformio_options: {}\n', 'platformio_options'), ('esphome:\n  includes: [x.h]\n', 'includes'),
                           ('interval:\n  - interval: 1s\n    then:\n      - lambda: |-\n          #include "/config/secrets.yaml"\n', 'lambda'),
                           ('interval:\n  - interval: 1s\n    then:\n      - lambda: |-\n          __asm__(".incbin \\"/config/x\\"");\n', 'lambda'),
                           ('media_player:\n  - platform: x\n    files: [{file: /config/x}]\n', 'file')):
            with self.subTest(more), self.assertRaisesRegex(board_file.BoardError, word):
                board_file.check(BOARD + '\n' + more)
        for old, new, word in (('../hardware/esp32s3-rgb.yaml', '../../secrets.yaml', 'hardware'),
                               ('  PANEL_W: "480"\n', '', 'PANEL_W'), ('  PANEL_W: "480"\n', '  PANEL_W: "480"\n  GITHUB_REF: "x"\n', 'GITHUB_REF')):
            with self.subTest(new), self.assertRaisesRegex(board_file.BoardError, word):
                board_file.check(BOARD.replace(old, new))

    def test_a_heading_the_tools_would_miss_is_said(self):
        for name in ('packages', 'substitutions', 'esp32'):
            for wrong in (f'{name}:   # a remark', f'{name} :', f'"{name}":', f'{name}: '):
                with self.subTest(wrong), self.assertRaisesRegex(board_file.BoardError, f'{name}: stands alone'):
                    board_file.check(BOARD.replace(f'\n{name}:\n', f'\n{wrong}\n'))
        with self.assertRaisesRegex(board_file.BoardError, 'esp32: stands alone'):
            board_file.check(BOARD.replace('\nesp32:\n  flash_size: 16MB\n', '\nesp32: {flash_size: 16MB}\n'))
        board_file.check(BOARD.replace('\n', '\r\n'))

    def test_a_screen_builds_the_same_parts_in_the_same_order(self):
        for path in sorted((ROOT / 'packages/boards').glob('*.yaml')):
            text = path.read_text()
            if path.name.startswith('lab-') or '\n  CHIP_REVISION:' in text:
                continue
            with self.subTest(path.name):
                written = board_file.read(board_file.for_screen(text, 'https://example.org/repo'), 'x')
                (package,) = written['packages'].values()
                asked = [f'packages/{part}' for part in board_file.parts(board_file.read(text, 'x')).values()]
                self.assertEqual(package['files'], [*asked, board_file.HOTSPOT])
                self.assertEqual(package['ref'], '${GITHUB_REF}')
                self.assertEqual({k for k in written}, {k for k in board_file.read(text, 'x')})


class TheKit(unittest.TestCase):
    def test_it_is_a_copy_of_this_repository(self):
        spec = importlib.util.spec_from_file_location('generate_board_kit', ROOT / 'tools/generate_board_kit.py')
        kit = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(kit)
        new, old = kit.wanted(), kit.there()
        self.assertEqual(sorted(str(p) for p in {*new, *old} if new.get(p) != old.get(p)), [], 'run tools/generate_board_kit.py')

    def test_the_shape_is_the_one_tessera_ships(self):
        """The same board file gives the same shape as in boards.json, worked out from the kit alone."""
        found = asyncio.run(own_boards.shape_of(about(), BOARD))
        shipped = core.SHAPES['guition']
        for key in ('width', 'height', 'dpi', 'look', 'fonts', 'spacing', 'orientations', 'camera', 'chip', 'max_tiles', 'max_pages', 'firmware'):
            self.assertEqual(found.get(key), shipped.get(key), key)
        self.assertEqual((found['board'], found['catalog']['status'], found['catalog']['recommended'], found['own']['maker']),
                         ('own-proto', 'experimental', False, 'Someone'))

    def test_every_board_of_tessera_works_out_from_the_kit_alone(self):
        """A file the sizes are read from and the kit lacks shows on some boards only: the Dock measures the icons from 4.2
        inches up, and without their font no board of that size could be added (issue 653)."""
        async def all_of_them():
            turn = asyncio.Semaphore(4)

            async def one(key, file):
                async with turn:
                    return key, await own_boards.shape_of(about(), file.read_text())
            return await asyncio.gather(*(one(*item) for item in profiles.BOARDS.items() if sendable(item[1])))
        for key, found in asyncio.run(all_of_them()):
            with self.subTest(key):
                self.assertEqual(found['orientations'], core.SHAPES[key]['orientations'])

    def test_what_does_not_work_out_is_said(self):
        for board, word in ((BOARD.replace('DISPLAY_DPI: "170"', 'DISPLAY_DPI: "abc"'), 'sizes'),
                            (BOARD.replace('../hardware/parts/gt911.yaml', '../hardware/parts/gt999.yaml'), 'gt999'),
                            (BOARD.replace('SCREEN_MAX_TILES: "128"', 'SCREEN_MAX_TILES: "9999"'), 'SCREEN_MAX_TILES')):
            with self.subTest(word), self.assertRaisesRegex(board_file.BoardError, word):
                asyncio.run(own_boards.shape_of(about(), board))


class InTheApp(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home = Path(home.name)
        (self.home / 'esphome').mkdir()
        self.github = {}
        self.boards = self.start()
        self.addCleanup(lambda: [core.SHAPES.pop(key) for key in list(core.SHAPES) if key.startswith('own-')])

    def start(self):
        self.firmware = Firmware(self.home / 'esphome', self.home / 'data')

        async def ask(url, text=False):
            if url not in self.github:
                raise NotThere('nothing there')
            return self.github[url]
        return own_boards.OwnBoards(self.home / 'data', self.home / 'esphome', self.firmware, ask)

    def folder(self, **changes):
        folder = self.home / own_boards.FOLDER / 'mine'
        folder.mkdir(parents=True, exist_ok=True)
        (folder / 'tessera-board.yaml').write_text(about(**changes))
        (folder / 'board.yaml').write_text(BOARD)

    def on_github(self, sha, **changes):
        api, raw = 'https://api.github.com/repos/maker/boards', f'https://raw.githubusercontent.com/maker/boards/{sha}/'
        self.github = {api: {'id': 1, 'default_branch': 'main', 'full_name': 'maker/boards'}, f'{api}/releases/latest': {'tag_name': 'v1'},
                       f'{api}/commits/v1': {'sha': sha}, raw + 'tessera-board.yaml': about(**changes), raw + 'board.yaml': BOARD}

    async def test_from_a_folder_to_a_screen_and_its_update(self):
        self.folder()
        self.assertEqual(self.boards.folders(), ['mine'])
        self.assertEqual((await self.boards.add({'folder': 'mine'}))['key'], 'own-proto')
        choice = offered()['own-proto']
        self.assertEqual((choice['own']['key'], choice['own']['maker'], choice['status'], choice['width']), ('own-proto', 'Someone', 'experimental', 480))
        self.assertNotIn('own-proto', core.BOARD_KEYS)
        self.assertNotIn('own-proto', prebuilt_variants.boards(core.SHAPES))   # GitHub makes no firmware ahead for it

        self.firmware.create(dict(SCREEN))
        text, beside = (self.home / 'esphome/kitchen.yaml').read_text(), self.home / 'esphome/kitchen.board.yaml'
        for line in ('files: [packages/own_board.yaml]', 'board: !include kitchen.board.yaml', 'BOARD_ID: "own-proto"', 'GITHUB_REF: '):
            self.assertIn(line, text)
        self.assertIn('packages/hardware/esp32s3-rgb.yaml', beside.read_text())
        self.assertEqual(list(self.firmware.profile_names()), ['kitchen.yaml'])
        self.assertEqual(self.firmware.profile_names()['kitchen.yaml']['package'], 'own-proto')
        self.assertFalse(self.boards.on_screen('own-proto', 'kitchen.yaml')['update'])
        with self.assertRaisesRegex(ValueError, 'kitchen'):
            self.boards.forget('own-proto')

        # The maker goes on: the screen keeps its board until someone updates it.
        self.folder(version='0.2')
        before = beside.read_text()
        self.assertTrue(await self.boards.refresh('own-proto'))
        self.assertEqual(beside.read_text(), before)
        state = self.boards.on_screen('own-proto', 'kitchen.yaml')
        self.assertEqual((state['version'], state['newest'], state['update']), ('0.1', '0.2', True))
        self.firmware.save_board('kitchen.yaml', 'own-proto')
        self.assertFalse(self.boards.on_screen('own-proto', 'kitchen.yaml')['update'])

        # It is there again after a restart, and gone with its screen.
        core.SHAPES.pop('own-proto')
        self.start()
        self.assertIn('own-proto', core.SHAPES)
        await self.firmware.delete_profile('kitchen.yaml')
        self.assertFalse(beside.exists())

    async def test_from_a_link_pinned_and_from_nobody_else(self):
        self.on_github('a' * 40)
        found = await self.boards.add({'url': 'https://github.com/maker/boards'})
        self.assertEqual((found['source'], found['ref'], found['link']), ('link', 'a' * 40, 'https://github.com/maker/boards'))
        self.on_github('b' * 40, version='0.2')
        self.assertTrue(await self.boards.refresh('own-proto', force=True))
        self.assertEqual(self.boards.view('own-proto')['ref'], 'b' * 40)
        self.folder()
        with self.assertRaisesRegex(ValueError, 'Proto'):
            await self.boards.add({'folder': 'mine'})
        self.boards.forget('own-proto')
        self.assertNotIn('own-proto', core.SHAPES)
        await self.boards.add({'folder': 'mine'})

    async def test_a_plugin_and_an_empty_place_say_so(self):
        self.on_github('a' * 40)
        del self.github[f'https://raw.githubusercontent.com/maker/boards/{"a" * 40}/tessera-board.yaml']
        with self.assertRaisesRegex(ValueError, 'No board'):
            await self.boards.add({'url': 'https://github.com/maker/boards'})
        self.github[f'https://raw.githubusercontent.com/maker/boards/{"a" * 40}/tessera-plugin.yaml'] = 'id: x'
        with self.assertRaisesRegex(ValueError, 'plugin'):
            await self.boards.add({'url': 'https://github.com/maker/boards'})
        with self.assertRaises(ValueError):
            await self.boards.add({'folder': '../esphome'})

    async def test_from_a_zip(self):
        found = await self.boards.add_zip(zipped(**{'proto/tessera-board.yaml': about(), 'proto/board.yaml': BOARD}))
        self.assertEqual((found['source'], found['link']), ('file', None))
        self.assertFalse(await self.boards.refresh('own-proto', force=True))
        for wrong in (b'no zip', zipped(**{'board.yaml': BOARD}), zipped(**{'a/tessera-board.yaml': about(), 'b/tessera-board.yaml': about()}),
                      zipped(**{'tessera-board.yaml': about()}),
                      zipped(**{'tessera-board.yaml': about(maker='Another'), 'board.yaml': BOARD})):
            with self.assertRaises(ValueError):
                await self.boards.add_zip(wrong)


    async def test_a_damaged_zip_is_said_and_leaves_nothing(self):
        """Damage in the packed text itself, with the list of files whole: it shows only when the file is unpacked."""
        for how in (zipfile.ZIP_DEFLATED, zipfile.ZIP_BZIP2, zipfile.ZIP_LZMA):
            out = io.BytesIO()
            with zipfile.ZipFile(out, 'w', how) as found:
                found.writestr('proto/tessera-board.yaml', about())
                found.writestr('proto/board.yaml', BOARD)
                until = found.start_dir
            whole = out.getvalue()
            for at in range(0, until - 30, 97):
                broken = whole[:at] + b'\xff' * 30 + whole[at + 30:]
                with self.subTest(how=how, at=at), self.assertRaises(ValueError):
                    await self.boards.add_zip(broken)
        self.assertEqual((self.boards.records, self.boards.data.exists()), ({}, False))

    async def test_yaml_that_cannot_be_read_is_said_from_every_place(self):
        for wrong in ('[' * 30000, 'tessera_board: 1\nversion: 2024-99-99\n'):
            self.folder()
            (self.home / own_boards.FOLDER / 'mine/tessera-board.yaml').write_text(wrong)
            self.on_github('a' * 40)
            self.github[f'https://raw.githubusercontent.com/maker/boards/{"a" * 40}/tessera-board.yaml'] = wrong
            for add in (lambda: self.boards.add({'folder': 'mine'}), lambda: self.boards.add({'url': 'https://github.com/maker/boards'}),
                        lambda: self.boards.add_zip(zipped(**{'tessera-board.yaml': wrong, 'board.yaml': BOARD}))):  # noqa: B023
                with self.subTest(wrong[:20]), self.assertRaisesRegex(ValueError, 'no valid YAML'):
                    await add()


class TheHelper(unittest.TestCase):
    def test_it_checks_its_own_board_wherever_it_is_unpacked(self):
        """What a maker does first: unpack it somewhere without this repository, and check the board in it."""
        body, name = own_boards.helper_zip('2026.11.1', 'main')
        self.assertEqual(name, 'tessera-board-helper.zip')
        with tempfile.TemporaryDirectory() as folder, zipfile.ZipFile(io.BytesIO(body)) as found:
            found.extractall(folder)
            root = Path(folder) / own_boards.HELPER
            for file in ('README.md', 'AGENTS.md', 'CLAUDE.md', '.claude/skills/bring-up-board/SKILL.md', 'my-board/tessera-board.yaml', 'probe/probe.yaml'):
                self.assertTrue((root / file).is_file(), file)
            self.assertNotIn('{{', (root / 'AGENTS.md').read_text())
            self.assertIn('2026.11.1', (root / 'AGENTS.md').read_text())
            run = [sys.executable, 'tools/own_board.py']
            tried = subprocess.run([*run, 'try', 'my-board', 'work/try'], cwd=root, capture_output=True, text=True)
            self.assertEqual(tried.returncode, 0, tried.stderr)
            self.assertIn('own_board.yaml', (root / 'work/try/test.yaml').read_text())
            packed = subprocess.run([*run, 'pack', 'my-board'], cwd=root, capture_output=True, text=True)
            self.assertEqual(packed.returncode, 0, packed.stderr)
            description, board = own_boards.from_zip((root / 'my-board-0.1.zip').read_bytes())
            self.assertEqual(board_file.description(description)['id'], 'my-board')
            board_file.check(board)


if __name__ == '__main__':
    unittest.main()
