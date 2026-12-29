"""A plugin's tile that takes the page over (docs/PLUGINS.md "Takeover"): who may say so, what of it is kept, and that it
reaches the screen. How the bars choose their ink on a drawing is tests/test_bar_ink.cpp, which this file runs."""
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
for folder in ('tests', 'screen_manager/app'):
    sys.path.insert(0, str(ROOT / folder))
import plugin_manifest as pm  # noqa: E402
from core import PreviewFeatures  # noqa: E402
from core.option_rules import plugin_tile_options  # noqa: E402
from plugin_examples import ExampleApp  # noqa: E402
from test_plugins import ENGLISH, manifest  # noqa: E402


def sizes(api='0.38', **given):
    return pm.check(manifest(api=api, fetch=[], tiles=[{'id': 'next', 'name': 'tile', 'sizes': given, 'memory': 900}]), ENGLISH)['tiles'][0]


class WithoutPlugins(unittest.TestCase):
    def test_a_screen_without_a_plugin_has_all_the_core_calls(self):
        """A build without a plugin links the short half of plugin_host.cpp: what the core calls must stand there too."""
        core = ROOT / 'components/smart_display'
        files = [f for f in [*core.glob('*.h'), *core.glob('*.cpp'), ROOT / 'packages/core.yaml'] if f.stem != 'plugin_host']
        called = {name for f in files for line in f.read_text().splitlines()
                  for name in re.findall(r'plugin_host::(\w+)\(', line.split('//')[0])}
        short = (core / 'plugin_host.cpp').read_text().rpartition('\n#else\n')[2]
        self.assertIn('backdrop', called)
        called -= set(re.findall(r'^inline .*\(\*(\w+)\)\(', (core / 'plugin_host.h').read_text(), re.M))  # a pointer the YAML sets
        self.assertEqual(sorted(name for name in called if not re.search(rf'^\S.*\b{name}\(', short, re.M)), [])


class Manifest(unittest.TestCase):
    def test_only_a_tile_that_takes_the_whole_page_offers_it(self):
        self.assertTrue(sizes(full=True, takeover=True)['takeover'])
        self.assertTrue(sizes(min='1x1', max='2x2', full=True, takeover=True)['takeover'])
        self.assertFalse(sizes(full=True)['takeover'])
        with self.assertRaisesRegex(pm.ManifestError, 'full: true'):
            sizes(min='1x1', max='2x2', takeover=True)

    def test_it_asks_for_the_api_that_brought_it(self):
        with self.assertRaisesRegex(pm.ManifestError, '0.38'):
            sizes(api='0.37', full=True, takeover=True)


class Options(unittest.TestCase):
    def test_it_is_kept_on_the_whole_page_alone(self):
        self.assertEqual(plugin_tile_options({'size': 'full', 'takeover': False}), {'size': 'full', 'takeover': False})
        for options in ({'size': 'full', 'takeover': True}, {'size': '2x2', 'takeover': False}, {'takeover': False}):
            self.assertNotIn('takeover', plugin_tile_options(options))
        with self.assertRaises(ValueError):
            plugin_tile_options({'size': 'full', 'takeover': 'yes'})


class Message(unittest.IsolatedAsyncioTestCase):
    async def said(self, options, features=('takeover',), **given):
        """Whether the message a screen of these features gets tells the tile to take the page over."""
        kind = sizes(**{'min': '1x1', 'max': '2x2', 'full': True, 'takeover': True, **given})
        entry = type('Entry', (), {'id': 'bus', 'tile': lambda self, tile_id: kind, 'text': lambda self, key: 'Bus'})()
        tile = {'entity': 'plugin:bus.next', 'name': '', 'options': options}
        return (await ExampleApp(entry, {}, {}, None).tile_message(0, tile, features=features))['o'].get('takeover', False)

    async def test_the_whole_page_takes_the_page_over_by_itself(self):
        self.assertTrue(await self.said({'size': 'full'}))
        self.assertTrue(await self.said({'size': 'full'}, PreviewFeatures('sensecapd1')))

    async def test_not_switched_off_smaller_or_where_the_plugin_or_the_screen_cannot(self):
        self.assertFalse(await self.said({'size': 'full', 'takeover': False}))
        self.assertFalse(await self.said({'size': '2x2'}))
        self.assertFalse(await self.said({'size': 'full'}, takeover=False))
        self.assertFalse(await self.said({'size': 'full'}, features=None))
        self.assertFalse(await self.said({'size': 'full'}, PreviewFeatures('cyd')))


class Boards(unittest.TestCase):
    def test_every_board_but_the_4mb_ones_has_it(self):
        # boards.json is what the firmware works out (tests/test_modules.py).
        boards = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
        for name, board in boards.items():
            self.assertEqual('takeover' in board['modules'], board['tier'] == 'full', name)
            if 'takeover' in board['modules']:   # it trades the bars' looks as sections does
                self.assertIn('sections', board['modules'], name)


class Ink(unittest.TestCase):
    def test_the_bars_ink_on_any_drawing(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / 'bar_ink'
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(ROOT / 'tests/test_bar_ink.cpp'), '-o', str(out)], check=True)
            subprocess.run([str(out)], check=True, stdout=subprocess.DEVNULL)


if __name__ == '__main__':
    unittest.main()
