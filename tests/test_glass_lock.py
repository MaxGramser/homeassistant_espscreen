"""The screen's lock (docs/LOCK.md), its wiring: that every way in asks it, that its code is said nowhere, and that its
SHA-256 is the real one. The rules are tests/test_glass_lock.cpp, a finger that tries to get past it on the firmware's own
drawing is web/wasm/test_lock.mjs, and the app's side is tests/test_screen_lock.py."""
import hashlib
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DISPLAY = ROOT / 'components/smart_display'
CORE = (ROOT / 'packages/core.yaml').read_text()
CAMERA = (ROOT / 'packages/features/camera.yaml').read_text()
ONE_BLOCK = 55


def source(name):
    return (DISPLAY / name).read_text()


def body(text, head):
    """What follows `head`, up to the brace that closes its block."""
    start = text.index('{', text.index(head))
    depth = 0
    for at in range(start, len(text)):
        depth += {'{': 1, '}': -1}.get(text[at], 0)
        if not depth:
            return text[start:at]
    raise AssertionError(head)


class TheHash(unittest.TestCase):
    def test_sha256_is_pythons_at_every_length(self):
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / 'lock'
            subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I.', 'tests/test_glass_lock.cpp', '-o', str(binary)], cwd=ROOT, check=True)
            lines = subprocess.run([str(binary), '2580'], capture_output=True, text=True, check=True).stdout.split()
        self.assertEqual(lines[1:], [hashlib.sha256(chr(ord('a') + n % 26).encode() * n).hexdigest() for n in range(ONE_BLOCK + 1)])


class EveryWayIn(unittest.TestCase):
    def test_the_screen_locks_with_its_standby_and_starts_locked(self):
        self.assertIn('glass.lock = []() { return lock_view::lock(); };', CORE)
        self.assertLess(CORE.index('lock_view::start();'), CORE.index('lock_view::tick(millis());'))
        self.assertLess(CORE.index('runtime_tiles::glass_owner_bind();'), CORE.index('lock_view::start();'))

    def test_what_changes_the_house_from_above_the_lock_asks_the_code(self):
        # A ring, an alert and the alarm lie over the lock. Each key of theirs that does something asks it first.
        door = body(source('module_doorbell.cpp'), 'void door_tapped')
        self.assertLess(door.index('code_first()) return'), door.index('say("door")'))
        alarm = source('alarm_panel_lvgl.h')
        self.assertLess(alarm.index('lock_view::code_first()) return;'), alarm.index('action(MODES[mode].service, t.entity);'))
        self.assertEqual(CORE.count('alert_life::the().only_tells() || !lock_view::code_first()'), 2)
        self.assertIn('!lock_view::code_first()', CAMERA)

    def test_a_key_of_the_board_and_a_swipe_turn_no_page_of_a_locked_screen(self):
        self.assertIn('if (lock_view::code_first()) return false;', body(source('touch_input_lvgl.h'), 'inline bool step_page'))
        self.assertIn('if (lock_view::screen_closed()) return "screen locked";', CORE)

    def test_home_assistant_opens_no_card_and_no_settings_past_it(self):
        self.assertIn('if (!lock_view::tile_closed(index)) hold_card(index);', source('tile_tap_lvgl.h'))
        self.assertIn('runtime_tiles::show_card(index);', CORE)
        self.assertNotIn('hold_card(index)', CORE)
        self.assertIn('if (lock_view::screen_closed()) { ESP_LOGW("settings"', CORE)

    def test_a_page_that_locks_is_never_drawn_ahead_or_kept(self):
        self.assertIn('lock_view::page_locks', source('prepared_pages_lvgl.h') + source('kept_pages.h') + source('turn_page_lvgl.h'))


class TheCodeIsNowhere(unittest.TestCase):
    def test_it_is_no_entity_and_no_service_of_home_assistants_call(self):
        # An action's data is kept by Home Assistant: the app calls this one over its own connection only.
        app = {path: path.read_text() for path in (ROOT / 'screen_manager/app').rglob('*.py') if 'board_kit' not in path.parts}
        users = {path.name for path, text in app.items() if 'set_lock_code' in text}
        self.assertLessEqual(users, {'screen_lock.py', 'locks.py', 'screens.py'})
        self.assertNotRegex(app[ROOT / 'screen_manager/app/manager/locks.py'], r'call_service|/services/')

    def test_no_line_of_the_log_carries_it(self):
        view = source('lock_view.cpp')
        for line in re.findall(r'ESP_LOG\w\((.*?)\);', view, flags=re.S):
            self.assertNotRegex(line, r'\bdigit\b|typed_|salt|hash', line)
        self.assertNotIn('ESP_LOG', source('glass_lock.h'))
        action = CORE[CORE.index('- action: set_lock_code'):CORE.index('- action: preview_busy')]
        self.assertNotIn('ESP_LOG', action)
        # Where a finger lands on the keypad is a digit too.
        for name in ('edge_swipe_lvgl.h',):
            self.assertIn('lock_view::code_asked()', source(name))
        self.assertIn('lock_view::code_asked()', (ROOT / 'packages/features/resistive-touch.yaml').read_text())

    def test_the_hello_says_only_that_there_is_one(self):
        self.assertIn('root["lock_code"] = lock_view::has_code() ? 1 : 0;', CORE)


if __name__ == '__main__':
    unittest.main()
