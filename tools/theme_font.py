#!/usr/bin/env python3
"""What a font measures, as a theme states it (docs/THEMES.md, packages/themes): python3 tools/theme_font.py <file.ttf>

Prints the five THEME_ figures to put beside the font in the theme's file, and which of the characters the screens can
show the font lacks: ESPHome stops a build at a glyph its font does not have.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))


def measures(path):
    """{THEME_ name: part of the font size} of a TrueType file."""
    from fontTools.pens.boundsPen import BoundsPen
    from fontTools.ttLib import TTFont
    font = TTFont(str(path))
    em, glyphs, names = font['head'].unitsPerEm, font.getGlyphSet(), font.getBestCmap()

    def bounds(text):
        found = []
        for char in text:
            pen = BoundsPen(glyphs)
            glyphs[names[ord(char)]].draw(pen)
            found.append(pen.bounds)
        return min(b[1] for b in found), max(b[3] for b in found)

    def width(text):
        return max(sum(glyphs[names[ord(char)]].width for char in text.replace('0', digit)) for digit in '0123456789')
    low, high = bounds('0123456789')
    return {'THEME_DIGIT_H': (high - min(0, low)) / em, 'THEME_HOURS_W': width('00') / em, 'THEME_TIME_W': width('00:00') / em,
            'THEME_CAPITAL_H': bounds('H')[1] / em, 'THEME_TAIL_H': -bounds('gpy')[0] / em}


def lacking(path):
    """The characters of the screens' text fonts this font has no glyph for, but for the hearts, which have a font of
    their own."""
    import profiles
    from fontTools.ttLib import TTFont
    return sorted(char for char in profiles.glyphs(profiles.CORE.read_text(), 'sublabel') - set('\u2661\u2665\u2764')
                  if ord(char) not in TTFont(str(path)).getBestCmap())


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    for name, value in measures(sys.argv[1]).items():
        print(f'  {name}: "{round(value, 3)}"')
    lacks = lacking(sys.argv[1])
    print('  # every character of the screens' if not lacks else f'  # lacks {len(lacks)}: {" ".join(lacks)}')


if __name__ == '__main__':
    main()
