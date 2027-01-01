"""The candidate Hebrew font assets cover the text needed before a Hebrew screen is enabled.

The rendering tests exercise mixed labels separately (web/wasm/test_hebrew_preview.mjs).
"""
from pathlib import Path
import re
import sys
import unittest
from unittest.mock import patch

import yaml

from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
sys.path.insert(0, str(ROOT / 'web/wasm'))
import profiles  # noqa: E402
import drawn_text  # noqa: E402
import i18n  # noqa: E402
import preview_profiles  # noqa: E402

CORE = (ROOT / 'packages/core.yaml').read_text(encoding='utf-8')
LARGE = (ROOT / 'packages/features/large-title.yaml').read_text(encoding='utf-8')
TEXT_ROLES = {'headline': 'Bold', 'watch_value': 'Bold', 'label': 'Bold',
              'sublabel': 'Regular', 'sublabel_big': 'Regular', 'large_title': 'Bold'}
# The 22 letters, five final forms, Hebrew punctuation and Israeli currency sign.
HEBREW = ''.join(chr(code) for code in range(0x05D0, 0x05EB)) + '\u05f3\u05f4\u20aa'


class HebrewFonts(unittest.TestCase):
    def test_both_weights_cover_hebrew_letters_and_punctuation(self):
        for weight in ('Regular', 'Bold'):
            path = ROOT / 'fonts' / f'NotoSansHebrew-{weight}.ttf'
            with self.subTest(weight=weight), TTFont(path) as font:
                cmap = font.getBestCmap()
                missing = [f'U+{ord(char):04X}' for char in HEBREW
                           if cmap.get(ord(char), '.notdef') == '.notdef']
                self.assertEqual(missing, [], f'{path.name} lacks Hebrew characters: {missing}')

    def test_the_firmware_and_addon_agree_on_all_hebrew_glyphs(self):
        values = profiles.substitutions_in(CORE)
        self.assertEqual(set(values['SCRIPT_GLYPHS_HEBREW']), set(HEBREW))
        self.assertEqual(drawn_text.SCRIPT_GLYPHS['hebrew'], set(HEBREW))
        self.assertFalse(set(HEBREW) & drawn_text.GLYPHS)

    def test_every_text_role_gets_hebrew_only_in_a_hebrew_build(self):
        raw = profiles.substitutions_in(CORE)
        for language in ('en', 'en-GB', 'ru', 'nl', 'he', 'he-IL'):
            values = profiles.evaluate({key: raw[key] for key in
                                        ('SCRIPT_GLYPHS_HEBREW', 'HEBREW_GLYPHS', 'SCRIPT_GLYPHS_CYRILLIC',
                                         'SCRIPT_GLYPHS')} | {'LANGUAGE': language})
            expected = set(HEBREW) if language.split('-')[0] == 'he' else set()
            self.assertEqual(set(values['HEBREW_GLYPHS']), expected)
            self.assertEqual(values['SCRIPT_GLYPHS'], raw['SCRIPT_GLYPHS_CYRILLIC'] if language == 'ru' else '')
            for role, weight in TEXT_ROLES.items():
                with self.subTest(language=language, role=role):
                    source = LARGE if role == 'large_title' else CORE
                    block = re.search(r'^    id: ' + role + r'\n(.*?)(?=^  - file:|^\w+:|\Z)', source, re.M | re.S)[1]
                    extra = re.search(r'file: "[^"]*/NotoSansHebrew-(\w+)\.ttf"\n        glyphs: (\[[^\n]*\])', block)
                    self.assertIsNotNone(extra)
                    self.assertEqual(extra[1], weight)
                    resolved = profiles.resolve(extra[2], values)
                    glyphs = set(''.join(yaml.safe_load(resolved)))
                    self.assertEqual(glyphs, expected)

    def test_preview_keeps_hebrew_out_of_roboto_and_in_the_extra_face(self):
        # Every preview combines the letters of all languages. Hebrew cannot be present both in Roboto's glyphs
        # and in the Noto Sans extra, or ESPHome rejects the duplicate before generating the fonts.
        for profile in preview_profiles.variants():
            with self.subTest(profile=profile.key):
                values = profile.drawn.values
                self.assertFalse(set(HEBREW) & set(values['SCRIPT_GLYPHS']))
                self.assertEqual(set(values['SCRIPT_GLYPHS']), set(values['SCRIPT_GLYPHS_CYRILLIC']))
                self.assertEqual(set(values['HEBREW_GLYPHS']), set(HEBREW))

    def test_hebrew_glyphs_are_kept_in_logical_order_only_for_hebrew(self):
        text = 'מזגן AC 2 (24.5°C)'
        with patch.object(i18n, 'screen_script', return_value='hebrew'):
            self.assertEqual(drawn_text.words(text, 80), text)
            self.assertEqual(drawn_text.words('שלום', 5), 'של')
            self.assertEqual(drawn_text.words('מחיר 120 ₪', 80), 'מחיר 120 ₪')
            token = i18n.SCREEN.set(i18n.LEGACY)
            try:
                self.assertEqual(drawn_text.words(text, 80), 'AC 2 (24.5°C)')
            finally:
                i18n.SCREEN.reset(token)
        with patch.object(i18n, 'screen_script', return_value='latin'):
            self.assertEqual(drawn_text.words(text, 80), 'AC 2 (24.5°C)')

    def test_bidi_is_compiled_only_for_hebrew_firmware(self):
        flag = re.search(r'^      - -DLV_USE_BIDI=(.*)$', CORE, re.M)[1]
        for language in ('en', 'en-GB', 'ru', 'nl', 'he', 'he-IL'):
            self.assertEqual(profiles.resolve(flag, {'LANGUAGE': language}),
                             '1' if language.split('-')[0] == 'he' else '0')
        preview = (ROOT / 'web/wasm/lv_conf.h').read_text(encoding='utf-8')
        self.assertIn('#define LV_USE_BIDI 1', preview)
