"""The network port of a board that has one (docs/ETHERNET.md).

When the screen takes the cable and when Wi-Fi is NetworkWay's, proven by tests/test_network_way.cpp; that an owner's own
Ethernet still builds is tests/test_overrides.py's. Here: that every board with a port is wired up as a whole, since a
part that is left out shows only on a screen with a cable in it."""
import json
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import profiles  # noqa: E402

SHAPES = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
# The pins an ESP32-P4's own network port cannot give up, which a key on the board may share (network_way.cpp).
PORT_PINS = {'35'}


def chain(board):
    return list(profiles.chain(profiles.BOARDS[board]))


WITH_PORT = [board for board in profiles.BOARDS if any(path.name == 'ethernet.yaml' for path in chain(board))]


class Ethernet(unittest.TestCase):
    def test_the_guition_7_has_its_port(self):
        self.assertLessEqual({'jc1060p470', 'jc1060p470v2'}, set(WITH_PORT))

    def test_the_app_knows_exactly_the_boards_with_a_port(self):
        self.assertEqual([board for board in profiles.BOARDS if SHAPES[board].get('ethernet')], WITH_PORT)

    def test_a_port_names_its_chip(self):
        for board in WITH_PORT:
            blocks = [block for path in chain(board)
                      for block in re.findall(r'(?m)^ethernet:\n((?:[ \t]+.*\n|\n)+)', path.read_text())]
            self.assertTrue(any(re.search(r'(?m)^  type: \w+', block) for block in blocks), f'{board}: which chip is it?')

    def test_a_key_on_a_pin_of_the_port_gives_way_to_it(self):
        for board in WITH_PORT:
            values, names = profiles.board_values(board), [path.name for path in chain(board)]
            pin = re.sub(r'\D', '', values.get('STANDBY_KEY_PIN', ''))
            if pin in PORT_PINS:
                self.assertIn('ethernet-key.yaml', names, board)
                self.assertNotIn('standby-key.yaml', names, board)

    def test_the_yellow_guition_has_no_port(self):
        # BOARD_VARIANT picks the file; the yellow board's schematic has no network chip, so its key is a plain one.
        files = ROOT / 'packages/hardware/guition-jc1060p470-board'
        self.assertEqual({path.stem for path in files.glob('*.yaml')}, {'black', 'yellow'})
        text = (files / 'yellow.yaml').read_text()
        self.assertIn('standby-key.yaml', text)
        self.assertNotIn('ethernet', text.split('packages:')[1])

    def test_the_key_is_the_same_entity_with_and_without_a_port(self):
        # An automation at home hangs on it, and an override may `!remove` it (GitHub #497).
        for name in ('standby-key.yaml', 'ethernet-key.yaml'):
            text = (ROOT / 'packages/features' / name).read_text()
            self.assertIn('id: board_button', text, name)
            self.assertIn('name: "Button"', text, name)


if __name__ == '__main__':
    unittest.main()
