#!/usr/bin/env python3
"""Tessera Line and Tessera Pen: two typefaces of one line, drawn by this file (packages/themes/synth/theme.yaml and paper/theme.yaml).

    python3 tools/line_font.py            # writes the fonts of the themes synth and paper, and what they measure
    python3 tools/line_font.py --icons    # and the icons as lines (TesseraLine-Icons.ttf)

Every letter is a path a pen follows: straight strokes and parts of circles, one width all along, round at its ends. The
letters are tall and narrow and there are capitals only: a small letter is its capital. The digits all take the same
room, so a clock does not move. A weight is the width of the pen and nothing else.

Tessera Pen is the same letters written by hand (packages/themes/paper/theme.yaml): wider, leaning a little, no stroke quite
straight, and a small letter a smaller capital, as on a drawing (TesseraPen-*.ttf).

The icons are the Material Design Icons this repository has (fonts/MDI-LICENSE.txt), with the outlined drawing at the
place of the filled one wherever there is one.
"""
import json
import math
import re
import sys
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
WEIGHTS = {'Digits': 30, 'Text': 66, 'Strong': 78}  # the pen's width in thousandths of the size
PEN = {'Digits': 44, 'Text': 62, 'Strong': 84}
SMALL = .8                   # a small letter of the pen, as a share of its capital
H, W, R = 700, 350, 175      # a capital's height and usual width, and the circle its curves are part of
SIDE = 62                    # the air at each side of a letter
UP, DOWN = 930, 240          # above and below the line, as the standard font has them


def arc(x, y, r, start, end, ry=None):
    steps = max(2, round(abs(end - start) / 7.5))
    return [(x + r * math.cos(math.radians(start + (end - start) * i / steps)),
             y + (ry or r) * math.sin(math.radians(start + (end - start) * i / steps))) for i in range(steps + 1)]


def tangent(x, y, r, px, py, side):
    """The angle at which a line from (px, py) touches the circle, on one side of it."""
    away = math.hypot(px - x, py - y)
    return math.degrees(math.atan2(py - y, px - x) + side * math.acos(r / away))


def turned(paths, width):
    return [[(width - x, H - y) for x, y in path] for path in paths]


def ring(w, low, high):
    r = w / 2
    path = arc(r, high - r, r, 0, 180) + arc(r, low + r, r, 180, 360)
    return path + path[:1]


def drawn():
    """{character: (width, its paths)}."""
    g = {}
    O = ring(W, 0, H)
    C = arc(R, H - R, R, 12, 180) + arc(R, R, R, 180, 348)
    bowl = [(0, 700), (170, 700)] + arc(170, 515, 185, 90, -90) + [(0, 330)]
    g['O'] = W, [O]
    g['A'] = 370, [[(0, 0), (185, 700), (370, 0)], [(56, 212), (314, 212)]]
    g['B'] = 360, [[(0, 0), (0, 700), (165, 700)] + arc(165, 534, 166, 90, -90) + [(0, 368)], [(165, 368)] + arc(176, 184, 184, 90, -90) + [(0, 0)]]
    g['C'] = W, [C]
    g['D'] = W, [[(0, 0), (0, 700), (150, 700)] + arc(150, 500, 200, 90, 0) + arc(150, 200, 200, 0, -90) + [(0, 0)]]
    g['E'] = 310, [[(310, 700), (0, 700), (0, 0), (310, 0)], [(0, 360), (265, 360)]]
    g['F'] = 300, [[(300, 700), (0, 700), (0, 0)], [(0, 350), (255, 350)]]
    g['G'] = W, [arc(R, H - R, R, 12, 180) + arc(R, R, R, 180, 360) + [(W, 330), (205, 330)]]
    g['H'] = W, [[(0, 0), (0, 700)], [(W, 0), (W, 700)], [(0, 360), (W, 360)]]
    g['I'] = 0, [[(0, 0), (0, 700)]]
    g['J'] = 270, [[(270, 700)] + arc(135, 135, 135, 0, -170)]
    g['K'] = 340, [[(0, 0), (0, 700)], [(330, 700), (0, 260)], [(122, 422), (340, 0)]]
    g['L'] = 290, [[(0, 700), (0, 0), (290, 0)]]
    g['M'] = 420, [[(0, 0), (0, 700), (210, 280), (420, 700), (420, 0)]]
    g['N'] = 360, [[(0, 0), (0, 700), (360, 0), (360, 700)]]
    g['P'] = 355, [[(0, 0)] + bowl]
    g['Q'] = W, [O, [(215, 150), (370, -40)]]
    g['R'] = 355, [[(0, 0)] + bowl, [(175, 330), (355, 0)]]
    g['S'] = 340, [arc(170, 530, 170, 20, 270) + arc(170, 180, 180, 90, -160)]
    g['T'] = 360, [[(0, 700), (360, 700)], [(180, 700), (180, 0)]]
    g['U'] = W, [[(0, 700)] + arc(R, R, R, 180, 360) + [(W, 700)]]
    g['V'] = 360, [[(0, 700), (180, 0), (360, 700)]]
    g['W'] = 500, [[(0, 700), (125, 0), (250, 560), (375, 0), (500, 700)]]
    g['X'] = 350, [[(0, 700), (350, 0)], [(0, 0), (350, 700)]]
    g['Y'] = 360, [[(0, 700), (180, 330), (360, 700)], [(180, 330), (180, 0)]]
    g['Z'] = 340, [[(0, 700), (340, 700), (0, 0), (340, 0)]]
    # The digits, all in the same room.
    six = [arc(R, R, R, tangent(R, R, R, 275, 700, 1), tangent(R, R, R, 275, 700, 1) + 360) + [(275, 700)]]
    g['0'] = W, [O]
    g['1'] = W, [[(R, 0), (R, 700)]]
    g['2'] = W, [arc(R, H - R, R, 168, tangent(R, H - R, R, 0, 0, 1)) + [(0, 0), (W, 0)]]
    g['3'] = W, [[(14, 700), (330, 700), (150, 400)] + arc(158, 195, 195, 82, -152)]
    g['4'] = W, [[(258, 0), (258, 700), (0, 190), (W, 190)]]
    g['5'] = W, [[(325, 700), (12, 700), (12, 327)] + arc(155, 195, 195, 137, -90) + [(4, 0)]]
    g['6'] = W, six
    g['7'] = W, [[(0, 700), (W, 700), (110, 0)]]
    g['8'] = W, [ring(310, 380, 690) and [(x + 20, y) for x, y in arc(155, 541, 159, 0, 360, 159)], arc(R, 191, 191, 0, 360)]
    g['9'] = W, turned(six, W)
    # Signs.
    dot = lambda x, y: [(x, y), (x, y + 6)]
    g.update({
        ' ': (110, []), '.': (0, [dot(0, 0)]), ',': (20, [[(20, 10), (0, -90)]]), ':': (0, [dot(0, 170), dot(0, 480)]),
        ';': (20, [[(20, 170), (0, 70)], dot(20, 480)]), '!': (0, [[(0, 700), (0, 210)], dot(0, 0)]), '…': (300, [dot(0, 0), dot(150, 0), dot(300, 0)]),
        '?': (300, [arc(150, 550, 150, 170, -60) + [(150, 330), (150, 210)], dot(150, 0)]), '-': (190, [[(0, 340), (190, 340)]]),
        '–': (300, [[(0, 340), (300, 340)]]), '—': (460, [[(0, 340), (460, 340)]]), '_': (380, [[(0, -60), (380, -60)]]),
        '+': (300, [[(0, 340), (300, 340)], [(150, 190), (150, 490)]]), '=': (300, [[(0, 420), (300, 420)], [(0, 260), (300, 260)]]),
        '×': (230, [[(0, 225), (230, 455)], [(0, 455), (230, 225)]]), '*': (220, [[(110, 700), (110, 460)], [(6, 640), (214, 520)], [(6, 520), (214, 640)]]),
        '<': (230, [[(230, 540), (0, 340), (230, 140)]]), '>': (230, [[(0, 540), (230, 340), (0, 140)]]),
        '(': (110, [arc(420, 350, 420, 125, 235)]), ')': (110, [[(110 - x, y) for x, y in arc(420, 350, 420, 125, 235)]]),
        '[': (110, [[(110, 760), (0, 760), (0, -60), (110, -60)]]), ']': (110, [[(0, 760), (110, 760), (110, -60), (0, -60)]]),
        '{': (150, [[(150, 760), (70, 720), (70, 420), (0, 350), (70, 280), (70, -20), (150, -60)]]),
        '}': (150, [[(0, 760), (80, 720), (80, 420), (150, 350), (80, 280), (80, -20), (0, -60)]]),
        '/': (260, [[(0, -40), (260, 740)]]), '\\': (260, [[(0, 740), (260, -40)]]), '|': (0, [[(0, 760), (0, -60)]]), '~': (300, [arc(75, 340, 75, 180, 0, 50) + arc(225, 340, 75, 180, 360, 50)]),
        '^': (240, [[(0, 520), (120, 700), (240, 520)]]), '`': (90, [[(0, 760), (90, 650)]]), "'": (0, [[(0, 700), (0, 540)]]), '"': (120, [[(0, 700), (0, 540)], [(120, 700), (120, 540)]]),
        '’': (30, [[(30, 700), (0, 570)]]), '‘': (30, [[(0, 700), (30, 570)]]), '”': (150, [[(30, 700), (0, 570)], [(150, 700), (120, 570)]]),
        '“': (150, [[(0, 700), (30, 570)], [(120, 700), (150, 570)]]), '„': (150, [[(30, 20), (0, -110)], [(150, 20), (120, -110)]]),
        '«': (290, [[(130, 500), (0, 340), (130, 180)], [(290, 500), (160, 340), (290, 180)]]), '»': (290, [[(0, 500), (130, 340), (0, 180)], [(160, 500), (290, 340), (160, 180)]]),
        '‹': (130, [[(130, 500), (0, 340), (130, 180)]]), '›': (130, [[(0, 500), (130, 340), (0, 180)]]),
        '·': (0, [dot(0, 340)]), '•': (70, [arc(35, 343, 35, 0, 360), dot(35, 340)]), '°': (170, [arc(85, 612, 85, 0, 360)]),
        '%': (440, [arc(80, 590, 80, 0, 360), arc(360, 110, 80, 0, 360), [(385, 700), (55, 0)]]),
        '&': (400, [[(400, 0), (95, 470)] + arc(170, 580, 118, 215, -35) + [(60, 290)] + arc(150, 160, 160, 125, 290) + [(390, 300)]]),
        '#': (390, [[(135, 0), (165, 700)], [(255, 0), (285, 700)], [(15, 480), (390, 480)], [(0, 220), (375, 220)]]),
        '@': (560, [arc(270, 300, 110, 0, 360), [(380, 410), (380, 240)] + arc(470, 240, 90, 180, 360) + arc(280, 300, 280, 0, 300, 330)]),
        '$': (340, [g['S'][1][0], [(170, 790), (170, -90)]]), '€': (380, [[(x + 30, y) for x, y in C], [(0, 420), (250, 420)], [(0, 290), (250, 290)]]),
        '£': (330, [arc(195, 550, 130, 15, 180) + [(65, 0)], [(0, 0), (330, 0)], [(0, 340), (240, 340)]]),
        '¥': (360, [g['Y'][1][0], g['Y'][1][1], [(60, 310), (300, 310)], [(60, 180), (300, 180)]]), '¢': (300, [arc(150, 340, 150, 40, 320, 190), [(150, 660), (150, 20)]]),
        '§': (280, [arc(140, 590, 110, 20, 230) + [(230, 350)] + arc(140, 260, 110, 40, -90, 110)[1:2], arc(140, 350, 130, 0, 360, 110), arc(140, 110, 110, 50, -160)]),
        'µ': (320, [[(0, 480), (0, -160)], arc(150, 150, 150, 180, 360) + [(300, 480)]]), 'SS': (0, []),
        '¿': (300, [turned([arc(150, 550, 150, 170, -60) + [(150, 330), (150, 210)]], 300)[0], dot(150, 694)]), '¡': (0, [[(0, 0), (0, 490)], dot(0, 694)]),
    })
    small = lambda char, up: [[(x * .55, y * .5 + up) for x, y in path] for path in g[char][1]]
    g['²'], g['³'] = (200, small('2', 350)), (200, small('3', 350))
    around = arc(300, 350, 300, 0, 360)
    inside = lambda char, dx: [[(x * .6 + dx, y * .5 + 175) for x, y in path] for path in g[char][1]]
    g['©'], g['®'] = (600, [around, *inside('C', 195)]), (600, [around, *inside('R', 200)])
    g['™'] = 460, [*small('T', 350), *[[(x + 240, y) for x, y in path] for path in small('M', 350)]]
    # Letters that are no capital with a mark.
    bar = lambda char, *line: (g[char][0], [*g[char][1], list(line)])
    g['Æ'] = 560, [[(0, 0), (260, 700), (560, 700)], [(260, 700), (260, 0), (560, 0)], [(260, 360), (510, 360)], [(80, 215), (260, 215)]]
    g['Œ'] = 580, [arc(R, H - R, R, 90, 180) + arc(R, R, R, 180, 270) + [(580, 0)], [(R, 700), (580, 700)], [(290, 700), (290, 0)], [(290, 360), (530, 360)]]
    g['Ø'], g['Đ'], g['Ħ'] = bar('O', (20, -30), (330, 730)), bar('D', (-70, 360), (150, 360)), bar('H', (-60, 540), (410, 540))
    g['Ð'], g['Ł'] = g['Đ'], bar('L', (-70, 290), (130, 420))
    g['Þ'] = 350, [[(0, 0), (0, 700)], [(0, 560), (170, 560)] + arc(170, 375, 185, 90, -90) + [(0, 190)]]
    g['ß'] = 350, [[(0, 0)] + arc(150, 550, 150, 180, 0) + [(175, 400)] + arc(165, 200, 200, 80, -110)]
    g['Ŀ'] = 290, [*g['L'][1], dot(170, 340)]
    return g


# What stands over or under a capital, around x = 0.
MARKS = {
    '\u0300': [[(-70, 890), (40, 790)]], '\u0301': [[(70, 890), (-40, 790)]], '\u0302': [[(-95, 790), (0, 890), (95, 790)]],
    '\u030c': [[(-95, 890), (0, 790), (95, 890)]], '\u0303': [arc(-55, 830, 55, 180, 0, 40) + arc(55, 830, 55, 180, 360, 40)],
    '\u0308': [[(-80, 830), (-80, 836)], [(80, 830), (80, 836)]], '\u0307': [[(0, 830), (0, 836)]], '\u030a': [arc(0, 845, 62, 0, 360)],
    '\u0304': [[(-100, 830), (100, 830)]], '\u0306': [arc(0, 890, 90, 200, 340)], '\u030b': [[(0, 890), (-70, 790)], [(120, 890), (50, 790)]],
    '\u0327': [[(0, 0), (0, -70), (45, -110), (0, -165), (-50, -160)]], '\u0326': [[(15, -90), (-20, -180)]],
    '\u0328': [[(60, 0), (0, -100), (30, -165), (90, -160)]],
}


def outline(path, pen):
    """The contour a round pen leaves along a path, always turning the same way: strokes that cross then add up."""
    r = pen / 2
    points = [path[0]] + [b for a, b in zip(path, path[1:]) if math.hypot(b[0] - a[0], b[1] - a[1]) > .5]
    if len(points) < 2:
        points.append((points[0][0], points[0][1] + 1))
    heading = [math.atan2(b[1] - a[1], b[0] - a[0]) for a, b in zip(points, points[1:])]
    # A corner is a new contour, so its pen stands round in it; a curve's small steps stay one.
    pieces, at = [], 0
    for i in range(1, len(heading)):
        turn = abs((heading[i] - heading[i - 1] + math.pi) % (2 * math.pi) - math.pi)
        if turn > math.radians(14):
            pieces.append((at, i))
            at = i
    pieces.append((at, len(heading)))
    made = []
    for first, last in pieces:
        run, ways = points[first:last + 1], heading[first:last]
        left, right = [], []
        for i, (x, y) in enumerate(run):
            a, b = ways[max(0, i - 1)], ways[min(i, len(ways) - 1)]
            way = a + ((b - a + math.pi) % (2 * math.pi) - math.pi) / 2
            left.append((x - r * math.sin(way), y + r * math.cos(way)))
            right.append((x + r * math.sin(way), y - r * math.cos(way)))
        cap = lambda x, y, way: [(x + r * math.cos(way + math.radians(d)), y + r * math.sin(way + math.radians(d))) for d in range(-75, 90, 15)]
        made.append([*right, *cap(*run[-1], ways[-1]), *reversed(left), *cap(*run[0], ways[0] + math.pi)])
    return made


def by_hand(paths, seed, share=1.0):
    """The paths as a hand writes them: wider, leaning, and drifting a little off the straight. The same every time."""
    made = []
    for n, path in enumerate(paths):
        one = [path[0]]
        for a, b in zip(path, path[1:]):  # a long stroke in short ones, so it can bend
            steps = max(1, round(math.hypot(b[0] - a[0], b[1] - a[1]) / 60))
            one += [(a[0] + (b[0] - a[0]) * i / steps, a[1] + (b[1] - a[1]) * i / steps) for i in range(1, steps + 1)]
        phase = seed * 1.7 + n * 2.3
        made.append([((x * 1.24 + 13 * math.sin(y / 190 + phase)) * share + y * share * .09, (y + 11 * math.sin(x / 120 + phase * 1.9)) * share) for x, y in one])
    return made


def wanted():
    import profiles
    core = profiles.CORE.read_text()
    return sorted(set().union(*(profiles.glyphs(core, font) for font in ('sublabel', 'headline', 'setpoint_digits'))) - set('♡♥❤'))


def build(style, pen, path, family='Line'):
    # Words are set close: the digits that must not move are the large ones.
    from fontTools.fontBuilder import FontBuilder
    from fontTools.pens.ttGlyphPen import TTGlyphPen
    shapes, names, glyphs, widths = drawn(), {}, {}, {}
    hand = family == 'Pen'
    if style != 'Digits':
        shapes['1'] = 90, [[(45, 0), (45, 700)]]

    def add(name, width, paths):
        pen_ = TTGlyphPen(None)
        for one in paths:
            for contour in outline([(x + SIDE + pen / 2, y * (H - pen) / H + pen / 2) for x, y in one], pen):
                # TrueType fills what turns clockwise.
                pen_.moveTo(tuple(round(v) for v in contour[-1]))
                for point in reversed(contour[:-1]):
                    pen_.lineTo(tuple(round(v) for v in point))
                pen_.closePath()
        glyphs[name], widths[name] = pen_.glyph(), round(width + 2 * SIDE + pen)
    add('.notdef', 300, [[(0, 0), (0, 700), (300, 700), (300, 0), (0, 0)]])
    for char in wanted():
        small = hand and char.isalpha() and char.upper() != char and char not in 'ßµ'
        capital = {'ı': 'I', 'ß': 'ß', 'µ': 'µ', 'ŀ': 'Ŀ', 'ÿ': 'Ÿ'}.get(char, char.upper())
        name = f'uni{ord(char if small else capital):04X}'
        if name not in glyphs:
            if capital in shapes:
                width, paths = shapes[capital]
            else:
                base, *marks = unicodedata.normalize('NFD', capital)
                width, paths = shapes[base]
                middle = {'\u0328': width - 90}
                paths = [*paths, *[[(x + middle.get(mark, width / 2), y) for x, y in one] for mark in marks for one in MARKS[mark]]]
            if hand:
                share = SMALL if small else 1.0
                # The hand leans: the width is of the letter at half its height.
                width, paths = width * 1.24 * share, [[(x - 32 * share, y) for x, y in one] for one in by_hand(paths, ord(capital) % 97, share)]
            add(name, width, paths)
        names[ord(char)] = name
    font = FontBuilder(1000, isTTF=True)
    font.setupGlyphOrder(list(glyphs))
    font.setupCharacterMap(names)
    font.setupGlyf(glyphs)
    font.setupHorizontalMetrics({name: (width, font.font['glyf'][name].xMin if glyphs[name].numberOfContours else 0) for name, width in widths.items()})
    font.setupHorizontalHeader(ascent=UP, descent=-DOWN)
    font.setupNameTable({'familyName': f'Tessera {family}', 'styleName': style, 'uniqueFontIdentifier': f'Tessera {family} {style}', 'fullName': f'Tessera {family} {style}',
                         'psName': f'Tessera{family}-{style}', 'version': 'Version 1.000'})
    font.setupOS2(sTypoAscender=UP, sTypoDescender=-DOWN, sTypoLineGap=0, usWinAscent=UP, usWinDescent=DOWN, sCapHeight=H, sxHeight=H)
    font.setupPost()
    font.font['head'].created = font.font['head'].modified = 3849984000  # one day, so the file is the same each time
    font.font.recalcTimestamp = False
    font.save(path)


# The theme each family is of.
THEMES = {'Line': 'synth', 'Pen': 'paper'}


def icons(path):
    """The icon font with an icon's outlined drawing at the code point of the filled one."""
    from fontTools.ttLib import TTFont
    font = TTFont(ROOT / 'fonts/materialdesignicons-webfont.ttf', recalcTimestamp=False)
    points = {name: int(icon[0], 16) for name, icon in json.loads((ROOT / 'screen_manager/app/mdi_icons.json').read_text())['icons'].items()}
    count = 0
    for table in font['cmap'].tables:
        for name, point in points.items():
            line = points.get(f'{name}-outline')
            if line in table.cmap and point in table.cmap:
                table.cmap[point] = table.cmap[line]
                count += 1
    # Only what a screen draws: the whole font is over a megabyte.
    from fontTools.subset import Options, Subsetter
    options = Options()
    options.notdef_outline = True
    keep = Subsetter(options)
    keep.populate(unicodes={int(code, 16) for code in re.findall(r'\\U000(F[0-9A-F]{4})', (ROOT / 'packages/core.yaml').read_text())})
    keep.subset(font)
    # The source writes the left edge of every icon as 0, whatever it is; saved anew that would move each icon narrower
    # than its square against its left edge.
    for name in font.getGlyphOrder():
        shape = font['glyf'][name]
        shape.recalcBounds(font['glyf'])
        font['hmtx'][name] = (font['hmtx'][name][0], shape.xMin)
    font.save(path)
    return count


def main():
    from theme_font import lacking, measures
    for family, style, pen in [('Line', *one) for one in WEIGHTS.items()] + [('Pen', *one) for one in PEN.items()]:
        path = ROOT / f'packages/themes/{THEMES[family]}/fonts/Tessera{family}-{style}.ttf'
        build(style, pen, path, family)
        print(path.relative_to(ROOT), path.stat().st_size, {name: round(value, 3) for name, value in measures(path).items()}, 'lacks', lacking(path))
    if '--icons' in sys.argv[1:]:
        path = ROOT / 'packages/themes/synth/fonts/TesseraLine-Icons.ttf'
        print(path.relative_to(ROOT), icons(path), 'outlined', path.stat().st_size)


if __name__ == '__main__':
    main()
