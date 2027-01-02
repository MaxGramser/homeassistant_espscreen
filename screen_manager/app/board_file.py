"""A board someone made themselves (docs/OWN_BOARDS.md): its description (`tessera-board.yaml`), its board file, and what
both may say.

The board file is written the way every file under packages/boards/ is, so a board that proves itself moves into the
project as it is. Outside the repository its includes (`!include ../hardware/esp32s3.yaml`) have no files beside them, so
`for_screen` writes them as one package from GitHub, in their own order: ESPHome merges them the same way.

What a board file may hold is a list, not a judgement: hardware blocks and Tessera's own parts. What runs code on the
machine that builds (a component from elsewhere, a build script, a file or a secret of the ESPHome folder) is refused.
What it does on the screen itself cannot be judged here: a lambda is C++ on a device in the owner's network, which is why
the editor says to take a board only from someone you trust.

Used by the app (own_boards.py) and by tools/own_board.py, which is the same check on the maker's own computer. Standard
library and PyYAML only. tests/test_own_boards.py.
"""
import re

import yaml

DESCRIPTION = 'tessera-board.yaml'
FORMAT = 1
# In front of the maker's id: what the screen reports as its board and what the app keeps it under, so a board of
# someone else never takes the name of one of Tessera's.
PREFIX = 'own-'
ENTRY = 'packages/own_board.yaml'
HOTSPOT = 'packages/features/hotspot.yaml'
FILE_MAX = 64 * 1024
LINES_MAX, LINE_MAX = 20, 200

ID = re.compile(r'[a-z][a-z0-9-]{1,23}')
VERSION = re.compile(r'\d+(\.\d+){0,2}')
FILE = re.compile(r'[A-Za-z0-9_-]+\.yaml')
# A part of Tessera, as a board file beside them includes it.
PART = re.compile(r'\.\./((?:hardware|looks|features)/(?:[A-Za-z0-9_-]+/)*(?:[A-Za-z0-9_-]|\$\{[A-Z][A-Z0-9_]*\})+\.yaml)')

# The blocks a board file may hold.
BLOCKS = frozenset('''packages substitutions esphome esp32 psram logger esp_ldo esp32_hosted flash_layout power_management
    i2c spi uart i2s_audio one_wire output light display touchscreen sensor binary_sensor text_sensor switch button number
    select datetime time script interval globals lvgl speaker microphone media_player audio_adc audio_dac esp_audio_stack
    esp_aec motion sd_card chip_link ch422g ch423 pca9554 pca6416a pcf8574 xl9535 tca9555 mcp23008 mcp23017 pi4ioe5v6408
    waveshare_io_ch32v003 sx1509 aw9523 axp2101 deep_sleep'''.split())
# Of these blocks only some lines: the rest reaches the machine that builds.
LINES_OF = {'esphome': {'min_version', 'on_boot', 'on_loop', 'on_shutdown'},
            'esp32': {'board', 'variant', 'flash_size', 'cpu_frequency', 'framework'}}
# Lines that name a file or an address, at any depth: what is built holds nothing of the machine that builds it.
OUTSIDE = {'file', 'files', 'path', 'includes', 'libraries', 'url', 'source', 'username', 'password'}
# `version` is part of the board: a chip newer than ESPHome's recommended ESP-IDF (the ESP32-S31 needs 6.1) names its release.
FRAMEWORK_LINES = {'type', 'version', 'sdkconfig_options', 'advanced'}
# C++ that reaches past the firmware into the machine that builds it (a file taken along by the compiler or the assembler).
# A guard against carelessness, no proof: whoever builds a board trusts its maker, and the editor says so.
BUILDER = re.compile(r'(?m)\b(?:__)?asm(?:__)?\b|^[ \t]*(?:#|%:)[ \t]*[a-z]')
TAGS = {'!lambda', '!extend', '!remove', '!include'}
# What the app writes itself, or what says which firmware this is.
KEPT = {'SCREEN_FIRMWARE_VERSION', 'GITHUB_REF', 'FONT_DIR', 'LANGUAGE', 'LVGL_ROTATION', 'CHIP_REVISION'}
# Blocks that Tessera's own tools read line by line (tools/profiles.py), so their first line is only their name.
HEADINGS = ('packages', 'substitutions', 'esp32')
NEEDED = ('PANEL_W', 'PANEL_H', 'DISPLAY_DPI', 'GRID_COLS', 'GRID_ROWS')


class BoardError(ValueError):
    """What is wrong with a board, in words for its maker."""


class Tagged:
    """A value with a tag of ESPHome's."""

    def __init__(self, tag, value):
        self.tag, self.value = tag, value


class Loader(yaml.SafeLoader):
    pass


def _tagged(loader, suffix, node):
    value = loader.construct_scalar(node) if isinstance(node, yaml.ScalarNode) else None
    return Tagged('!' + suffix, value)


Loader.add_multi_constructor('!', _tagged)


def read(text, what):
    if not isinstance(text, str) or len(text.encode()) > FILE_MAX:
        raise BoardError(f'{what} is larger than {FILE_MAX // 1024} KB')
    try:
        found = yaml.load(text, Loader=Loader)
    except yaml.YAMLError as error:
        mark = getattr(error, 'problem_mark', None)
        where = f' on line {mark.line + 1}' if mark else ''
        raise BoardError(f'{what} is no valid YAML{where}: {getattr(error, "problem", None) or "unreadable"}') from None
    except (ValueError, RecursionError) as error:   # a date that does not exist, brackets thousands deep
        why = 'nested too deep' if isinstance(error, RecursionError) else error
        raise BoardError(f'{what} is no valid YAML: {why}') from None
    if not isinstance(found, dict):
        raise BoardError(f'{what} is empty')
    return found


# ----- The description

def _words(raw, key, most=60, needed=True):
    value = raw.get(key)
    if value is None and not needed:
        return ''
    if not isinstance(value, (str, int, float)) or not str(value).strip() or len(str(value)) > most or '\n' in str(value).strip():
        raise BoardError(f'{DESCRIPTION}: {key} is a line of at most {most} characters')
    return str(value).strip()


def _lines(raw, key):
    """A list that must be there, also when it is empty: a maker who leaves out what does not work has not said there is
    nothing."""
    found = raw.get(key)
    if key not in raw or not (found is None or isinstance(found, list)) or len(found or []) > LINES_MAX:
        raise BoardError(f'{DESCRIPTION}: {key} is a list of at most {LINES_MAX} lines; write [] when there is nothing')
    out = []
    for item in found or []:
        # "Sound: no driver yet" reads as a mapping in YAML; it is the same line.
        if isinstance(item, dict) and len(item) == 1:
            (what, why), = item.items()
            item = f'{what}: {why}'
        if not isinstance(item, str) or not item.strip() or len(item) > LINE_MAX:
            raise BoardError(f'{DESCRIPTION}: a line of {key} is text of at most {LINE_MAX} characters')
        out.append(' '.join(item.split()))
    return out


def description(text):
    """What `tessera-board.yaml` says, checked."""
    raw = read(text, DESCRIPTION)
    if raw.get('tessera_board') != FORMAT:
        raise BoardError(f'{DESCRIPTION}: tessera_board is {FORMAT}')
    known = {'tessera_board', 'id', 'name', 'model', 'maker', 'version', 'file', 'works', 'does_not_work', 'not_tested', 'choices'}
    if unknown := sorted(str(key) for key in set(raw) - known):
        raise BoardError(f'{DESCRIPTION}: {", ".join(unknown)} is not one of its lines')
    ident = raw.get('id')
    if not isinstance(ident, str) or not ID.fullmatch(ident):
        raise BoardError(f'{DESCRIPTION}: id is lower case letters, digits and dashes, 2 to 24 of them, a letter first')
    version, file = _words(raw, 'version', 20), raw.get('file', 'board.yaml')
    if not VERSION.fullmatch(version):
        raise BoardError(f'{DESCRIPTION}: version is a number such as "1.0"')
    if not isinstance(file, str) or not FILE.fullmatch(file) or file == DESCRIPTION:
        raise BoardError(f'{DESCRIPTION}: file is the name of the board file beside it')
    choices = raw.get('choices') or {}
    if not isinstance(choices, dict) or not all(
            re.fullmatch(r'[A-Z][A-Z0-9_]{0,40}', str(key)) and isinstance(options, list)
            and all(re.fullmatch(r'[A-Za-z0-9_. -]{1,40}', str(option)) for option in options) for key, options in choices.items()):
        raise BoardError(f'{DESCRIPTION}: choices is a substitution of the board file with its values')
    if set(choices) & (KEPT | {'BOARD_ID', 'DEVICE_NAME', 'DEVICE_FRIENDLY_NAME'}):
        raise BoardError(f'{DESCRIPTION}: choices names a line Tessera writes itself')
    return {'id': ident, 'key': PREFIX + ident, 'name': _words(raw, 'name', 40), 'model': _words(raw, 'model'),
            'maker': _words(raw, 'maker', 40), 'version': version, 'file': file,
            'choices': {str(key): [str(option) for option in options] for key, options in choices.items()},
            'works': _lines(raw, 'works'), 'does_not_work': _lines(raw, 'does_not_work'), 'not_tested': _lines(raw, 'not_tested')}


# ----- The board file

def _tags(value, path=()):
    if isinstance(value, Tagged):
        yield path, value
    elif isinstance(value, dict):
        for key, item in value.items():
            if isinstance(key, Tagged):
                yield path, key
            yield from _tags(item, (*path, key if isinstance(key, str) else '?'))
    elif isinstance(value, list):
        for item in value:
            yield from _tags(item, path)


def _keys(value):
    if isinstance(value, dict):
        for key, item in value.items():
            yield key
            yield from _keys(item)
    elif isinstance(value, list):
        for item in value:
            yield from _keys(item)


def _strings(value):
    if isinstance(value, Tagged):
        value = value.value
    if isinstance(value, str):
        yield value
    elif isinstance(value, dict):
        for item in value.values():
            yield from _strings(item)
    elif isinstance(value, list):
        for item in value:
            yield from _strings(item)


def _only(block, lines, name):
    if not isinstance(block, dict):
        raise BoardError(f'{name}: is written out in the board file, line by line')
    if extra := sorted(str(key) for key in set(block) - lines):
        raise BoardError(f'{name}: {", ".join(extra)} is not allowed in a board of your own')


def parts(data):
    """The parts of Tessera a board file includes, as {name: path under packages/}, in its order."""
    packages = data.get('packages')
    if not isinstance(packages, dict) or not packages:
        raise BoardError('the board file has no packages: with Tessera\'s own parts')
    found = {}
    for name, item in packages.items():
        path = PART.fullmatch(item.value or '') if isinstance(item, Tagged) and item.tag == '!include' else None
        if not path:
            raise BoardError(f'packages: {name} is not an include of ../hardware/, ../looks/ or ../features/')
        found[name] = path[1]
    return found


def check(text):
    """The board file read and held to what a board may say; BoardError with the first thing that is wrong."""
    data = read(text, 'the board file')
    if extra := sorted(str(key) for key in set(data) - BLOCKS):
        raise BoardError(f'{", ".join(extra)}: is not allowed in a board of your own')
    for name in HEADINGS:
        if name in data and not re.search(rf'(?m)^{name}:$', text.replace('\r\n', '\n')):
            raise BoardError(f'{name}: stands alone on its line, with nothing behind it (no remark, no space) and its lines below it')
    parts(data)
    for path, tag in _tags(data):
        if tag.tag not in TAGS or (tag.tag == '!include' and path[:1] != ('packages',)):
            raise BoardError(f'{".".join(path) or "the board file"}: {tag.tag} is not allowed in a board of your own')
    if outside := sorted({key for key in _keys({k: v for k, v in data.items() if k not in ('packages', 'substitutions')})
                          if isinstance(key, str) and key in OUTSIDE}):
        raise BoardError(f'{", ".join(outside)}: a board of your own reads no files and fetches nothing')
    if any(BUILDER.search(line.replace('\\\n', '')) for line in _strings(data)):
        raise BoardError('a lambda with # lines or asm is not allowed in a board of your own')
    for name, lines in LINES_OF.items():
        if name in data:
            _only(data[name], lines, name)
    framework = (data.get('esp32') or {}).get('framework')
    if framework is not None:
        _only(framework, FRAMEWORK_LINES, 'esp32: framework')
    values = data.get('substitutions')
    if not isinstance(values, dict):
        raise BoardError('the board file has no substitutions:')
    # A part chosen by a value stays one of Tessera's: a plain word, never a way to another folder.
    for name in {name for path in parts(data).values() for name in re.findall(r'\$\{(\w+)\}', path)} & set(values):
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,40}', str(values[name])):
            raise BoardError(f'substitutions: {name} is one word, as it names a part')
    if missing := [key for key in NEEDED if key not in values]:
        raise BoardError(f'substitutions: {", ".join(missing)} is missing')
    if kept := sorted(set(values) & KEPT):
        raise BoardError(f'substitutions: {", ".join(kept)} is written by Tessera itself')
    return data


def for_screen(text, repo, hotspot=True):
    """The board file as a screen builds from it, beside the screen's own YAML: its parts as one package from GitHub, from
    the branch or release the screen builds from (GITHUB_REF, which the app moves with its own). `hotspot`: whether the
    board has room for the Wi-Fi fallback hotspot, whose part comes with it."""
    files = [f'packages/{path}' for path in parts(check(text)).values()] + ([HOTSPOT] if hotspot else [])
    lines = text.replace('\r\n', '\n').split('\n')
    start = next(at for at, line in enumerate(lines) if re.match(r'packages:\s*(#.*)?$', line))
    end = next((at for at in range(start + 1, len(lines)) if re.match(r'[^\s#]', lines[at])), len(lines))
    block = ['packages:', '  tessera:', f'    url: {repo}', '    ref: ${GITHUB_REF}', '    refresh: 0s', '    files:',
             *(f'      - {file}' for file in files), '']
    return '\n'.join([*lines[:start], *block, *lines[end:]]).rstrip('\n') + '\n'
