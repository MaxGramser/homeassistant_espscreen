"""The app where it runs: one folder under the root of its image (screen_manager/Dockerfile, `COPY app /app`).

In a checkout the app's modules lie at screen_manager/app, three folders deep, so a module can climb to the repository
and find the fonts, the tools or the docs. In the image `/app/<module>.py` has `/app` above it and then the root:
`Path(__file__).parents[2]` does not exist there and raises as the module is imported, which is as the app starts. That
happened on 2026-11-28: a module named the repository's font that way at its top, every test passed (they all run in a
checkout), and a home Home Assistant on dev had no app until it was fixed.

These tests hold that no module of the app climbs past the image's root while it is imported.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / 'screen_manager' / 'app'


class TheAppInItsImage(unittest.TestCase):
    def test_the_image_puts_the_app_one_folder_under_its_root(self):
        dockerfile = (ROOT / 'screen_manager' / 'Dockerfile').read_text()
        self.assertRegex(dockerfile, r'(?m)^COPY app /app$', 'the tests below stand on this layout')
        self.assertIn('CMD ["python3", "/app/server.py"]', dockerfile)

    def test_no_module_climbs_past_the_root_as_it_is_imported(self):
        """`/app/x.py` has two parents, /app and the root. A line that runs at import (not inside a function or a
        class's method) may not index further up from the module's own file."""
        for path in sorted(APP.glob('*.py')):
            for number, line in enumerate(path.read_text().splitlines(), 1):
                if line[:1] in (' ', '\t', '#', ''):
                    continue  # inside a function, a class or a comment: not run at import
                for found in re.finditer(r'__file__[^#\n]*?\.parents\[(\d+)\]', line):
                    self.assertLess(int(found[1]), 2, f'{path.relative_to(ROOT)}:{number} climbs to parents[{found[1]}] of '
                                    'its own file at import: in the image that is above the root and the app does not '
                                    'start. Climb with .parent, which stops at the root, or inside the function that needs it')


if __name__ == '__main__':
    unittest.main()
