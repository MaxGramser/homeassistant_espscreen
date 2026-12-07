"""Every library a screen builds with is pinned (docs/RELEASING.md, "Libraries a screen builds with").

A screen keeps building from its release's packages for as long as it lives, so a version that moves by itself breaks
a build nobody changed: esp-dl 3.3.16 (2026-12-04) dropped a file esp-sr 2.5.5 includes, and every ESP32-P4 screen with
an echo canceller stopped building. Every IDF registry component our components add asks for one exact version, every
source the packages fetch is a commit or a release, and components/smart_display/idf_pins.py holds the libraries those
components take in with a range of their own. These tests keep all three.
"""
import ast
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PINS = ROOT / 'components/smart_display/idf_pins.py'
# One version: 1.8.2, or 1.3.0~1 (a registry revision of 1.3.0). Not ^1.8.0, ~3.3.12, >=0.8.0 or *.
EXACT = re.compile(r'\d+(\.\d+)*(~\d+)?')
COMMIT = re.compile(r'[0-9a-f]{40}')


def table():
    """CHILDREN and pins() of idf_pins.py, read without ESPHome."""
    tree = ast.parse(PINS.read_text())
    children = next(ast.literal_eval(node.value) for node in tree.body
                    if isinstance(node, ast.Assign) and node.targets[0].id == 'CHILDREN')
    function = next(node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name == 'pins')
    space = {'CHILDREN': children}
    exec(compile(ast.Module(body=[function], type_ignores=[]), str(PINS), 'exec'), space)
    return children, space['pins']


def sources():
    """Our components' Python, without the table itself (its rows are checked on their own)."""
    return [path for path in sorted((ROOT / 'components').rglob('*.py')) if path != PINS]


def our_refs():
    """(file, name, ref) of every registry component our components add, by a call or a (name, ref) row."""
    found = []
    for path in sources():
        text = path.read_text()
        for name, ref in re.findall(r'add_idf_component\(\s*name="([^"]+)",\s*ref="([^"]*)"', text):
            found.append((path.relative_to(ROOT), name, ref))
        for name, ref in re.findall(r'\("([a-z0-9_-]+/[A-Za-z0-9_.-]+)",\s*"([^"]*)"\)', text):
            found.append((path.relative_to(ROOT), name, ref))
    return found


class Pinned(unittest.TestCase):
    def test_our_components_ask_for_one_version(self):
        refs = our_refs()
        self.assertIn('espressif/esp-sr', {name for _, name, _ in refs}, 'the scan found none of our pins')
        loose = [f'{path}: {name} {ref!r}' for path, name, ref in refs if not EXACT.fullmatch(ref)]
        self.assertEqual(loose, [], 'a registry component with a range moves by itself: give it one version')

    def test_every_call_is_seen(self):
        # A call whose name or ref is not written out (the picture engine's loop over its table) is fine only when
        # the table it reads is one the scan above reads.
        for path in sources():
            for call in re.findall(r'add_idf_component\([^)]*\)', path.read_text()):
                if 'ref="' in call or call.endswith('(name=name, ref=ref)'):
                    continue
                self.fail(f'{path.relative_to(ROOT)}: {call} is not checked by this test')

    def test_the_table_is_exact(self):
        children, _ = table()
        for (parent, version), rows in children.items():
            self.assertRegex(version, f'^{EXACT.pattern}$', parent)
            for child, ref in rows.items():
                self.assertRegex(ref, f'^{EXACT.pattern}$', f'{parent} {version} -> {child}')

    def test_a_row_moves_with_our_pin(self):
        # A row of a parent we add ourselves is at the version we add: a pin moved without its row would leave the
        # new version's children to the newest that fits.
        children, _ = table()
        ours = {name: ref for _, name, ref in our_refs()}
        for parent, version in children:
            if parent in ours:
                self.assertEqual(ours[parent], version, f'{parent}: move its row in idf_pins.py with the pin')

    def test_a_child_comes_only_with_its_parent(self):
        _, pins = table()
        self.assertEqual(pins({}), {})
        self.assertEqual(pins({'lvgl/lvgl': '9.6.0'}), {})
        with_sr = pins({'espressif/esp-sr': '2.5.5', 'espressif/esp-dsp': '1.8.2'})
        self.assertEqual(with_sr['espressif/esp-dl'], '3.3.15')
        # Another version of the parent pins nothing from a row made for this one.
        self.assertEqual(pins({'espressif/esp-sr': '2.6.2'}), {})
        # A child something adds with a version of its own keeps it.
        self.assertNotIn('espressif/esp_new_jpeg', pins({'espressif/esp-sr': '2.5.5', 'espressif/esp_new_jpeg': '1.0.3'}))

    def test_packages_fetch_a_commit_or_a_release(self):
        loose = []
        for path in sorted((ROOT / 'packages').rglob('*.yaml')):
            for ref in re.findall(r'^\s+ref:\s*(\S+)', path.read_text(), re.M):
                ref = ref.strip('"\'')
                if not (COMMIT.fullmatch(ref) or EXACT.fullmatch(ref) or ref == '${GITHUB_REF}'):
                    loose.append(f'{path.relative_to(ROOT)}: ref {ref}')
        self.assertEqual(loose, [], 'a branch moves by itself: fetch a commit or a release')


if __name__ == '__main__':
    unittest.main()
