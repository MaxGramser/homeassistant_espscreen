#!/usr/bin/env python3
"""What the app knows of themes (docs/THEMES.md, "In the editor"), made from the firmware's own files.

    python3 tools/generate_theme_data.py            # writes it
    python3 tools/generate_theme_data.py --check    # fails when it is not what it would write

screen_manager/app/theming.py   the component's own reading of a theme, as it is: the app's image has no component
screen_manager/app/theme_data.json
    standard   what a theme can name and what each name is in the standard theme (theming.standard())
    figures    the standard theme's THEME_ figures and sizes
    sizes      the calculations of the letters a theme may make larger and of the digits that fill a card
               (packages/looks/shared/letters.yaml and digits.yaml), as written
    glyphs     the lists of characters the fonts are built with
    profiles   per profile of the preview, its boards, its fonts ({id: [size, bits, role, list of glyphs]}, the size a name
               where the theme's figures decide it) and the numbers its calculations read
"""
import json
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'web/wasm'), str(ROOT / 'components/smart_display')]
import preview_profiles  # noqa: E402
import profiles  # noqa: E402
import theming  # noqa: E402

APP = ROOT / 'screen_manager/app'
ROLES = {'THEME_FONT_TEXT': 'text', 'THEME_FONT_STRONG': 'strong', 'THEME_FONT_BOLD': 'bold', 'THEME_FONT_DIGITS': 'digits'}
ICONS = '/materialdesignicons-webfont.ttf'  # the icons' own file, whatever the theme (components/smart_display, icon_font)
FIGURES = ('THEME_DIGIT_H', 'THEME_HOURS_W', 'THEME_TIME_W', 'THEME_CAPITAL_H', 'THEME_TAIL_H',
           'THEME_NAME_SIZE', 'THEME_TEXT_SIZE', 'THEME_ICON_SIZE')


class _Loader(yaml.SafeLoader):
    pass


_Loader.add_constructor('!extend', lambda loader, node: '!' + loader.construct_scalar(node))


def data():
    sizes = {name: text for file in ('letters', 'digits')
             for name, text in profiles.substitutions_of(ROOT / f'packages/looks/shared/{file}.yaml').items()}
    theme = profiles.substitutions_of(ROOT / 'packages/themes/standard/theme.yaml')
    reads = {name for text in sizes.values() for name in profiles._names(text)}
    lists, made = [], {}
    for profile in preview_profiles.variants():
        raw = profiles.raw_substitutions(ROOT / profile.entry)
        raw['DISPLAY_DPI'] = preview_profiles.density(profile.dpi, raw)
        # The same files with the name of each weight where its font stands: which font is made of which.
        named = profiles.evaluate({**raw, **{name: f'<{role}>' for name, role in ROLES.items()}})
        fonts = {}
        for path in profiles.files(profile.entry):
            text = path.read_text()
            if not re.search(r'^font:\n', text, re.M):
                continue
            as_written = yaml.load(preview_profiles.section(text, 'font'), Loader=_Loader)['font']
            for plain, font in zip(as_written, yaml.load(preview_profiles.section(profiles.resolve(text, named), 'font'), Loader=_Loader)['font']):
                file = str(font.get('file', ''))
                role = 'icons' if file.endswith(ICONS) else file[1:-1] if file[1:-1] in ROLES.values() else None
                if not role:
                    continue
                glyphs = ''.join(sorted(set(''.join(font['glyphs']))))
                if glyphs not in lists:
                    lists.append(glyphs)
                size = re.fullmatch(r'\$\{(\w+)\}', str(plain['size']))
                fonts[font['id']] = [size[1] if size and size[1] in sizes else int(font['size']), int(font['bpp']), role, lists.index(glyphs)]
        made[profile.key] = {'boards': list(profile.boards), 'fonts': fonts, 'values': {name: named[name] for name in sorted(reads) if name in named and name not in sizes and name not in theme}}
    return {'standard': theming.standard(), 'figures': {name: theme[name] for name in FIGURES}, 'sizes': sizes, 'glyphs': lists, 'profiles': made}


def files():
    return {APP / 'theming.py': (ROOT / 'components/smart_display/theming.py').read_text(),
            APP / 'theme_data.json': json.dumps(data(), ensure_ascii=False, indent=1, sort_keys=False) + '\n'}


def main():
    stale = {path: text for path, text in files().items() if not path.is_file() or path.read_text() != text}
    if '--check' in sys.argv[1:]:
        if stale:
            raise SystemExit(f'{", ".join(str(path.relative_to(ROOT)) for path in stale)}: run python3 tools/generate_theme_data.py')
        return
    for path, text in stale.items():
        path.write_text(text)
        print(path.relative_to(ROOT))


if __name__ == '__main__':
    main()
