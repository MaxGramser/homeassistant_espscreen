"""The form LVGL asks for. 9.6 deprecated lv_obj_add_flag and its kin for a function per flag, and every call of the old
form is a warning in each file that reads its header: 6,135 of the 6,627 warnings of one build (issue 113 of
tessera-plugins), with the error that stopped it somewhere among them."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OLD = re.compile(r'\blv_obj_(?:add|clear|remove|has|set|update)_flag(?:_any)?\s*\(')
PLACES = [('components', ('.h', '.cpp', '.py')), ('packages', ('.yaml',)), ('tests/fixtures', ('.h', '.cpp')),
          ('tools/render', ('.h', '.cpp', '.py'))]


class LvglCalls(unittest.TestCase):
    def test_a_flag_has_its_own_function(self):
        found = []
        for folder, kinds in PLACES:
            files = [path for path in sorted((ROOT / folder).rglob('*')) if path.suffix in kinds]
            self.assertTrue(files, folder)
            for path in files:
                for number, line in enumerate(path.read_text().splitlines(), 1):
                    if OLD.search(line):
                        found.append(f'{path.relative_to(ROOT)}:{number}: {line.strip()[:100]}')
        self.assertEqual(found, [], 'use lv_obj_set_hidden(obj, true), lv_obj_is_hidden(obj) and so on; '
                                    'for a mark of your own lv_obj_set_user_flag(obj, number, on)')


if __name__ == '__main__':
    unittest.main()
