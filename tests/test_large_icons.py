"""The large icon font (docs/ICONS.md, "The large size"): the firmware never draws an icon from it that it does not have, as a
board with 4 MB of flash has only the domains' own there."""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))

import tile_icons  # noqa: E402

FIRMWARE = ROOT / 'components/smart_display'


class FirmwareTest(unittest.TestCase):
    def test_the_font_is_asked_for_through_one_door(self):
        # large_icon_face says whether the font has the icon. Anything else that takes the font has to be named here with
        # the reason it can never draw a box.
        allowed = {'icon_centre_lvgl.h',    # large_icon_face
                   'fonts_lvgl.h',          # its declaration
                   'meter_view.cpp',        # meter_card::ring_at asks each face for the glyph (Measure::has)
                   'plugin_host.cpp',       # Font::ICON_LARGE: ui::badge asks ui::covers first, a plugin's own label is told to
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


class FlashChoiceTest(unittest.TestCase):
    def test_a_board_with_two_sizes_of_flash_picks_its_icons_by_size(self):
        # GitHub #618: with every icon large the Waveshare 4.3 does not fit the update slot of its 8 MB version.
        sys.path.insert(0, str(ROOT / 'tools'))
        import profiles
        self.assertEqual(profiles.smallest_flash('waveshare43'), '8MB')
        self.assertEqual(profiles.smallest_flash('guition'), '')
        for board in profiles.BOARDS:
            sizes = (profiles.CATALOG[board].get('choices') or {}).get('FLASH_SIZE') or []
            text = profiles.BOARDS[board].read_text()
            if sizes:
                self.assertIn('large-icons-${FLASH_SIZE}.yaml', text, board)
            for size in sizes:
                self.assertTrue((ROOT / f'packages/features/large-icons-{size}.yaml').exists(), (board, size))


if __name__ == '__main__':
    unittest.main()
