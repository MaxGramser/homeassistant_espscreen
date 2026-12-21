"""A theme as a plugin (docs/PLUGINS.md, "A theme"): the folder of a theme of this repository, with a manifest beside it and
nothing changed, goes on a screen through the app's own code. And what the app draws itself in a theme's colours."""
import asyncio
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tests'), str(ROOT / 'screen_manager/app'), str(ROOT / 'tools')]
import i18n  # noqa: E402
import map_card  # noqa: E402
import plugin_manifest as pm  # noqa: E402
import plugin_theme  # noqa: E402
import plugins as plugin_service  # noqa: E402
import theme_pictures  # noqa: E402
import theming  # noqa: E402
import vacuum_map  # noqa: E402
from build_logs import BuildLogs  # noqa: E402
from build_queue import BuildQueue  # noqa: E402
from firmware import Firmware  # noqa: E402

THEMES = ROOT / 'packages/themes'
MANIFEST = {'version': '1.0.0', 'api': '0.35', 'icon': 'palette', 'maintainer': 'someone', 'license': 'MIT', 'theme': 'theme.yaml'}
TEXTS = '{"app": {"name": "%s", "summary": "Another look."}}'


def as_plugin(theme, folder):
    """The folder of a theme as a plugin somebody works on."""
    shutil.copytree(THEMES / theme, folder)
    (folder / 'tessera-plugin.yaml').write_text(yaml.safe_dump({'id': folder.name, **MANIFEST}))
    (folder / 'translations').mkdir()
    (folder / 'translations/en.json').write_text(TEXTS % folder.name.capitalize())
    return folder


class House(unittest.IsolatedAsyncioTestCase):
    """An ESPHome folder with one screen, the plugins somebody makes beside it, and the app over both."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.config = self.root / 'esphome'
        self.config.mkdir()
        (self.config / 'hall.yaml').write_text('esphome:\n  name: hall\npackages:\n  display:\n    url: x\napi:\n')
        for theme in ('paper', 'synth'):
            as_plugin(theme, self.root / 'tessera-plugins' / f'look_{theme}')
        house = self

        class Work(Firmware):
            task = None
            job = None

            def start(self, data):
                async def build():
                    self.job = {'state': 'success'}
                self.task = asyncio.get_running_loop().create_task(build())

        class Manager:
            firmware = Work(house.config, house.root / 'data')
            ha = type('HA', (), {'changed': asyncio.Event(), 'dirty': set()})()
            updates = type('U', (), {'resolve': lambda self, screen: (screen['id'] + '.yaml', '10.0.0.1')})()
            page_senders = {}

            def __init__(self):
                self.build_queue, self.build_logs = BuildQueue(self), BuildLogs(house.root / 'data')

            def screen(self, inbox):
                return {'id': inbox, 'node': inbox, 'board': 'guition'}

            def notify(self):
                pass
        self.service = plugin_service.Plugins(Manager(), self.root / 'data', self.config)

    async def put_on(self, *plugins):
        await self.service.apply('hall', {'add': [{'id': plugin, 'source': 'folder', 'consent': True} for plugin in plugins]})
        await self.service.manager.build_queue.idle()
        return yaml.load((self.config / 'hall.plugins.yaml').read_text(), Included)

    async def test_the_folder_of_a_theme_is_a_plugin(self):
        self.assertEqual((self.service.folder_errors, sorted(self.service.folders)), ({}, ['look_paper', 'look_synth']))
        written = await self.put_on('look_paper')
        self.assertEqual(written, {'substitutions': {'THEME_DIR': '../tessera-plugins/look_paper'},
                                   'packages': {'plugin_look_paper': '../tessera-plugins/look_paper/theme.yaml'}})
        self.assertIn('!include hall.plugins.yaml', (self.config / 'hall.yaml').read_text())
        # Every file it names is there from where the screen's configuration is.
        theme = (self.config / written['packages']['plugin_look_paper']).read_text()
        for name in {*re.findall(r'\$\{THEME_DIR\}/([\w./-]+)', theme)}:
            self.assertTrue((self.config / written['substitutions']['THEME_DIR'] / name).is_file(), name)
        self.assertIn('drawings.h', theme)

    async def test_the_store_says_which_theme_brings_code(self):
        # Paper draws its slider itself, in C++ that runs on the screen; Synth only says how things look.
        self.assertTrue(self.service.folders['look_paper'].look.draws)
        self.assertFalse(self.service.folders['look_synth'].look.draws)

    async def test_one_theme_at_a_time(self):
        with self.assertRaisesRegex(ValueError, 'Look_paper'):
            await self.put_on('look_paper', 'look_synth')
        await self.put_on('look_paper')
        written = await self.put_on('look_synth')
        self.assertEqual(list(written['packages']), ['plugin_look_synth'], 'another theme takes the place of the first')

    async def test_the_editor_gets_the_theme_of_the_screen(self):
        self.assertIsNone(self.service.theme_of('hall'))
        await self.put_on('look_synth')
        view = self.service.theme_of('hall')
        self.assertEqual(view['colors']['PAGE'], [0xEFEFE7, 0x212021])
        self.assertTrue(view['letters'])
        self.assertEqual(self.service.folders['look_synth'].look.fonts['digits'], 'fonts/TesseraLine-Digits.ttf')
        # Another colour is another theme to the preview, so nothing old stays on it.
        file = self.root / 'tessera-plugins/look_synth/theme.yaml'
        file.write_text(file.read_text().replace('#EFEFE7', '#EEEEE0'))
        self.service.scan_folders()
        self.assertNotEqual(self.service.theme_of('hall')['key'], view['key'])

    async def test_a_theme_that_does_not_fit_is_said_before_the_build(self):
        firmware = self.service.manager.firmware
        with mock.patch.object(plugin_theme.theme_letters, 'growth', lambda *_: 4 * 1024), \
                mock.patch.object(firmware, 'image_room', lambda *_: {'size': 1_990_000, 'slot': 2_031_616}):
            await self.put_on('look_paper')   # 40 KB in the 40.6 there are
        with mock.patch.object(plugin_theme.theme_letters, 'growth', lambda board, said, _: (54 if 'Line' in str(said) else 4) * 1024), \
                mock.patch.object(firmware, 'image_room', lambda *_: {'size': 2_000_000, 'slot': 2_031_616}):
            # The other theme's letters go when this one comes: 50 KB more, where 30.9 are left.
            with self.assertRaisesRegex(ValueError, '20 KB'):
                await self.put_on('look_synth')
        self.assertEqual(self.service.theme_entry('hall').id, 'look_paper')

    async def test_a_theme_carries_nothing_else_along(self):
        file = self.root / 'tessera-plugins/look_paper/theme.yaml'
        good = file.read_text()
        for more, words in (('wifi:\n  ssid: x\n', 'wifi'), ('esphome:\n  includes: [x.h]\n', 'esphome')):
            file.write_text(good + '\n' + more)
            self.service.scan_folders()
            self.assertIn(words, self.service.folder_errors['look_paper'])
        for own, words in (('"${THEME_DIR}/../../secrets.h"', 'own_drawings'), ('"https://example.org/drawings.h"', 'own_drawings')):
            file.write_text(good.replace('"${THEME_DIR}/drawings.h"', own))
            self.service.scan_folders()
            self.assertIn(words, self.service.folder_errors['look_paper'])

    def test_a_release_is_pinned_to_its_commit(self):
        raw = {'id': 'look_paper', **MANIFEST}
        entry = plugin_service.Entry(raw, {'en': {'app': {'name': 'Paper', 'summary': 'x'}}}, {}, 'index', 'community',
                                     repo='https://github.com/someone/looks', path='paper', ref='a' * 40,
                                     theme=yaml.safe_load((THEMES / 'paper/theme.yaml').read_text()))
        folder, package = entry.look.package(False)
        self.assertEqual(folder, f'https://raw.githubusercontent.com/someone/looks/{"a" * 40}/paper')
        self.assertIn('      - path: paper/theme.yaml', package)
        self.assertTrue(any(f'ref: {"a" * 40}' in line for line in package))

    def test_a_theme_does_nothing(self):
        texts = {'app': {'name': 'Paper', 'summary': 'x', 'tile': 'Tile'}}
        with self.assertRaises(pm.ManifestError) as raised:
            pm.check({'id': 'look', **MANIFEST, 'tiles': [{'id': 'next', 'name': 'tile', 'sizes': {'min': '1x1', 'max': '1x1'}, 'memory': 100}]}, texts)
        self.assertIn('tiles', str(raised.exception))
        with self.assertRaises(pm.ManifestError):
            pm.check({'id': 'look', **MANIFEST, 'api': '0.34'}, texts)
        self.assertEqual(pm.plugin_type(pm.check({'id': 'look', **MANIFEST}, texts)), 'themes')


class Included(yaml.SafeLoader):
    """A plugins file as a dict, an include as the path it names."""


Included.add_constructor('!include', lambda loader, node: loader.construct_scalar(node))


class PicturesOfTheApp(unittest.TestCase):
    """A map and a robot's plan in a theme's colours (theme_pictures.py)."""

    def inks(self, name):
        theme = theming.read(yaml.safe_load((THEMES / name / 'theme.yaml').read_text())['smart_display']['theme'])
        return theme_pictures.inks({'key': name, 'colors': {k.upper(): list(v) for k, v in theme['colors'].items()}, 'states': theme['states']})

    def test_they_name_every_colour_the_standard_does(self):
        for name in ('synth', 'paper'):
            inks = self.inks(name)
            for dark, streets, plan in ((False, map_card.LIGHT, vacuum_map.LIGHT), (True, map_card.DARK, vacuum_map.DARK)):
                self.assertEqual(sorted(inks.map_look(dark)), sorted(streets))
                mine = inks.plan_look(dark, inks.of('CARD', dark))
                self.assertEqual(sorted(mine), sorted(plan))
                self.assertEqual(len(mine['rooms']), len(plan['rooms']))
                self.assertEqual(len(set(mine['rooms'])), len(mine['rooms']), 'two rooms beside each other have two colours')

    def test_a_screen_without_a_theme_keeps_the_standard(self):
        self.assertIsNone(theme_pictures.inks(None))


if __name__ == '__main__':
    unittest.main()
