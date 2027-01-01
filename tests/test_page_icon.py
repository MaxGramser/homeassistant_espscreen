"""The icon the Dock shows for a page without one of its own (page_icon.py). The editor answers the same cases
(web/tests/page-icon.spec.ts), so what it shows is what the screen gets."""
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import page_icon  # noqa: E402
import tile_icons  # noqa: E402

CASES = json.loads((ROOT / 'tests/fixtures/page-icon.json').read_text())


def page_of(case):
    contents = {'entity': lambda name: {'kind': 'entity', 'entityId': name}, 'builtin': lambda name: {'kind': 'builtin', 'name': name},
                'navigation': lambda _: {'kind': 'navigation', 'target': {'kind': 'home'}}, 'plugin': lambda name: {'kind': 'plugin', 'plugin': name, 'tile': name}}
    return {'navigation': {'excludeFromPagination': False},
            'topbar': {'title': {'source': 'text', 'text': case['title']} if case['title'] else {'source': 'screen'}},
            'tiles': [{'content': contents[kind](name), 'placement': {'row': row, 'column': column, 'columns': columns, 'rows': rows}}
                      for kind, name, row, column, columns, rows in case['tiles']]}


class PageIcon(unittest.TestCase):
    def test_a_name(self):
        for name, icon in CASES['names']:
            with self.subTest(name=name):
                self.assertEqual(page_icon.of_name(name), icon)

    def test_a_page(self):
        for case in CASES['pages']:
            with self.subTest(case=case['name']):
                self.assertEqual(page_icon.automatic(page_of(case), case.get('home', False)), case['icon'])

    def test_every_icon_is_one_a_person_can_pick(self):
        # Those are the ones the icon fonts of every board carry (docs/ICONS.md).
        icons = {page_icon.HOME, page_icon.OTHER, *(icon for icon, _ in page_icon.NAMES), *page_icon.TILES.values()}
        self.assertEqual({icon for icon in icons if icon not in tile_icons.ICONS or not tile_icons.carried(icon)}, set())

    def test_no_word_is_out_of_reach(self):
        # A word that an earlier row's word always finds first gives an icon nobody ever sees.
        before = []
        for icon, words in page_icon.RULES['names']:
            self.assertEqual([word for word in words if any(other in word for other in before)], [], icon)
            before += words


if __name__ == '__main__':
    unittest.main()
