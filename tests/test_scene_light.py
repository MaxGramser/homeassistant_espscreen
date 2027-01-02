"""The light a scene gives its tile (screen_manager/app/scene_light.py, docs/SCENES.md): which colours the app finds in a
scene's own config, which it puts together, which tiles get them and when it reads them again. What the screen makes of
them is tests/test_scene_colours.cpp, which this file runs."""
import asyncio
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import catalogue  # noqa: E402
import scene_light  # noqa: E402
from home_assistant.actions import Actions  # noqa: E402
from home_assistant.events import Events  # noqa: E402
from manager.tile_message import TileMessage  # noqa: E402
from manager.tiles import Tiles  # noqa: E402


def scene(*lamps):
    return {'entities': {f'light.{n}': {'state': 'on', **lamp} for n, lamp in enumerate(lamps)}}


class Colours(unittest.TestCase):
    def test_every_way_home_assistant_writes_a_colour(self):
        for lamp, expected in (({'rgb_color': [255, 100, 31]}, (255, 100, 31)), ({'hs_color': [120, 50]}, (128, 255, 128)),
                               ({'xy_color': [0.35, 0.35]}, (255, 243, 222)), ({'color_temp_kelvin': 2700}, (255, 167, 87)),
                               ({'color_temp': 370}, (255, 167, 87)), ({}, scene_light.LAMPLIGHT), ({'rgb_color': None, 'hs_color': 'red'}, scene_light.LAMPLIGHT)):
            with self.subTest(lamp=lamp):
                for got, wanted in zip(scene_light.colour(lamp), expected):
                    self.assertAlmostEqual(got, wanted, delta=6)

    def test_a_pure_colour_is_softened_and_a_dim_one_shines(self):
        self.assertEqual(scene_light.colour({'rgb_color': [255, 0, 0]}), (255, 31, 31))
        self.assertEqual(max(scene_light.colour({'rgb_color': [0, 0, 60]})), 255)

    def test_only_lamps_that_are_on_count(self):
        config = {'entities': {'light.on': {'state': 'on', 'rgb_color': [255, 90, 60]}, 'light.off': {'state': 'off', 'rgb_color': [0, 0, 255]},
                               'switch.tv': {'state': 'on'}, 'light.bare': 'on', 'light.yaml': True, 'light.gone': None}}
        self.assertEqual(len(scene_light.lamps(config)), 3)
        for nothing in (None, {}, {'entities': []}, {'entities': {'light.a': 'off', 'media_player.b': 'on'}}):
            self.assertIsNone(scene_light.light(nothing))

    def test_lamps_alike_are_one_colour_and_five_are_kept(self):
        warm = [{'color_temp_kelvin': 2700 + n, 'brightness': 200} for n in range(10)]
        found = scene_light.light(scene(*warm, {'rgb_color': [90, 0, 255], 'brightness': 255}))
        self.assertEqual(len(found['c']), 4)
        self.assertGreater(found['c'][1], found['c'][3])   # ten lamps before one
        many = scene_light.light(scene(*({'hs_color': [hue, 88]} for hue in range(0, 360, 45))))
        self.assertEqual(len(many['c']), 2 * scene_light.MOST)
        self.assertEqual(many['l'], 100)

    def test_a_dim_scene_gives_less_light(self):
        dim, bright = (scene_light.light(scene({'brightness': b}))['l'] for b in (20, 250))
        self.assertLess(dim, 30)
        self.assertGreater(bright, 95)

    def test_it_is_small_on_its_way(self):
        import json
        found = scene_light.light(scene(*({'hs_color': [hue, 88]} for hue in range(0, 360, 45))))
        self.assertLess(len(json.dumps(found, separators=(',', ':'))), 90)
        for colour, weight in zip(found['c'][::2], found['c'][1::2]):
            self.assertRegex(colour, '^[0-9A-F]{6}$')
            self.assertGreater(weight, 0)


class Home(Events, Actions):
    """Home Assistant as far as a scene's tile asks it: its states and its scenes' configs."""
    def __init__(self):
        self.states = {'scene.sunset': {'state': '2027-01-01T18:00:00+00:00', 'attributes': {'id': '1700'}},
                       'scene.hue': {'state': 'unknown', 'attributes': {}}, 'light.a': {'state': 'on', 'attributes': {}}}
        self.scene_configs, self.asked, self.told = {}, [], []
        self.config = scene({'rgb_color': [255, 90, 20]})

    async def saved_config(self, kind, key):
        self.asked.append((kind, key))
        return self.config

    def touched(self, entity):
        self.told.append(entity)


class Manager(Tiles):
    def __init__(self, ha):
        self.ha = ha


class ReadAgain(unittest.TestCase):
    def setUp(self):
        self.ha = Home()
        self.manager = Manager(self.ha)

    def light(self, entity):
        return asyncio.run(self.manager.scene_light(entity))

    def test_a_scene_is_read_once_and_again_when_it_was_saved(self):
        first = self.light('scene.sunset')
        self.assertEqual(self.light('scene.sunset'), first)
        self.assertEqual(self.ha.asked, [('scene', '1700')])
        self.ha.config = scene({'rgb_color': [30, 60, 255]})
        self.ha.take_scenes(None, {})
        self.assertEqual(sorted(self.ha.told), ['scene.hue', 'scene.sunset'])
        self.assertNotEqual(self.light('scene.sunset'), first)

    def test_a_scene_of_an_integration_is_not_asked_for(self):
        self.assertIsNone(self.light('scene.hue'))
        self.assertEqual(self.ha.asked, [])

    def test_only_a_tile_that_shows_them_is_due(self):
        tile = lambda display: {'entity': 'scene.sunset', 'options': {'display': display}}
        self.assertFalse(self.manager.scene_due(tile('standard')))
        self.assertFalse(self.manager.scene_due({'entity': 'scene.sunset'}))
        self.assertTrue(self.manager.scene_due(tile('disc')))
        self.light('scene.sunset')
        self.assertFalse(self.manager.scene_due(tile('disc')))
        when, value = self.ha.scene_configs['scene.sunset'][:2]
        self.ha.scene_configs['scene.sunset'] = (when - scene_light.SECONDS - 1, value)
        self.assertTrue(self.manager.scene_due(tile('colours')))


class TheDisplays(unittest.TestCase):
    def test_both_are_a_scenes_and_standard_elsewhere(self):
        for display in scene_light.DISPLAYS:
            self.assertEqual(catalogue.drawn_display('scene', display, {scene_light.FEATURE}), display)
            self.assertEqual(catalogue.drawn_display('scene', display, set()), 'standard')

    def test_a_tile_that_was_there_keeps_its_look(self):
        # Without a display a tile is the standard one: only the editor's new tile says disc (web/src/model/layout.ts).
        self.assertEqual(catalogue.of_type('scene')['displays'][0]['key'], 'standard')


class ThePicture(unittest.TestCase):
    def test_it_reads_has_no_dark_and_no_seam(self):
        with tempfile.TemporaryDirectory() as folder:
            for name in ('scene_colours', 'ground_ink'):
                out = Path(folder) / name
                subprocess.run(['c++', '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror', str(ROOT / f'tests/test_{name}.cpp'), '-o', str(out)], check=True)
                subprocess.run([str(out)], check=True, stdout=subprocess.DEVNULL)


if __name__ == '__main__':
    unittest.main()
