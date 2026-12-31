"""Every library a screen builds with is pinned (docs/RELEASING.md, "Libraries a screen builds with").

A screen keeps building from its release's packages for as long as it lives, so a version that moves by itself breaks
a build nobody changed: esp-dl 3.3.16 (2026-12-04) dropped a file esp-sr 2.5.5 includes, and every ESP32-P4 screen with
an echo canceller stopped building. Every IDF registry component our components add asks for one exact version, every
source the packages fetch is a commit or a release, and components/smart_display/idf_pins.py holds the libraries those
components take in with a range of their own. These tests keep all three, and what the app builds with around them:
its image at a digest, the Python packages it adds to that image and ESP-IDF's own Python packages each at one version,
and a screen that refuses to build with an ESPHome of another month than the app's.
"""
import ast
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PINS = ROOT / 'components/smart_display/idf_pins.py'
SERIES = ROOT / 'components/smart_display/esphome_series.py'
DOCKERFILE = ROOT / 'screen_manager/Dockerfile'
REQUIREMENTS = ROOT / 'screen_manager/requirements.txt'
IDF_PYTHON = ROOT / 'screen_manager/idf'
# A Python package at one version: aiortc==1.15.0.
ONE_VERSION = re.compile(r'[A-Za-z0-9][A-Za-z0-9_.-]*==[0-9][0-9A-Za-z.+!-]*')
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

    def test_the_camera_stack_comes_at_the_versions_it_was_built_with(self):
        # The plugin Screen camera adds esp_video 2.4.1, which takes its camera stack in with ranges. esp_h264 is the
        # plugin's own (one version with the video, an empty stand-in without it), so the row leaves it out.
        _, pins = table()
        camera = pins({'espressif/esp_video': '2.4.1'})
        self.assertEqual(camera['espressif/esp_cam_sensor'], '2.4.0')
        self.assertEqual(camera['espressif/esp_sccb_intf'], '1.0.0')
        self.assertNotIn('espressif/esp_h264', camera)
        self.assertEqual(pins({'espressif/esp_video': '2.6.0'}), {})

    def test_packages_fetch_a_commit_or_a_release(self):
        loose = []
        for path in sorted((ROOT / 'packages').rglob('*.yaml')):
            for ref in re.findall(r'^\s+ref:\s*(\S+)', path.read_text(), re.M):
                ref = ref.strip('"\'')
                if not (COMMIT.fullmatch(ref) or EXACT.fullmatch(ref) or ref == '${GITHUB_REF}'):
                    loose.append(f'{path.relative_to(ROOT)}: ref {ref}')
        self.assertEqual(loose, [], 'a branch moves by itself: fetch a commit or a release')



def series():
    """esphome_series.py, read without ESPHome."""
    space = {}
    exec(compile(SERIES.read_text(), str(SERIES), 'exec'), space)
    return space


class TheApp(unittest.TestCase):
    """What a screen is built with around the libraries: the app's image, its Python, ESP-IDF's Python, the ESPHome."""

    def test_the_image_is_one_image(self):
        # A tag can be pushed again; a digest is those bytes. Every Home Assistant builds the app's image itself.
        line = re.search(r'(?m)^FROM (\S+)', DOCKERFILE.read_text())[1]
        self.assertRegex(line, r'^ghcr\.io/esphome/esphome:\d+\.\d+\.\d+@sha256:[0-9a-f]{64}$')

    def test_the_apps_own_python_packages_are_each_one_version(self):
        lines = [line.strip() for line in REQUIREMENTS.read_text().splitlines() if line.strip() and not line.startswith('#')]
        self.assertIn('aiortc==1.15.0', lines)
        self.assertEqual([line for line in lines if not ONE_VERSION.fullmatch(line)], [],
                         'a package without one version moves at every build of the image')
        dockerfile = DOCKERFILE.read_text()
        # The only install is that list, under the image's own packages as constraints: nothing named beside it.
        installs = re.findall(r'pip install[^\n]*', dockerfile)
        self.assertEqual(installs, ['pip install --no-cache-dir -c /tmp/image-packages.txt -r /tmp/requirements.txt \\'])
        self.assertIn('COPY requirements.txt /tmp/requirements.txt', dockerfile)

    def test_esp_idfs_own_python_packages_are_each_one_version(self):
        files = sorted(IDF_PYTHON.glob('espidf.constraints.v*.txt'))
        self.assertTrue(files, 'screen_manager/idf/ holds the frozen list of ESP-IDF\'s Python packages')
        for path in files:
            lines = [line.strip() for line in path.read_text().splitlines() if line.strip() and not line.startswith('#')]
            self.assertEqual([line for line in lines if not ONE_VERSION.fullmatch(line)], [], path.name)
            names = {line.split('==')[0].lower() for line in lines}
            # ESPHome installs these two with --upgrade: under this list they stay where they are as well.
            self.assertTrue({'pip', 'setuptools', 'idf-component-manager', 'esptool'} <= names, path.name)

    def test_a_screen_builds_with_the_months_its_firmware_was_built_with(self):
        space = series()
        app = re.search(r'(?m)^FROM ghcr\.io/esphome/esphome:(\d+\.\d+)\.\d+', DOCKERFILE.read_text())[1]
        self.assertEqual(space['SERIES'], app, 'move esphome_series.SERIES with the FROM of screen_manager/Dockerfile')
        floor = re.search(r'(?m)^\s+min_version:\s*(\S+)', (ROOT / 'packages/core.yaml').read_text())[1]
        self.assertTrue(floor == app or floor.startswith(app + '.'), 'the packages\' min_version is of the same month')
        self.assertEqual(space['ACCEPTED'], (app, '2026.12'))
        fits = space['fits']
        self.assertTrue(fits('2026.11.1') and fits('2026.11.2') and fits('2026.11'))
        self.assertTrue(fits('2026.12.0') and fits('2026.12.2') and fits('2026.12.0b1') and fits('2026.12.0-dev'))
        for other in ('2026.10.2', '2027.1.0', '2027.1.0-dev', '2026.110.0', '2026.120.0', '2026.1.0', '2027.11.1'):
            self.assertFalse(fits(other), other)
        self.assertIn('2027.1.0', space['refusal']('2027.1.0'))
        # The editor's Settings, Builds names the later months beside the app's own.
        view = (ROOT / 'web/src/components/AppSettingsView.vue').read_text()
        later = re.findall(r'"([^"]+)"', re.search(r'const LATER_MONTHS = \[(.*?)\]', view)[1])
        self.assertEqual((app, *later), space['ACCEPTED'], 'AppSettingsView.vue says the months of esphome_series.ACCEPTED')
        # The check stands in the schema of the component every screen has.
        component = (ROOT / 'components/smart_display/__init__.py').read_text()
        self.assertRegex(component, r'CONFIG_SCHEMA = cv\.All\(cv\.Schema\(\{[\s\S]*?\}\), _esphome_of_the_app\)')


if __name__ == '__main__':
    unittest.main()
