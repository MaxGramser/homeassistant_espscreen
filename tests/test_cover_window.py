"""How a cover is drawn (docs/COVERS.md): a curtain of two halves, a roller shade, a blind with its slats, and so on.

- The choices live once, in catalogue/cover.yaml `drawn`: the firmware (cover_look.h) knows every word of them and every
  edge a kind closes from, the first one the one it does by itself; the cloths are colours theme.h has.
- What a tile does by itself is never stored, and no other tile has the choices.
- The module cover_window is on every board but the lite ones (4 MB), which draw a cover flat. The editor's preview is
  built with every module and stands in for every board, so it goes by the look: compact is the look of those boards.
"""
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import catalogue  # noqa: E402
import core  # noqa: E402
import page_layout  # noqa: E402

DRAWN = catalogue.of_type('cover')['drawn']
BOARDS = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
PAGE_KEYS = {'cover_kind': 'coverKind', 'closes': 'coverCloses', 'cover_look': 'coverLook', 'fabric': 'coverFabric'}


def layout(entity, **options):
    return {'title': '', 'tiles': [{'entity': entity, 'name': '', 'slot': 0, 'options': options}]}


class TheChoices(unittest.TestCase):
    def test_the_firmware_knows_every_choice_and_every_edge(self):
        """The catalogue's words and edges against cover_look.h itself, compiled."""
        sides = DRAWN['sides']
        asks = []
        for kind, edges in sides.items():
            for edge in (w for w in DRAWN['closes'] if w != 'auto'):
                asks.append(f'  printf("{kind} {edge} %d\\n", [] {{ Way w; return way_word("{edge}", w) && takes(kind(choice_of("{kind}", "", ""), ""), w); }}());')
            asks.append(f'  printf("{kind} auto %d\\n", [] {{ Way w; return way_word("{edges[0]}", w) && usual_way(kind(choice_of("{kind}", "", ""), "")) == w; }}());')
        for key, at in (('cover_kind', 0), ('closes', 1), ('cover_look', 2)):
            for word in (w for w in DRAWN[key] if w != 'auto'):
                said = ['""'] * 3
                said[at] = f'"{word}"'
                asks.append(f'  printf("word {word} %d\\n", !(choice_of({", ".join(said)}) == Choice{{}}));')
        source = '#include "components/smart_display/cover_look.h"\n#include <cstdio>\nusing namespace cover_look;\nint main() {\n' + '\n'.join(asks) + '\n}\n'
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'ask.cpp'
            path.write_text(source)
            subprocess.run(['c++', '-std=c++20', '-I', str(ROOT), str(path), '-o', str(path.with_suffix(''))], check=True, capture_output=True)
            said = subprocess.run([str(path.with_suffix(''))], check=True, capture_output=True, text=True).stdout.split('\n')
        for line in filter(None, said):
            kind, word, answer = line.split()
            expected = word in sides[kind] if kind != 'word' and word != 'auto' else True
            self.assertEqual(answer == '1', expected, line)

    def test_a_kind_is_one_the_list_has_and_names_its_edges(self):
        self.assertEqual(set(DRAWN['sides']), set(DRAWN['cover_kind']) - {'auto'})
        for key in PAGE_KEYS:
            self.assertEqual(DRAWN[key][0], 'auto')

    def test_a_cloth_is_a_colour_the_theme_has(self):
        theme = (ROOT / 'components/smart_display/theme.h').read_text()
        body = theme[theme.index('fabric('):]
        for name in DRAWN['fabric'][1:]:
            self.assertIn(f'"{name}"', theme, name)
        self.assertTrue(body)


class TheLayout(unittest.TestCase):
    def test_a_tile_keeps_what_it_chose_and_never_what_it_does_by_itself(self):
        kept = core.validate_layout(layout('cover.a', cover_kind='curtain', closes='left', cover_look='flat', fabric='blue'))
        options = kept['tiles'][0]['options']
        self.assertEqual({key: options.get(key) for key in PAGE_KEYS}, {'cover_kind': 'curtain', 'closes': 'left', 'cover_look': 'flat', 'fabric': 'blue'})
        plain = core.validate_layout(layout('cover.a', cover_kind='auto', closes='auto', cover_look='auto', fabric='auto'))
        self.assertFalse(set(PAGE_KEYS) & set(plain['tiles'][0].get('options', {})))

    def test_another_tile_or_another_word_is_refused(self):
        for entity, options in (('light.a', {'cover_look': 'flat'}), ('cover.a', {'cover_look': 'shiny'}), ('cover.a', {'fabric': '#ff0000'}), ('cover.a', {'closes': 7})):
            with self.assertRaises(ValueError, msg=str(options)):
                core.validate_layout(layout(entity, **options))

    def test_a_page_says_them_in_its_appearance(self):
        for option, key in PAGE_KEYS.items():
            self.assertIn(key, (ROOT / 'web/src/model/page-rules.json').read_text())
            self.assertEqual(page_layout.APPEARANCE.get(key), option)


class TheBoards(unittest.TestCase):
    def test_every_board_but_the_lite_ones_has_the_module(self):
        for key, shape in BOARDS.items():
            if not isinstance(shape, dict) or 'modules' not in shape:
                continue
            with self.subTest(board=key):
                self.assertEqual('cover_window' in shape['modules'], shape['tier'] != 'lite')

    def test_the_compact_look_is_the_look_of_the_lite_boards(self):
        """cover_view.cpp glass(): the preview has every module and goes by the look."""
        self.assertIn('g.pictures = ui::large();', (ROOT / 'components/smart_display/cover_view.cpp').read_text())
        for key, shape in BOARDS.items():
            if not isinstance(shape, dict) or 'modules' not in shape or shape.get('inks'):
                continue
            with self.subTest(board=key):
                # A lite board has no cover window and draws a flat cover, so it must be compact for the preview to
                # draw it flat too. A full board on compact glass (the Lanbon L8) has the module, and cover_view.cpp
                # goes by the look for its pictures (ui::large()) on the screen as in the preview, so the two match.
                if shape['tier'] == 'lite':
                    self.assertEqual(shape['look'], 'compact')
                if shape['look'] == 'standard':
                    self.assertEqual(shape['tier'], 'full')

    def test_no_colour_is_written_outside_the_theme(self):
        for name in ('cover_scene.h', 'cover_view_lvgl.h', 'cover_view.cpp', 'module_cover_window.cpp', 'module_cover_window.h', 'cover_look.h', 'cover_motion.h'):
            text = (ROOT / 'components/smart_display' / name).read_text()
            self.assertFalse(re.findall(r'lv_color_hex\(\s*0x|lv_color_make\(\s*\d', text), name)


if __name__ == '__main__':
    unittest.main()
