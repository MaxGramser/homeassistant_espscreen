"""The letters a script's languages write (docs/TRANSLATING.md, "Letters") live in two places at once and reach the
screen through a third: packages/core.yaml has one list per script (SCRIPT_GLYPHS_CYRILLIC, SCRIPT_GLYPHS_HAN) and
SCRIPT_GLYPHS picks it by LANGUAGE — a screen built in such a language bakes the list into its five text fonts,
every other screen gets an empty string; drawn_text.py's SCRIPT_GLYPHS is the one that filters the add-on's text
before it is sent, so a Cyrillic or Chinese name sent to a screen of another language loses its letters instead of
turning into boxes. Both must hold exactly the letters the translations and the user's own names put on the glass:
the `letters` rule of tools/i18n.py check fails a letter no font can draw, and a list may not carry one the fonts
draw already (ESPHome refuses the duplicate). Cyrillic came with the Russian screen (0.4.21); the Han list came with
Chinese, whose letters Roboto holds none of — tools/make_han_faces.py subsets a pinned Noto Sans TC build to them.
A list carries the letters its languages write and no more: each one is drawn in five weights, and the fonts bake it
wherever the substitution reaches — Cyrillic carries its full alphabet and № (a user's area is named with letters
the UI strings never show), and Han carries the translations plus the rooms, devices, colours, weather and modes a
Home Assistant install names in Chinese."""
import importlib.util
import json
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
_spec = importlib.util.spec_from_file_location('i18n_tool', ROOT / 'tools' / 'i18n.py')
tool = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tool)
import drawn_text  # noqa: E402
import i18n  # noqa: E402
import profiles  # noqa: E402

CORE = (ROOT / 'packages/core.yaml').read_text(encoding='utf-8')
TEXT_FONTS = ('headline', 'watch_value', 'label', 'sublabel', 'sublabel_big')
HAN_FACES = ('NotoSansTC-han-400.ttf', 'NotoSansTC-han-500.ttf', 'NotoSansTC-han-700.ttf')


def core_list(script):
    return re.search(r'(?m)^  SCRIPT_GLYPHS_' + script.upper() + r': "([^"]*)"', CORE).group(1)


def core_glyphs(font):
    """The glyph list of one core.yaml text font, raw (its ${SCRIPT_GLYPHS} entry included)."""
    start = CORE.index('    id: ' + font + '\n')
    glyphs = CORE[CORE.index('    glyphs: [', start):]
    return glyphs[:glyphs.index(']\n') + 1]


def script_files():
    """{script: the base language codes of the translation files that name it}, read from the files themselves."""
    files = {}
    for path in (ROOT / 'screen_manager/translations').glob('*.json'):
        script = json.loads(path.read_text(encoding='utf-8')).get('_meta', {}).get('script')
        if script != 'latin':
            files.setdefault(script, set()).add(path.stem.split('-')[0])
    return files


class FirmwareLetters(unittest.TestCase):
    def test_the_app_and_the_firmware_name_the_same_letters(self):
        for script in sorted(drawn_text.SCRIPT_GLYPHS):
            self.assertEqual(set(core_list(script)), set(drawn_text.SCRIPT_GLYPHS[script]),
                             f'the {script} letters differ between core.yaml and drawn_text.py')
            self.assertEqual(len(core_list(script)), len(set(core_list(script))), f'a {script} letter twice')
            # None of them is a Latin glyph already in the fonts, which ESPHome refuses as a duplicate.
            self.assertFalse(set(core_list(script)) & set(drawn_text.GLYPHS), f'{script} repeats a Latin glyph')

    def test_every_text_font_takes_the_letters_of_its_language_last(self):
        for font in TEXT_FONTS:
            self.assertTrue(core_glyphs(font).endswith('"${ROBOTO_SCRIPT_GLYPHS}"]'), font)

    def test_the_letters_go_only_into_a_screen_built_in_such_a_language(self):
        expression = re.search(r"(?m)^  SCRIPT_GLYPHS: '(.*)'$", CORE).group(1)
        values = {'SCRIPT_GLYPHS_CYRILLIC': core_list('cyrillic'), 'SCRIPT_GLYPHS_HAN': core_list('han')}
        cases = (('en', ''), ('nl', ''), ('pt-BR', ''), ('uk', ''),
                 ('ru', core_list('cyrillic')), ('ru-RU', core_list('cyrillic')),
                 ('zh-Hant', core_list('han')), ('zh-Hans', core_list('han')))
        for language, carried in cases:
            with self.subTest(language=language):
                self.assertEqual(profiles.resolve(expression, dict(values, LANGUAGE=language)), carried)

    def test_the_languages_it_takes_are_the_script_translation_files(self):
        """The substitution must name each script's languages exactly: a screen whose code is not named gets the
        empty string, so its text keeps only what its font can draw (the point of the whole mechanism)."""
        expression = re.search(r"(?m)^  SCRIPT_GLYPHS: '(.*)'$", CORE).group(1)
        named = {m.group(1).lower(): set(re.findall(r'"([a-z]{2,3})"', m.group(2)))
                 for m in re.finditer(r'SCRIPT_GLYPHS_(\w+) if LANGUAGE\.split\("-"\)\[0\] in \[([^\]]*)\]',
                                      expression)}
        self.assertEqual(named, script_files())

    def test_the_substitutions_hold_no_hand_written_script_letter(self):
        """The core letters of the fonts stay Latin as they always were; the letters of a script reach a font only
        through the `${SCRIPT_GLYPHS}` line, so a screen of another language cannot bake them by accident."""
        for font in TEXT_FONTS:
            glyphs = core_glyphs(font)
            self.assertIn('"${ROBOTO_SCRIPT_GLYPHS}"]', glyphs, font)
            for script in script_files():
                for letter in core_list(script):
                    self.assertNotIn(letter, glyphs, f'{font} carries a {script} letter outside the substitution')


class AppLetters(unittest.TestCase):
    def setUp(self):
        self.was = i18n.SCREENS['language']

    def tearDown(self):
        i18n.SCREENS['language'] = self.was

    def screen_letters(self, language):
        """The letters a screen built in `language` bakes into its five text fonts (drawn_text.glyphs(), read with
        the screen's language set the way a built screen sets it)."""
        i18n.SCREENS['language'] = language
        return set(drawn_text.glyphs())

    def test_a_screen_keeps_its_own_scripts_letters_and_any_other_drops_them(self):
        self.assertEqual(self.screen_letters('en'), set(drawn_text.GLYPHS),
                         'a Latin screen takes more than the core letters')
        cyrillic, han = set(core_list('cyrillic')), set(core_list('han'))
        self.assertEqual(self.screen_letters('ru'), set(drawn_text.GLYPHS) | cyrillic)
        self.assertEqual(self.screen_letters('zh-Hant'), set(drawn_text.GLYPHS) | han)

    def test_the_lists_avoid_what_the_fonts_already_draw(self):
        """The script list is the only way a screen learns a script's letters; the core letters of the five text
        fonts ship everywhere, so a script list that repeated one would waste flash in every build and hide a bug."""
        drawn = set()
        for font in TEXT_FONTS:
            drawn |= set(''.join(re.findall(r"'([^']*)'", core_glyphs(font).replace('${SCRIPT_GLYPHS}', ''))))
        for script in script_files():
            letters = set(core_list(script))
            self.assertTrue(letters, f'no letters on the SCRIPT_GLYPHS_{script.upper()} list')
            self.assertFalse(letters & drawn, f'{script} repeats a letter the fonts draw anyway')

    def test_the_translation_files_show_no_letter_outside_their_scripts(self):
        for code, tree in tool.languages().items():
            script = tree['_meta']['script']
            if script == 'latin':
                continue
            letters = set(core_list(script)) | tool.font_letters()
            for key, text in tool.generator().flatten({k: v for k, v in tree.items() if k != '_meta'}):
                if key.startswith('screen.') and isinstance(text, str):
                    shown = set(tool.PLACEHOLDER.sub('', text).replace('|', '').replace('\n', ''))
                    self.assertTrue(shown <= letters, f'{code}:{key} shows letters {script} fonts cannot draw')

    def test_the_addon_names_use_the_scripts_letters(self):
        """If the add-on sends a Cyrillic or Chinese name, drawn_text.py must let it through to a screen of that
        language and keep it out of the others — so the test data has to be real names, letters and all."""
        name, area = 'Загальна', '陽台'  # area names of the kind Home Assistant's own offers
        self.assertTrue(all(c in set(drawn_text.SCRIPT_GLYPHS['cyrillic']) for c in name))
        self.assertTrue(all(c in set(drawn_text.SCRIPT_GLYPHS['han']) for c in area))
        for script in ('cyrillic', 'han'):
            letters = set(drawn_text.SCRIPT_GLYPHS[script])
            for other in script_files():
                if other != script:
                    self.assertFalse((letters - set(drawn_text.GLYPHS)) & set(core_list(other)),
                                     f'the {script} letters leak into {other}')

    def test_a_list_carries_the_names_users_write(self):
        """A user names their own areas and devices; the letters of those names are why a list is a script's set
        and not just the letters the translation strings happen to show (the Russian screen lost a Cyrillic area
        name until the list carried the letters its own text never showed; the Chinese one gets its room words
        with the list)."""
        for letter in 'АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдеёжзийклмнопрстуфхцчшщъыьэюя№':
            self.assertIn(letter, core_list('cyrillic'), f'{letter} missing from the Cyrillic list')
        rooms = '客廳臥室房間書房廚房浴室衛浴餐廳走廊玄關陽台車庫電梯燈冷氣風扇門鎖攝影機'
        for letter in rooms:
            self.assertIn(letter, core_list('han'), f'{letter} missing from the Han list')

    def test_the_fonts_extras_select_the_script_letters(self):
        """Han goes only into Noto extras and Cyrillic goes only into the Roboto base font."""
        self.assertEqual(CORE.count('glyphs: ["${NOTO_HAN_GLYPHS}"]'), 5,
                         'a text font does not take the script letters as a subfont selection')
        values = {'SCRIPT_GLYPHS_CYRILLIC': core_list('cyrillic'), 'SCRIPT_GLYPHS_HAN': core_list('han')}
        for lang, expected_base, expected_extra in [('en', '', ''), ('ru', core_list('cyrillic'), ''),
                                                    ('zh-Hant', '', core_list('han'))]:
            for name, expected in [('ROBOTO_SCRIPT_GLYPHS', expected_base), ('NOTO_HAN_GLYPHS', expected_extra)]:
                match = re.search(r"(?m)^  " + name + r": '(.*)'$", CORE)
                assert match is not None, name
                self.assertEqual(profiles.resolve(match[1], dict(values, LANGUAGE=lang)), expected)

    def test_the_han_faces_draw_their_letters(self):
        """Chinese cannot draw from Roboto: tools/make_han_faces.py subsets a pinned Noto Sans TC build to the Han
        list at the weights the text fonts use, the add-on carries the same faces beside Roboto for the map cards
        and tile names it draws, and the looks name them for Chinese screens."""
        from fontTools.ttLib import TTFont
        letters = set(core_list('han'))
        self.assertTrue(letters)
        for name in HAN_FACES:
            face = ROOT / 'fonts' / name
            self.assertTrue(face.exists(), f'no {name}')
            cmap = TTFont(str(face)).getBestCmap()
            missing = ''.join(c for c in letters if ord(c) not in cmap)
            self.assertFalse(missing, f'{name} cannot draw: {missing}')
            self.assertEqual((ROOT / 'screen_manager/app/fonts' / name).read_bytes(), face.read_bytes(), name)
        self.assertTrue((ROOT / 'fonts' / 'NotoSansTC-OFL.txt').read_text(encoding='utf-8').startswith('Copyright'))
        for look in ('standard', 'compact'):
            line = (ROOT / 'packages/looks' / f'{look}.yaml').read_text(encoding='utf-8')
            m = re.search(r'^  TILE_NAME_HAN_FILE: "([^"]+)"', line, re.M)
            self.assertTrue(m, f'{look} names no Han tile-name face')
            self.assertTrue((ROOT / 'fonts' / m.group(1)).exists(), f'{look} names a missing face')


if __name__ == '__main__':
    unittest.main(verbosity=2)
