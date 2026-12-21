"""A theme: one file that says how a screen looks (docs/THEMES.md), turned into what the firmware is built with.

`smart_display: theme:` holds four layers: the base (colours, corners, lines, strengths), `parts` (what a thing is made of
in each of its states), `tiles` (where a tile's icon, name and value stand) and `drawings` (which form a slider, a switch,
a dial, a graph, a button and the page are drawn in). A name it can set is a name theme.h or theme_design.h has: this file
reads them there, so a new role or a new shape is in every theme's reach without a line here. A value the standard theme
has already is left out, so a screen with the standard theme is built exactly as one with none.

The theme's fonts are no part of this block: they are the THEME_FONT substitutions the shared core builds its fonts from.
"""
import json
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROUND = 0x7FFF  # LV_RADIUS_CIRCLE, theme::ROUND
LINES = {'card': 1, 'key': 1, 'part': 0, 'bar': 1}  # theme_design.h's defaults (tests/test_theme_design.py)
PERCENTS = {'strokes': 'THEME_STROKE', 'tints': 'THEME_TINT', 'graph_fill': 'THEME_GRAPH_FILL'}
HEX = r'0x([0-9A-Fa-f]{6})'
TONES = ('STANDARD', 'NONE', 'STATE', 'ROLE', 'OWN', 'CONTRAST')  # theme_design.h, Tone::From, in its order
THINGS = ('', 'icon', 'name', 'value')                             # theme_design.h, Place::What, in its order
WRITTEN = ('name', 'value')                                        # parts that are words: an ink and nothing else
STANDARD = 'standard'


class ThemeError(ValueError):
    """What is wrong with a theme, in words its writer can use."""


def standard(folder=HERE):
    """The standard theme as theme.h and theme_design.h write it: what a theme can name, and what each name is there.
    The app has this file without the headers beside it, and their contents as data (tools/generate_theme_data.py)."""
    if not (folder / 'theme.h').is_file():
        kept = json.loads((folder / 'theme_data.json').read_text())['standard']
        whole = lambda values: {name: tuple(value) if isinstance(value, list) else value for name, value in values.items()}
        return {part: whole(values) if isinstance(values, dict) else values for part, values in kept.items()}
    text = (folder / 'theme.h').read_text()
    pair = lambda a, b: (int(a, 16), int(b, 16))
    states = text[text.index('namespace ha {'):text.index('}  // namespace ha\n')]
    design = (folder / 'theme_design.h').read_text()
    shapes = re.search(r'enum class Shape : uint8_t \{(.*?)\n  COUNT', design, re.S)[1]

    def table(name):
        return re.search(rf'inline constexpr \w+ {name}\[\w*\] = \{{\n(.*?)\n\}};', text, re.S)[1]
    return {
        'colors': {name.lower(): pair(a, b) for name, a, b in re.findall(rf'/\* (\w+) \*/\s+\{{{HEX}, {HEX}\}}', table('ROLES'))},
        'states': {name.lower(): int(a, 16) for name, a in re.findall(rf'([A-Z_]+) = state_color\({HEX}\)', states)},
        'cards': {name: pair(a, b) for name, a, b in re.findall(rf'\{{"(\w+)", {HEX}, {HEX}\}}', table('SWATCHES'))},
        'keys': {name: pair(a, b) for name, a, b in re.findall(rf'\{{"(\w+)", {HEX}, {HEX}\}}', table('KEY_SWATCHES'))},
        'corners': re.findall(r'(?m)^  (\w+),', shapes),
        'parts': re.findall(r'(?m)^  (\w+),', re.search(r'enum class Part : uint8_t \{(.*?)\n  COUNT', design, re.S)[1]),
        'tiles': re.findall(r'(?m)^  (\w+),', re.search(r'enum class Form : uint8_t \{(.*?)\n  COUNT', design, re.S)[1]),
        # The first form of each is the standard theme's.
        'drawings': {name.lower(): forms.split(', ') for name, forms in re.findall(r'enum class (\w+)Form : uint8_t \{ (.*?) \};', design)},
    }


def color(value, where):
    """0xRRGGBB, as YAML reads it (a number), or "#RRGGBB" in quotes."""
    if isinstance(value, str):
        match = re.fullmatch(r'(?:#|0x)([0-9A-Fa-f]{6})', value.strip())
        value = int(match[1], 16) if match else None
    if isinstance(value, bool) or not isinstance(value, int) or not 0 <= value <= 0xFFFFFF:
        raise ThemeError(f'{where}: expected a colour such as "#1B1B1B" or 0x1B1B1B')
    return value


def _pair(value, where, what):
    """Two colours, or one for both: "#FFFFFF #1C1C1C". One text and not a list, because ESPHome puts the lists of two
    packages behind each other, and a theme on top of the standard one replaces its values."""
    if isinstance(value, str) and len(value.split()) > 1:
        value = value.split()
    if isinstance(value, (list, tuple)):
        if len(value) != 2:
            raise ThemeError(f'{where}: expected one colour, or two: "{what}"')
        return color(value[0], where), color(value[1], where)
    one = color(value, where)
    return one, one


def _whole(value, where, low, high, unit=''):
    text = str(value).strip()
    if unit and text.endswith(unit):
        text = text[:-len(unit)].strip()
    if isinstance(value, bool) or not re.fullmatch(r'\d+', text) or not low <= int(text) <= high:
        raise ThemeError(f'{where}: expected a whole number from {low} to {high}{unit}')
    return int(text)


def _one_of(value, where, names):
    if value not in names:
        raise ThemeError(f'{where}: "{value}" is none of {", ".join(names)}')
    return value


def _named(block, where, names, what):
    if block is None:
        return {}
    if not isinstance(block, dict):
        raise ThemeError(f'{where}: expected a name and a value on each line')
    for name in block:
        if str(name) == 'False' and 'off' in names:
            raise ThemeError(f'{where}: write "off" in quotes, YAML reads it as false without them')
        if name not in names:
            import difflib
            near = difflib.get_close_matches(str(name), names, 3)
            raise ThemeError(f'{where}: there is no {what} "{name}"' + (f'; did you mean {" or ".join(near)}?' if near else ''))
    return block


def _tone(value, where, roles):
    """A colour of a rule: (from, role, share, light, dark), as theme_design.h's Tone. `none`; `state` for the colour of the
    state; `contrast` for black or white, whichever reads there; a role's name; or colours of its own. A share after it
    (`state 30%`) lays that much of it over what is under it."""
    if value == STANDARD:
        return 0, 0, 100, 0, 0
    words, share = str(value).split() if isinstance(value, str) else [value], 100
    if value is False:
        words = ['off']
    if len(words) > 1 and str(words[-1]).endswith('%'):
        share = _whole(words.pop(), where, 0, 100, '%')
    if len(words) == 1 and words[0] in ('none', 'state', 'contrast'):
        return TONES.index(words[0].upper()), 0, share, 0, 0
    if len(words) == 1 and words[0] in roles:
        return TONES.index('ROLE'), list(roles).index(words[0]), share, 0, 0
    if all(isinstance(word, int) or str(word)[:1] == '#' or str(word)[:2] == '0x' for word in words):
        return (TONES.index('OWN'), 0, share, *_pair(words if len(words) > 1 else words[0], where, 'light look, dark look'))
    import difflib
    near = difflib.get_close_matches(str(words[0]), ['none', 'state', 'contrast', *roles], 3)
    raise ThemeError(f'{where}: "{value}" is no colour: none, state, contrast, a colour of the theme by its name, or "#RRGGBB"'
                     + (f'; did you mean {" or ".join(near)}?' if near else ''))


def _parts(block, own):
    """{(part, state): (ground, ink, line, width)}. A part's own lines hold in every state; what stands under `on` or
    `pressed` goes over them, as a style sheet's states do."""
    out = {}
    for part, rules in _named(block, 'parts', own['parts'], 'part').items():
        # YAML reads a bare `on` as true.
        rules = {('on' if str(name) == 'True' else name): value for name, value in (rules or {}).items()} if isinstance(rules, dict) else rules
        values = ('ink',) if part in WRITTEN else ('ground', 'ink', 'line', 'width')
        rules = _named(rules, f'parts: {part}', values + (('on',) if part in WRITTEN else ('on', 'pressed')), 'value')
        rest = {name: value for name, value in rules.items() if name in values}
        states = {'rest': rest, 'on': {**rest, **_named(rules.get('on'), f'parts: {part}: on', values, 'value')}}
        pressed = _named(rules.get('pressed'), f'parts: {part}: pressed', values, 'value')
        if part not in WRITTEN and (pressed or rest.get('ground', STANDARD) != STANDARD):
            states['pressed'] = {'ground': 'key_pressed', **pressed}  # what gives way under a finger always shows it
        for state, given in states.items():
            where = f'parts: {part}' + ('' if state == 'rest' else f': {state}')
            rule = (*(_tone(given.get(name, STANDARD), f'{where}: {name}', own['colors']) for name in ('ground', 'ink', 'line')),
                    _whole(given['width'], f'{where}: width', 0, 12) if given.get('width', STANDARD) != STANDARD else -1)
            if rule != ((0, 0, 100, 0, 0),) * 3 + (-1,):
                out[part, state] = rule
    return out


def _arranged(value, where):
    """A tile's things in their places, as the numbers theme_design.h's place_of() reads: "name > icon // value++". Read as
    lines of writing: `/` starts the next row, `//` one as far down as there is room, `>` sends what follows it to the right
    end, and a `+` behind a thing makes it a step larger, `++` as large as its room lets it be."""
    if value == STANDARD:
        return None
    codes, seen, row, apart, right = [], [], True, False, False
    for word in re.sub(r'(//|/|>)', r' \1 ', str(value)).replace('/  /', '//').split():
        if word in ('/', '//'):
            if row:
                raise ThemeError(f'{where}: "{value}" has an empty row')
            row, apart, right = True, word == '//', False
            continue
        if word == '>':
            right = True
            continue
        match = re.fullmatch(r'(icon|name|value)(\+{0,2})', word)
        if not match:
            raise ThemeError(f'{where}: "{word}" is none of icon, name, value, >, / and //')
        if match[1] in seen:
            raise ThemeError(f'{where}: {match[1]} stands in it twice')
        seen.append(match[1])
        codes.append(THINGS.index(match[1]) | (9 if match[2] == '++' else len(match[2])) << 2 | right << 6 | row << 7 | apart << 8)
        row = apart = right = False
    if not {'name', 'value'} <= set(seen):
        raise ThemeError(f'{where}: a tile always says its name and its value; only the icon can be left out')
    return codes + [0] * (3 - len(codes))


def _forms(block, own):
    """{drawing: (its form, the form where the theme's own drawing cannot run)}."""
    out = {}
    for name, value in _named(block, 'drawings', own['drawings'], 'drawing').items():
        words = str(value).split()
        forms = own['drawings'][name]
        for word in words:
            _one_of(word, f'drawings: {name}', forms)
        if not words or len(words) > 2 or (len(words) == 2 and (words[0] != 'own' or words[1] == 'own')):
            raise ThemeError(f'drawings: {name}: one form, or "own" and the form the editor shows for it, such as "own {forms[1]}"')
        out[name] = (words[0], words[-1] if words[-1] != 'own' else forms[0])
    return out


# What a theme's file says beside its block: its fonts and what they measure (packages/themes/standard/theme.yaml).
FONTS = ('THEME_FONT', 'THEME_FONT_TEXT', 'THEME_FONT_STRONG', 'THEME_FONT_BOLD', 'THEME_FONT_DIGITS', 'THEME_FONT_ICONS')
FIGURES = ('THEME_DIGIT_H', 'THEME_HOURS_W', 'THEME_TIME_W', 'THEME_CAPITAL_H', 'THEME_TAIL_H')
SIZES = ('THEME_NAME_SIZE', 'THEME_TEXT_SIZE', 'THEME_ICON_SIZE')
# A plugin's theme brings its fonts itself, in its folder: THEME_DIR is where that is (docs/PLUGINS.md, "A theme").
OWN_FONT = re.compile(r'\$\{THEME_DIR\}/(fonts/[A-Za-z0-9][A-Za-z0-9_.-]{0,80}\.(?:ttf|otf))')
# And a drawing of its own as well.
OWN_DRAWINGS = re.compile(r'\$\{THEME_DIR\}/[a-z0-9_]{1,40}\.h')


def words(parsed):
    """A theme's file with its keys as they are written: YAML reads the word `on` as true, and JSON writes that as "true"."""
    if isinstance(parsed, dict):
        return {'on' if name is True or name == 'true' else name: words(value) for name, value in parsed.items()}
    return [words(value) for value in parsed] if isinstance(parsed, list) else parsed


def document(parsed, own=None):
    """The file of a theme that comes from somewhere else (a plugin): (its substitutions, its block), checked to be a
    theme and nothing more, since the file is a package of the screen's build. Raises ThemeError."""
    parsed = _named(words(parsed), 'the file', ('substitutions', 'smart_display'), 'part of a theme')
    given = _named(parsed.get('substitutions'), 'substitutions', FONTS + FIGURES + SIZES, 'part of a theme')
    block = _named(parsed.get('smart_display'), 'smart_display', ('theme',), 'part of a theme').get('theme') or {}
    for name in FONTS:
        if given.get(name) and not OWN_FONT.fullmatch(str(given[name])):
            raise ThemeError(f'{name}: a font of the plugin itself, such as "${{THEME_DIR}}/fonts/Example.ttf"')
    for name in FIGURES:
        if name in given:
            try:
                # Letters without a tail (small capitals) have none to measure.
                fine = (0 if name == 'THEME_TAIL_H' else 0.05) <= float(given[name]) <= 10
            except (TypeError, ValueError):
                fine = False
            if not fine:
                raise ThemeError(f'{name}: a part of the font size, such as "0.71" (tools/theme_font.py prints it)')
    for name in SIZES:
        if name in given:
            try:
                fine = 0.6 <= float(given[name]) <= 1.6
            except (TypeError, ValueError):
                fine = False
            if not fine:
                raise ThemeError(f'{name}: a share of the standard size from "0.6" to "1.6"')
    if any(given.get(name) for name in FONTS if name != 'THEME_FONT_ICONS') and not all(name in given for name in FIGURES):
        raise ThemeError(f'substitutions: a theme with a font of its own says what it measures: {", ".join(FIGURES)} '
                         '(tools/theme_font.py prints them)')
    if (drawn := read(block, own)['own_drawings']) and not OWN_DRAWINGS.fullmatch(str(drawn)):
        raise ThemeError('own_drawings: a file of the plugin itself, "${THEME_DIR}/drawings.h"')
    return {name: str(value) for name, value in given.items()}, block


def read(theme, own=None):
    """A theme's block checked and with every value in one form; raises ThemeError with what is wrong."""
    own = own or standard()
    theme = _named(theme, 'theme', ('colors', 'states', 'cards', 'keys', 'corners', 'lines', 'parts', 'tiles', 'drawings', 'own_drawings', *PERCENTS), 'part')
    out = {
        'colors': {name: _pair(value, f'colors: {name}', 'light look, dark look')
                   for name, value in _named(theme.get('colors'), 'colors', own['colors'], 'colour').items()},
        'states': {name: color(value, f'states: {name}')
                   for name, value in _named(theme.get('states'), 'states', own['states'], 'state colour').items()},
        'cards': {name: _pair(value, f'cards: {name}', 'on a light card, on a dark card')
                  for name, value in _named(theme.get('cards'), 'cards', own['cards'], 'card colour').items()},
        'keys': {},
        'corners': {},
        'lines': {name: _whole(value, f'lines: {name}', 0, 12)
                  for name, value in _named(theme.get('lines'), 'lines', LINES, 'line').items()},
        'parts': _parts(theme.get('parts'), own),
        'tiles': {form: codes for form, value in _named(theme.get('tiles'), 'tiles', own['tiles'], 'form of a tile').items()
                  if (codes := _arranged(value, f'tiles: {form}'))},
        'drawings': _forms(theme.get('drawings'), own),
        'own_drawings': theme.get('own_drawings') or '',
    }
    for name, value in _named(theme.get('keys'), 'keys', own['keys'], 'key colour').items():
        words = value if isinstance(value, (list, tuple)) or len(str(value).split()) > 1 else (value, own['keys'][name][1])
        out['keys'][name] = _pair(words, f'keys: {name}', 'the key, the words on it')
    for name, value in _named(theme.get('corners'), 'corners', own['corners'], 'shape').items():
        if value != 'standard':
            out['corners'][name] = ROUND if value == 'round' else _whole(value, f'corners: {name}', 0, 200)
    for name in PERCENTS:
        out[name] = _whole(theme.get(name, 100), name, 0, 300, '%')
    if (any(form == 'own' for form, _ in out['drawings'].values())) != bool(out['own_drawings']):
        raise ThemeError('drawings: a form called own is drawn by the file own_drawings names, such as "${THEME_DIR}/drawings.h"')
    # A state's colour is translated once on its way in, and a colour that is translated must not come out as another
    # state's own: it would be translated again wherever a colour passes twice.
    moved = {own['states'][name]: value for name, value in out['states'].items() if own['states'][name] != value}
    for name, value in out['states'].items():
        if value in moved and own['states'][name] != value:
            other = next(n for n, v in own['states'].items() if v == value)
            raise ThemeError(f'states: {name} is given the standard colour of {other}, which this theme changes too; '
                             f'take a value one step beside it')
    return out


def defines(theme, own=None):
    """[(define, value)] of a theme's block, only for what differs from the standard. `NAME(X)` is a list the C++ walks."""
    own = own or standard()
    theme = read(theme, own)
    hexed = lambda values: ', '.join(f'0x{value:06X}' for value in values)
    found = []

    def listed(define, rows):
        if rows:
            found.append((f'{define}(X)', ' '.join(f'X({row})' for row in rows)))
    listed('THEME_COLORS', [f'{name.upper()}, {hexed(value)}' for name, value in theme['colors'].items() if value != own['colors'][name]])
    listed('THEME_STATES', list(dict.fromkeys(hexed((own['states'][name], value)) for name, value in theme['states'].items()
                                              if value != own['states'][name])))
    listed('THEME_CARDS', [f'"{name}", {hexed(value)}' for name, value in theme['cards'].items() if value != own['cards'][name]])
    listed('THEME_KEYS', [f'"{name}", {hexed(value)}' for name, value in theme['keys'].items() if value != own['keys'][name]])
    listed('THEME_SHAPES', [f'{name}, {value}' for name, value in theme['corners'].items()])
    found += [(f'THEME_LINE_{name.upper()}', str(value)) for name, value in theme['lines'].items() if value != LINES[name]]
    found += [(define, str(theme[name])) for name, define in PERCENTS.items() if theme[name] != 100]
    listed('THEME_PARTS', [', '.join(str(value) for value in (part, state, *(f'0x{n:06X}' if at > 2 else n for tone in rule[:3] for at, n in enumerate(tone)), rule[3]))
                           for (part, state), rule in theme['parts'].items()])
    listed('THEME_TILES', [f'{form}, {", ".join(str(code) for code in codes)}' for form, codes in theme['tiles'].items()])
    listed('THEME_DRAWINGS', [f'{name}, {name.capitalize()}Form, {form}' for name, (form, _) in theme['drawings'].items() if form != own['drawings'][name][0]])
    if theme['own_drawings']:
        found.append(('THEME_OWN_DRAWINGS', '1'))
        found += [(f'THEME_OWN_{name.upper()}', '1') for name, (form, _) in theme['drawings'].items() if form == 'own']
    return found


def live(theme, own=None):
    """The same for a program that takes its theme while it runs (theme_live.h): every name as the number it has there,
    so the editor's preview needs no list of names. Only what differs from the standard, as defines()."""
    own = own or standard()
    theme = read(theme, own)
    place = {part: {name: at for at, name in enumerate(own[part])} for part in ('colors', 'cards', 'keys', 'corners', 'parts', 'tiles')}
    changed = lambda part: [[place[part][name], *value] for name, value in theme[part].items() if value != own[part][name]]
    return {
        'colors': changed('colors'), 'cards': changed('cards'), 'keys': changed('keys'),
        'states': sorted({(own['states'][name], value) for name, value in theme['states'].items() if value != own['states'][name]}),
        'corners': [[place['corners'][name], value] for name, value in theme['corners'].items()],
        'lines': [theme['lines'].get(name, LINES[name]) for name in LINES],
        **{name: theme[name] for name in PERCENTS},
        'parts': [[place['parts'][part], ('rest', 'on', 'pressed').index(state), *(n for tone in rule[:3] for n in tone), rule[3]]
                  for (part, state), rule in theme['parts'].items()],
        'tiles': [[place['tiles'][form], *codes] for form, codes in theme['tiles'].items()],
        'drawings': [own['drawings'][name].index(theme['drawings'].get(name, (forms[0],) * 2)[1]) for name, forms in own['drawings'].items()],
    }


def header(theme, own=None):
    """The same as the text of a header, for a build that is no ESPHome build (the tests)."""
    return ''.join(f'#define {name} {value}\n' for name, value in defines(theme, own))
