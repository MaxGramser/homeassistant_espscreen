"""Themes (docs/THEMES.md): one file that says how a screen looks. What holds the promise that a theme reaches everything:
the standard theme's file names every value the firmware has, and no card writes a corner or a card's line of its own."""
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
SMART = ROOT / 'components' / 'smart_display'
THEMES = ROOT / 'packages' / 'themes'
sys.path[:0] = [str(ROOT / 'tools'), str(SMART)]
import profiles  # noqa: E402
import theme_font  # noqa: E402
import theming  # noqa: E402

# The files that draw something round because of what it is, which stays round in every theme, and what that is.
ROUND = {
    'alarm_panel_lvgl.h': 'the ring that counts down and its disc',
    'capture_dot.h': 'the dot of a screen that listens or watches',
    'climate_card_lvgl.h': 'the dots of the dial',
    'cover_view.cpp': 'the thread of a blind and its ring',
    'lock_panel_lvgl.h': 'the ring round the lock and its key',
    'media_card_lvgl.h': 'the dot under shuffle and repeat',
    'meter_paint.h': 'the round start of a ring',
    'module_call.cpp': 'the rings of a call that comes in',
    'module_camera_controls.cpp': 'the pad a camera turns by',
    'module_clock_faces.cpp': 'dials',
    'module_clock_page.cpp': 'dots of a scale',
    'module_dock.h': 'the grab bar and the dots',
    'module_doorbell.cpp': 'the bell with its waves',
    'module_energy_flow.h': 'the dots that run along a line',
    'module_energy_history.cpp': 'dots of the chart and of its legend',
    'module_light_presets.h': 'a swatch of a light\'s colour',
    'module_scene_tiles.cpp': 'drops',
    'page_bar.h': 'the dots of the pages',
    'page_header.h': 'a dial',
    'remote_card_lvgl.h': 'the ring of a remote',
    'runtime_tiles.h': 'the glow under a swipe',
    'tile_tap_lvgl.h': 'the energy tile\'s circles',
    'tile_widgets_lvgl.h': 'a dot',
    'theme_drawings.h': 'the dots of a drawing',
    'travel_stripe_lvgl.h': 'a stripe that runs',
    'weather_chart.h': 'a dot of the chart',
    'theme_design.h': 'the word for it',
}


def block(path):
    return yaml.safe_load(path.read_text())['smart_display']['theme']


def code(path):
    return re.sub(r'//[^\n]*', '', path.read_text())


class StandardTheme(unittest.TestCase):
    def test_its_file_is_what_the_firmware_draws_by_itself(self):
        self.assertEqual(theming.defines(block(THEMES / 'standard/theme.yaml')), [])

    def test_its_file_names_every_value_there_is(self):
        own, theme = theming.standard(), block(THEMES / 'standard/theme.yaml')
        for part in ('colors', 'states', 'cards', 'keys', 'corners'):
            self.assertEqual(sorted(theme[part]), sorted(own[part]), f'packages/themes/standard/theme.yaml, {part}')
        self.assertEqual(sorted(theme['lines']), sorted(theming.LINES))
        self.assertEqual({name: forms[0] for name, forms in own['drawings'].items()}, theme['drawings'])
        self.assertEqual(sorted(theme['tiles']), sorted(own['tiles']))
        self.assertEqual(sorted(theme['parts']), sorted(own['parts']))
        self.assertEqual(set(theme) - {'colors', 'states', 'cards', 'keys', 'corners', 'lines', 'parts', 'tiles', 'drawings'}, set(theming.PERCENTS))

    def test_the_defaults_of_the_lines_are_the_headers(self):
        text = (SMART / 'theme_design.h').read_text()
        self.assertEqual({name.lower(): int(n) for name, n in re.findall(r'#define THEME_LINE_(\w+) (\d+)', text)}, theming.LINES)


class EveryTheme(unittest.TestCase):
    def test_it_reads_and_its_letters_fit(self):
        """A theme names values that exist, and beside its font the font's own measures; the font has every letter."""
        standard = profiles.substitutions_of(THEMES / 'standard/theme.yaml')
        for path in sorted(THEMES.glob('*/theme.yaml')):
            with self.subTest(theme=path.parent.name):
                theming.read((yaml.safe_load(path.read_text()).get('smart_display') or {}).get('theme') or {})
                values = {**standard, **profiles.substitutions_of(path)}
                digits = values['THEME_FONT'] or values['THEME_FONT_DIGITS']
                strong = values['THEME_FONT'] or values['THEME_FONT_STRONG']
                where = {'${FONT_DIR}': ROOT / 'fonts', '${THEME_DIR}': path.parent}
                digits, strong = (Path(re.sub(r'^\$\{\w+\}', lambda found: str(where[found[0]]), font)) for font in (digits, strong))
                for font in (digits, strong):
                    self.assertTrue(font.is_file(), f'{path.parent.name}: {font} is not there')
                measured = {**theme_font.measures(strong),
                            **{k: v for k, v in theme_font.measures(digits).items()
                               if k in ('THEME_DIGIT_H', 'THEME_HOURS_W', 'THEME_TIME_W')}}
                for name, value in measured.items():
                    self.assertAlmostEqual(float(values[name]), value, delta=0.006, msg=f'{path.parent.name} {name}: tools/theme_font.py says')
                self.assertEqual(theme_font.lacking(strong), [], f'{path.parent.name}: letters {strong.name} lacks')

    def test_a_mistake_is_said_in_words(self):
        for theme, words in (({'colors': {'pag': '#000000'}}, 'did you mean page'),
                             ({'colors': {'page': 'red'}}, 'expected a colour'),
                             ({'colors': {False: '#000000'}}, 'in quotes'),
                             ({'corners': {'card': 'square'}}, 'whole number'),
                             ({'drawings': {'slider': 'dotted'}}, 'none of bar'),
                             ({'drawings': {'slider': 'own'}}, 'own_drawings'),
                             ({'parts': {'disc': {'ground': 'stat'}}}, 'did you mean state'),
                             ({'parts': {'name': {'ground': 'none'}}}, 'there is no value "ground"'),
                             ({'parts': {'key': {'ink': 'state 120%'}}}, '100'),
                             ({'tiles': {'small': 'icon name'}}, 'always says its name and its value'),
                             ({'tiles': {'small': 'name name value'}}, 'twice'),
                             ({'tiles': {'small': 'title / value'}}, 'none of icon, name, value'),
                             ({'shadow': 1}, 'there is no part')):
            with self.assertRaises(theming.ThemeError) as raised:
                theming.read(theme)
            self.assertIn(words, str(raised.exception))


class Cards(unittest.TestCase):
    def test_no_card_writes_a_corner_of_its_own(self):
        """A corner is theme::corner(Shape, what the standard has there); only what is round by nature says so itself."""
        sizes = re.compile(r'(?:set_style_radius\(|LV_STYLE_RADIUS,|\bradius\s*=)(?:(?!;|theme::corner|Shape::).)*?'
                           r'(?:ui::(?:px|mm)\(|,\s*[1-9]\d*\s*,)')
        round_users = set()
        for path in sorted([*SMART.glob('*.h'), *SMART.glob('*.cpp')]):
            for line in code(path).splitlines():
                if 'LV_RADIUS_CIRCLE' in line and 'theme::corner(' not in line:
                    round_users.add(path.name)
                if 'LV_PART_SCROLLBAR' in line or 'radius=dial/2' in line or 'corner(theme::Shape' in line:
                    continue
                # What is as round as it is high, handed to a painter; a dot is round by nature.
                self.assertNotRegex(line, r'(?:p\.box|p\.framed|key_obj|vacuum_command)\(.*[,:?] ?(?!dot)[a-z_.]+ ?/ ?2\)+;',
                                    f'{path.name}: ask theme::corner(theme::Shape::..., own)')
                self.assertIsNone(sizes.search(line), f'{path.name}: {line.strip()[:160]}\nask theme::corner(theme::Shape::..., own)')
        self.assertEqual(sorted(round_users - set(ROUND)), [], 'a new round thing: a shape of theme_design.h, or in ROUND with why it is round')
        self.assertEqual(sorted(set(ROUND) - round_users - {'theme_design.h'}), [], 'ROUND names a file with nothing round in it')

    def test_no_card_writes_the_width_of_its_line(self):
        for path in sorted([*SMART.glob('*.h'), *SMART.glob('*.cpp')]):
            found = re.findall(r'border_width\([^;]*?,\s*1\s*,[^;]*;|LV_STYLE_BORDER_WIDTH,\s*1\b[^;]*;', code(path))
            self.assertEqual(found, [], f'{path.name}: a card\'s line is theme::card_line()')

    @unittest.skipUnless(shutil.which('clang++') or shutil.which('g++'), 'no C++ compiler')
    def test_a_theme_reaches_the_code(self):
        theme = {'colors': {'page': '#010203 #040506', 'ink': '#AABBCC'}, 'corners': {'card': 0, 'key': 'round'},
                 'lines': {'card': 3, 'part': 1}, 'strokes': '50%',
                 'parts': {'disc': {'ground': 'none', 'line': 'state', 'width': 2}, 'value': {'ink': 'state', 'on': {'ink': 'accent'}},
                           'choice': {'on': {'ground': 'state 50%', 'ink': 'contrast'}}, 'tile': {'on': {'ground': '#FFFF00'}}},
                 'tiles': {'small': 'name > icon // value++'}, 'drawings': {'slider': 'scale', 'button': 'flat'},
                 'states': {'amber': '#112233'}}
        source = '''
#define THEME_TEST
#include "components/smart_display/theme.h"
#include <cassert>
int main() {
  using namespace theme;
  TestLook::set(false, false); assert(hex(PAGE) == 0x010203 && hex(INK) == 0xAABBCC);
  TestLook::set(true, true); assert(hex(PAGE) == 0x040506 && hex(INK) == 0xAABBCC);
  assert(corner(Shape::card, 22) == 0 && corner(Shape::key, 8) == ROUND && corner(Shape::sheet, 18) == 18);
  assert(card_line() == 3 && shape_rim() == 1 && hairline() == 1 && stroke(4) == 2 && stroke(1) == 1);
  const Dress disc = icon_disc(0x00FF00, true, 38);
  assert(disc.rim == 2 && disc.opa == 0 && disc_shown());
  // Words in a state's colour: the colour itself where it reads, and as deep as it takes where it does not.
  for (const bool in_dark : {false, true}) {
    TestLook::set(in_dark, in_dark);
    for (const uint32_t c : {0xFFC107u, 0x4CAF50u, 0x3F51B5u, 0xF44336u, 0x112233u, 0xFFFFFFu, 0u}) assert(contrast(value_ink(c, false, 7, hex(CARD)), hex(CARD)) >= 3.0f);
  }
  // On a card in a colour of its own they read too, whatever the theme had in mind for its own card.
  for (const uint32_t ground : {0x17364Au, 0xD6EAF8u, 0x808080u, 0x000000u})
    for (const uint32_t c : {0xFFC107u, 0x3F51B5u, 0x17364Au}) assert(contrast(value_ink(c, false, 7, ground), ground) >= 3.0f);
  assert(readable(0xFFFFFF, 0) == 0xFFFFFF && readable(0xD8A83C, 0xEFEFE7) != 0xD8A83C && readable(0xD8A83C, 0x212021) == 0xD8A83C);
  assert(value_ink(0x00FF00, false, 7, hex(CARD)) == readable(foreground(0x00FF00), hex(CARD)) && value_ink(0x00FF00, true, 7, hex(CARD)) == hex(ACCENT) && name_ink(0x00FF00, false, 7, hex(CARD)) == 7 && bar_line() == 1);
  // A rule lies over the part's own look; what it does not name stays, and what stands on a new ground stays readable.
  const Dress own{0x808080, 0xFFFFFF, 255, 1, 0x123456};
  const Dress rest = dressed(Part::choice, When::rest, 0x00FF00, 0, own), on = dressed(Part::choice, When::on, 0x00FF00, 0x000000, own);
  assert(rest.ground == own.ground && rest.ink == own.ink && rest.rim == 1);
  assert(on.ground == mix(state(0x00FF00), 0x000000, 127) && contrast(on.ink, on.ground) > 4 && on.rim == 1);
  const Dress tile = dressed(Part::tile, When::on, 0x00FF00, 0, own);
  assert(tile.ground == 0xFFFF00 && contrast(tile.ink, tile.ground) >= 2.5f);
  const auto &a = arrangement(Form::small);
  assert(a.at[0].what == Place::NAME && a.at[1].right && a.at[2].apart && a.at[2].size == 9 && !arrangement(Form::tall).given());
  assert(DRAWINGS.slider == SliderForm::scale && DRAWINGS.dial == DialForm::arc);
  assert(!cap(NEUTRAL, false).sinks && ha::AMBER == 0x112233);
}
'''
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            (folder / 'esphome/core').mkdir(parents=True)
            (folder / 'esphome/core/defines.h').write_text('#pragma once\n' + theming.header(theme))
            (folder / 'main.cpp').write_text(source)
            built = subprocess.run([shutil.which('clang++') or 'g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(folder), '-I', str(ROOT),
                                    str(folder / 'main.cpp'), '-o', str(folder / 'main')], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stderr[:3000])
            ran = subprocess.run([str(folder / 'main')], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stderr)


if __name__ == '__main__':
    unittest.main()
