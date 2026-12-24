"""The icons a screen shows large (docs/ICONS.md, "The large size"): what its pages, their cards and the firmware itself
need, what travels into a build, and that the firmware never draws one it was not given."""
import re
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
sys.path.insert(0, str(ROOT / 'tests'))

import large_icons  # noqa: E402
import screen_icons  # noqa: E402
import tile_icons  # noqa: E402
import yaml  # noqa: E402
from build_queue import Build  # noqa: E402
import test_screen_icons  # noqa: E402
from test_screen_icons import EXTRA, FOUR_MB, INBOX  # noqa: E402

FIRMWARE = ROOT / 'components/smart_display'


def button(icon, large=True):
    return {'entity': 'screen.button', 'options': {'icon': icon, 'button': {'tap': {'local': 'home'}, **({'icon_size': 'l'} if large else {})}}}


def tile(entity, **options):
    return {'entity': entity, 'options': options}


class WantedTest(unittest.TestCase):
    def wanted(self, *tiles, states=None, registry=None):
        return large_icons.wanted(list(tiles), states or {}, registry or {})

    def test_a_button_brings_its_icon(self):
        self.assertEqual(large_icons.asked([button('television'), button('lamp', large=False)]), ['television'])
        self.assertEqual(self.wanted(button('television'), button('television')), ['television'])

    def test_a_small_tile_brings_nothing(self):
        self.assertEqual(self.wanted(tile('light.a', icon='lamp'), tile('sensor.b')), [])

    def test_a_larger_tile_brings_its_icon_and_the_keys_of_its_type(self):
        self.assertEqual(self.wanted(tile('light.a', icon='lamp', size='full')), ['lamp'])
        self.assertLessEqual({'arrow-up', 'arrow-down', 'stop'}, set(self.wanted(tile('cover.a', size='square'))))
        # A thermostat's rail has one face for all its modes, so they come together.
        self.assertLessEqual({'fire', 'snowflake', 'thermostat-auto', 'sun-snowflake-variant', 'water-percent'}, set(self.wanted(tile('climate.a', size='wide'))))

    def test_home_assistants_own_icon_counts(self):
        states = {'sensor.a': {'state': '1', 'attributes': {'icon': 'mdi:washing-machine'}}}
        self.assertEqual(self.wanted(tile('sensor.a', size='tall'), states=states), ['washing-machine'])

    def test_the_card_behind_a_small_tile_counts(self):
        # The round key of a lock's card is large whatever the tile's size, in every state of the lock.
        self.assertLessEqual({'lock', 'lock-open-variant', 'lock-clock', 'lock-alert'}, set(self.wanted(tile('lock.door'))))
        self.assertIn('stop', self.wanted(tile('script.a')))
        self.assertIn('lamp', self.wanted(tile('scene.a', icon='lamp')))
        # A player's library, where an album has no cover.
        self.assertLessEqual({'album', 'playlist-music', 'podcast', 'folder'}, set(self.wanted(tile('media_player.a'))))

    def test_every_state_of_an_icon_that_changes(self):
        icons = {'entity_component': {'lock': {'_': {'default': 'mdi:lock', 'state': {'unlocked': 'mdi:lock-open-variant'}}}}}
        self.assertEqual(tile_icons.ha_default_icons('lock.a', {}, None, icons), ['lock', 'lock-open-variant'])

    def test_what_the_font_always_has_is_never_named_twice(self):
        self.assertFalse(set(self.wanted(tile('fan.a', size='full'), button('sofa'))) & set(tile_icons.BIG_GLYPHS))

    def test_what_a_person_asked_for_comes_first_and_there_is_an_end(self):
        names = [name for name in tile_icons.GLYPHS if name not in tile_icons.BIG_GLYPHS]
        tiles = [tile('light.a', icon=name, size='full') for name in names] + [button('television')]
        self.assertEqual(self.wanted(*tiles)[0], 'television')
        self.assertEqual(len(self.wanted(*tiles)), large_icons.MOST)

    def test_the_tables_name_icons_there_are(self):
        named = {name for table in (large_icons.ON_CARD, large_icons.KEYS) for names in table.values() for name in names}
        self.assertLessEqual(named, set(tile_icons.GLYPHS))


class BuildTest(unittest.TestCase):
    """In a screen's plugins file and its record."""

    def setUp(self):
        test_screen_icons.ScreenIconsTest.setUp(self)
        self.manager.tiles = [button('television')]

    def build(self, installed=True, by='update'):
        build = Build(1, by, 'x.yaml', None, INBOX)
        self.icons.before_build(build)
        build.installed = installed
        for end in build.ends:
            end(build)
        return build

    def test_every_build_brings_what_stands_on_the_pages(self):
        self.build()
        self.assertEqual(self.icons.record(INBOX)['large_built'], ['television'])
        parsed = yaml.safe_load('\n'.join(self.icons.large_lines(INBOX)))
        self.assertEqual(parsed, {'substitutions': {'LARGE_ICONS': chr(int(tile_icons.GLYPHS['television'], 16))}})
        self.manager.tiles = []
        self.build()
        self.assertEqual(self.icons.large_lines(INBOX), [])

    def test_a_build_a_person_follows_is_of_the_screen_with_that_yaml(self):
        build = Build(1, 'install', 'x.yaml', None, attended=True)
        self.icons.before_build(build)
        build.installed = True
        for end in build.ends:
            end(build)
        self.assertEqual(self.icons.record(INBOX)['large_built'], ['television'])
        new = Build(2, 'install', 'new.yaml', None, attended=True)
        self.icons.before_build(new)
        self.assertEqual(new.ends, [])

    def test_a_failed_build_keeps_what_the_screen_has(self):
        self.build()
        self.manager.tiles = [button('lamp')]
        self.build(installed=False)
        self.assertEqual(self.icons.record(INBOX)['large_written'], ['television'])
        self.assertEqual(self.icons.large_waiting(INBOX), ['lamp'])

    def test_a_board_with_4mb_takes_none(self):
        self.assertEqual(self.icons.large_wanted(FOUR_MB), [])

    def test_a_silent_home_assistant_takes_nothing_away(self):
        self.build()
        self.manager.tiles, self.manager.ha.states = [], {}
        self.assertEqual(self.icons.large_wanted(INBOX), ['television'])

    def test_an_icon_of_its_own_only_once_the_build_brings_it(self):
        self.manager.tiles = [button(EXTRA[0])]
        self.assertEqual(self.icons.large_wanted(INBOX), [])
        self.assertEqual(self.icons.large_wanted(INBOX, [EXTRA[0]]), [EXTRA[0]])

    def test_what_waits_is_said_only_where_it_is_known(self):
        # A firmware from before it had them all large.
        self.assertIsNone(self.icons.large_on_screen(INBOX))
        self.assertEqual(self.icons.large_waiting(INBOX), [])
        # A new screen says what it is, before this app built it.
        self.manager.page_senders = {INBOX: SimpleNamespace(features=(screen_icons.LARGE_FEATURE,))}
        self.assertEqual(self.icons.large_waiting(INBOX), ['television'])
        self.build()
        self.assertEqual(self.icons.large_waiting(INBOX), [])


class FirmwareTest(unittest.TestCase):
    def test_the_font_is_asked_for_through_one_door(self):
        # large_icon_face says whether the font has the icon. Anything else that takes the font has to be named here with
        # the reason it can never draw a box.
        allowed = {'icon_centre_lvgl.h',    # large_icon_face
                   'fonts_lvgl.h',          # its declaration
                   'meter_view.cpp',        # meter_card::ring_at asks each face for the glyph (Measure::has)
                   'weather_view.cpp', 'weather_card_lvgl.h'}   # the weather alone, held below
        users = {path.name for path in FIRMWARE.iterdir() if path.suffix in ('.h', '.cpp') and 'big_icon_font' in path.read_text()}
        self.assertEqual(users, allowed)

    def test_the_weather_is_always_there(self):
        source = (FIRMWARE / 'tile_words_lvgl.h').read_text() + (FIRMWARE / 'weather_chart.h').read_text().split('two_tone')[0]
        big = {tile_icons.GLYPHS[name] for name in tile_icons.BIG_GLYPHS}
        drawn = {code for body in re.findall(r'inline const char \*(?:weather_icon|glyph)\(const std::string &\w+\) \{(.*?)\n\}', source, re.S)
                 for code in re.findall(r'U000(F[0-9A-F]{4})', body)}
        self.assertGreater(len(drawn), 10)
        self.assertLessEqual(drawn, big)

    def test_what_no_page_shows_is_always_there(self):
        # A call and a camera's privacy screen come over any page.
        self.assertLessEqual({'phone', 'eye-off'}, set(tile_icons.BIG_GLYPHS))


if __name__ == '__main__':
    unittest.main()
