"""Who has the glass: the wiring (components/smart_display/glass_owner.h; docs/ARCHITECTURE.md, "Who has the glass").

The ranking and every order in which views come and go are tests/test_glass_owner.cpp, an alert's side is
tests/test_alert_life.cpp, and the whole of it on the real firmware is `tools/render/run.py guition --only owner`. What no
program can run is held here: that nothing fills the glass by itself without asking, and that each view that claims it
also gives it back and can be turned.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DISPLAY = ROOT / 'components' / 'smart_display'
OWNER = (DISPLAY / 'glass_owner.h').read_text()
CORE = (ROOT / 'packages' / 'core.yaml').read_text()
SOURCES = {path.name: path.read_text() for path in sorted([*DISPLAY.glob('*.h'), *DISPLAY.glob('*.cpp')])}
VIEWS = re.search(r'enum class View : uint8_t \{ ([^}]*) \}', OWNER)[1].split(', ')


def code(text):
    """Without its comments."""
    return re.sub(r'//[^\n]*', '', text)


class Wiring(unittest.TestCase):
    def test_every_view_claims_releases_and_turns(self):
        self.assertIn(f'constexpr int VIEWS = {len(VIEWS)};', OWNER)
        rest = '\n'.join(code(text) for name, text in SOURCES.items() if name not in ('glass_owner.h', 'glass_views_lvgl.h'))
        bound = set(re.findall(r'turns\(View::(\w+),', SOURCES['glass_views_lvgl.h']))
        # The full view claims and releases for whoever it is opened for (full_view_asked).
        full = {'CAMERA', 'DOORBELL', 'CALL'}
        self.assertTrue(all(f'return glass_owner::View::{view};' in rest for view in full))
        self.assertIn('glass_owner::the().release(view);', rest)
        for view in VIEWS:
            if view not in full:
                self.assertRegex(rest, rf'claim\(glass_owner::View::{view}\b', f'{view} claims the glass')
                self.assertRegex(rest, rf'release\(glass_owner::View::{view}\)', f'{view} gives it back')
            if view != 'ALARM':
                self.assertIn(view, bound, f'{view} hides and shows when the owner says so')
        self.assertNotIn('ALARM', bound, 'nothing goes before the alarm, so it is never turned')

    def test_nothing_else_fills_the_top_layer(self):
        # An object on LVGL's top layer lies over the page and every card. Each file that makes one is a view of
        # glass_owner.h, or named here with why it is none.
        makes = {name for name, text in SOURCES.items() if re.search(r'(?:create|page)\(lv_layer_top\(\)', code(text))}
        views = {'full_view_lvgl.h', 'lock_view.cpp', 'module_call.cpp', 'plugin_host.cpp'}
        others = {'module_dock.h': 'the drawer a finger pulls up, closed when a view comes',
                  'ota_view_lvgl.h': 'the progress of an update, over everything',
                  'saver_lvgl.h': 'the screensaver, under everything and gone with the wake'}
        self.assertEqual(makes, views | set(others))
        self.assertIn('dock::close();', SOURCES['glass_views_lvgl.h'])

    def test_the_core_binds_it_before_a_view_can_come(self):
        bind = CORE.index('runtime_tiles::glass_owner_bind();')
        self.assertLess(bind, CORE.index('auto &alert = alert_life::the();'))
        self.assertIn('(glass_owner::the().held(glass_owner::View::ALARM) ? screen_standby::ALARM : 0)', CORE,
                      'an alarm that wants its code holds the screen lit and its keypad open')

    def test_what_comes_by_itself_never_closes_a_ring_or_the_keypad(self):
        # An alert once closed every card as it lit the screen: it took the keypad away, and ended a doorbell's ring on
        # every screen. It lights the screen now, and the cards close only for a page someone asked for.
        self.assertIn('alert.glass.wake = []() { screen_standby::the().wake_from("an alert", screen_standby::Wake::EVENT, millis()); };', CORE)
        camera = (ROOT / 'packages/features/camera.yaml').read_text()
        self.assertIn('cards_closed().push_back([]() { runtime_tiles::camera_close_opened(); });', camera)
        self.assertIn('if (!full_view_taken()) camera_close();', SOURCES['full_view_lvgl.h'])


if __name__ == '__main__':
    unittest.main()
