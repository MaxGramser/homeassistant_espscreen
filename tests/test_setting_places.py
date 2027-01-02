"""Where a setting is seen (docs/SETTINGS.md, "Where a setting is seen"): one table in the app, a header of it in the
firmware, and every reader by it: the screen's own settings page, its entities, the editor and the MCP server."""
from pathlib import Path
import re
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
from core.settings import HOME_SETTINGS, SETTING_ENTITIES, SETTING_PLACES, SETTING_RULES  # noqa: E402

SCREEN = (ROOT / 'components/smart_display/settings_screen.h').read_text()


class SettingPlaces(unittest.TestCase):
    def test_the_header_is_the_table(self):
        self.assertEqual(subprocess.run([sys.executable, str(ROOT / 'tools/setting_places.py'), '--check']).returncode, 0,
                         'run tools/setting_places.py')

    def test_every_setting_says_where_it_is_seen(self):
        self.assertLessEqual(set(SETTING_RULES), set(SETTING_PLACES))
        self.assertLessEqual(set(SETTING_PLACES.values()), {'both', 'screen', 'home', 'home_with_code'})

    def test_every_row_on_the_glass_that_writes_says_its_own_place(self):
        placed = re.findall(r'placed\(\s*setting_places::(\w+),', SCREEN)
        self.assertEqual(len(re.findall(r'\[\]\(int32_t value\) \{ set\("', SCREEN)) + 1, len(placed), 'a row without a place')
        # What Tessera alone may set has no row and nothing behind one.
        for key, place in SETTING_PLACES.items():
            if place == 'home':
                with self.subTest(key):
                    self.assertNotIn(key, placed)
        # The two that say when the screen locks leave the glass with a code.
        self.assertEqual({key for key, place in SETTING_PLACES.items() if place == 'home_with_code'}, {'standby_enabled', 'standby_seconds'})

    def test_the_editor_offers_what_is_not_the_screens_alone(self):
        self.assertEqual(set(HOME_SETTINGS), {key for key in SETTING_RULES if SETTING_PLACES[key] != 'screen'})

    def test_the_lock_is_tesseras_alone(self):
        """No row, no entity, no setting of the layout and no tool of the MCP server."""
        self.assertEqual(SETTING_PLACES['lock'], 'home')
        self.assertNotIn('lock', SETTING_RULES)
        self.assertNotIn('lock', SETTING_ENTITIES)
        app = ROOT / 'screen_manager/app'
        for file in [*(app / 'mcp_server').rglob('*.py'), app / 'layoutbot.py', app / 'claude_skill.py']:
            text = file.read_text()
            for word in ('set_lock_code', 'choose_lock', 'screen_lock', "['lock']"):
                self.assertNotIn(word, text, file)


if __name__ == '__main__':
    unittest.main()
