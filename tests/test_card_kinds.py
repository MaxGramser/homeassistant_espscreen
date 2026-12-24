"""The register of cards (components/smart_display/card_kinds_lvgl.h): each kind of card a tile opens is one row there,
and what opens, paints and closes a card (detail_show_lvgl.h) knows none of them by name."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / 'components/smart_display'


def code(name):
    return re.sub(r'//[^\n]*', '', (ROOT / name).read_text())


class CardKinds(unittest.TestCase):
    def test_every_card_has_its_row(self):
        kinds = code('card_kinds_lvgl.h')
        cards = {name for path in ROOT.glob('*') if path.suffix in ('.h', '.cpp')
                 for name in re.findall(r'\bvoid (render_[a-z]+_detail)\(const CardPage &', code(path.name))}
        self.assertGreater(len(cards), 12)
        for card in cards:
            self.assertEqual(len(re.findall(rf'\b{card}\b', kinds)), 1, f'{card} has one row in CARD_KINDS')

    def test_a_card_that_opens_or_closes_is_known_by_its_row_alone(self):
        opening = code('detail_show_lvgl.h')
        self.assertNotIn('Domain::', opening, 'what a kind of card needs is a field of its row (card_kind.h)')
        self.assertNotRegex(opening, r'\brender_\w+_detail\b|_view::|(?<!overlay)_card::')

    def test_the_last_row_takes_any_tile(self):
        rows = re.findall(r'\{\.shows = (.*)', code('card_kinds_lvgl.h'))
        self.assertIn('return true;', rows[-1], 'a tile without a card of its own still says its name and state')
        self.assertFalse([row for row in rows[:-1] if 'return true;' in row])


if __name__ == '__main__':
    unittest.main()
