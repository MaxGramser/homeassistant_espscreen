"""Rules of the firmware's C++ that a compiler cannot hold (docs/ARCHITECTURE.md): what an entity is, is asked one way,
and a chip is named in the few files that are about it."""
import re
import unittest

from firmware_sources import ROOT

SOURCES = sorted(path for path in ROOT.iterdir() if path.suffix in ('.h', '.cpp'))
CODE = {path.name: re.sub(r'//.*', '', path.read_text()) for path in SOURCES}


class Rules(unittest.TestCase):
    def test_a_type_is_asked_by_its_domain(self):
        # Tile::domain(), or domain_of() for an entity id, is a number worked out once; the text of an id is compared
        # nowhere, so a type has one name in the code (Domain, written from catalogue/).
        text = re.compile(r'(?:rfind|find|starts_with)\("[a-z_]+\."(?:, ?0)?\)|compare\(0, ?\w+, ?"[a-z_]+\."')
        for name, code in CODE.items():
            self.assertEqual(text.findall(code), [], f'{name}: ask domain_of(entity) == Domain::...')

    def test_a_chip_is_named_where_it_is_about_the_chip(self):
        # What a board can do is asked of hw::caps(), and what it has room for of its memory: a chip's name says neither
        # to a card. module_scene_tiles.cpp counts the pixels of sky its processor works out in one step.
        named = [name for name, code in CODE.items() if 'USE_ESP32_VARIANT' in code]
        self.assertEqual(named, ['module_scene_tiles.cpp'], 'ask hw::caps() or the memory, or say here why it is the chip')


if __name__ == '__main__':
    unittest.main()
