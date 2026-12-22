"""A function of the firmware fits on a screen and a half (docs/ARCHITECTURE.md, "What every card is built of"): a card is
a struct with what it knows, a plan that makes it fit, and a short function for each part that is drawn. One that grows
past this is two things under one name: give the second its own.
"""
import re
import unittest

from tests.firmware_sources import ROOT as COMPONENT

MOST = 100
STARTS = re.compile(r'^(?!namespace|struct|class|enum|using|extern|typedef)[A-Za-z_][\w:<>*&, ]*[ *&][\w:~]+\(.*[({,]$')


def functions():
    """Every function that starts at the left of a line of the component, with how many lines it takes."""
    for path in sorted(COMPONENT.iterdir()):
        if path.suffix not in ('.h', '.cpp'):
            continue
        name = start = None
        for at, line in enumerate(path.read_text().splitlines()):
            if start is None and STARTS.match(line) and '= {' not in line:
                name, start = line, at
            elif line.startswith('}'):
                if start is not None:
                    yield path.name, name, at - start + 1
                start = None
            elif start is not None and line and not line[0].isspace() and line.endswith(';'):
                start = None  # a declaration over more lines


class FunctionLength(unittest.TestCase):
    def test_the_reader_finds_them(self):
        found = {name.split('(')[0].split()[-1].lstrip('*&') for _, name, _ in functions()}
        self.assertLessEqual({'render_slot', 'show_detail', 'key', 'gives', 'card_key'}, found)
        self.assertGreater(len(found), 1500)

    def test_no_function_is_longer_than_a_reader_holds(self):
        long = [f'{lines} lines: {file} {name}' for file, name, lines in functions() if lines > MOST]
        self.assertEqual(long, [], f'more than {MOST} lines: split it by what it draws or decides')


if __name__ == '__main__':
    unittest.main()
