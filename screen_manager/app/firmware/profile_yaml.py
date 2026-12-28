"""A screen's own YAML, read without resolving its tags and changed on one line at a time.

The file is its owner's: this app adds or changes a line and never writes the YAML anew, so comments, order and quotes stay.
`ProfileText` holds the text beside what it says, and takes a change only when the changed text reads exactly as was meant:
an edit that would touch anything else is dropped. tests/test_language_region.py, tests/test_flash_layout.py,
tests/test_dev_channel.py, tests/test_wifi_hotspot.py."""
import re

import yaml

import atomic
from board_file import ENTRY
from core import REPO


class LenientLoader(yaml.CSafeLoader if getattr(yaml, '__with_libyaml__', False) else yaml.SafeLoader):
    """Reads profile metadata without resolving !secret or !include."""
LenientLoader.add_multi_constructor('!', lambda loader, suffix, node: None)


def read_yaml(text):
    return yaml.load(text, Loader=LenientLoader)


def mapping(data, key):
    """The mapping `data` holds under `key`, or an empty one."""
    value = data.get(key) if isinstance(data, dict) else None
    return value if isinstance(value, dict) else {}


def whole(value):
    """A whole number written as one or as text, or None."""
    return int(value) if isinstance(value, (int, str)) and re.fullmatch(r'\s*-?\d+\s*', str(value)) else None


def profile_meta(text):
    """What the app wants to know of a profile, or None when it has no esphome block: its ESPHome name (`node`) and
    friendly name, whether it is one of this project's (`screen`), its API key, and what it was built with."""
    data = read_yaml(text)
    block = data.get('esphome') if isinstance(data, dict) else None
    if not isinstance(block, dict):
        return None
    substitutions = mapping(data, 'substitutions')

    def resolve(value):
        if isinstance(value, str) and value.startswith('${') and value.endswith('}'):
            value = substitutions.get(value[2:-1])
        return value if isinstance(value, str) else None

    # 'screen': the profile pulls this project's board package, so it is one of ours (not any ESPHome device).
    ours = [entry for entry in mapping(data, 'packages').values() if isinstance(entry, dict) and REPO in str(entry.get('url', ''))]
    key = mapping(mapping(data, 'api'), 'encryption').get('key')
    return {'node': resolve(block.get('name')), 'friendly': resolve(block.get('friendly_name')),
            'screen': bool(ours), 'api_key': key if isinstance(key, str) else None, 'package': board_package(ours, substitutions),
            # The angle it was built at (app 0.2.107), which says which way the screen hangs: only a screen standing up
            # carries the line, so nothing here means the board file's own default, lying down. A profile that writes it
            # as ${SOMETHING} is left to the board file as well, because only the build can resolve that.
            'rotation': whole(substitutions.get('LVGL_ROTATION')), 'built_grid': built_grid(substitutions)}


def board_package(entries, substitutions):
    """The board package a profile builds from ("packages/guition.yaml"): what the screen looks like follows from it
    (core.SHAPES), so the editor draws the right screen before it has ever been flashed.
    A board someone added (docs/OWN_BOARDS.md) builds from the entry all of those share: its key is the YAML's BOARD_ID."""
    for entry in entries:
        files = entry.get('files')
        first = files[0] if isinstance(files, list) and files else files
        if isinstance(first, str):
            return substitutions.get('BOARD_ID') if first == ENTRY else first
    return None


def built_grid(substitutions):
    """The grid a profile was built with (rows since app 0.4.31, columns and rows either way since app 0.4.85): only a
    screen built with another grid than its board file's carries the lines, so nothing here means the board's own grid. The
    grid it starts with: a screen that takes another (firmware 0.53.0+) says the one it runs on itself."""
    counts = {name: whole(substitutions.get(key)) for name, key in (
        ('columns', 'GRID_COLS'), ('rows', 'GRID_ROWS'),
        ('columns_portrait', 'GRID_COLS_PORTRAIT'), ('rows_portrait', 'GRID_ROWS_PORTRAIT'))}
    return {name: count for name, count in counts.items() if count and count > 0}


def esphome_ota(data):
    """The `platform: esphome` items of a profile's `ota:`."""
    ota = data.get('ota') if isinstance(data, dict) else None
    return [item for item in ota if isinstance(item, dict) and item.get('platform') == 'esphome'] if isinstance(ota, list) else []


class ProfileText:
    """A profile's text (`text`, always with \\n and one at its end) and what it says (`data`)."""

    def __init__(self, path):
        raw = path.read_bytes().decode('utf-8')
        self.path, self.newline = path, '\r\n' if '\r\n' in raw else '\n'
        text = raw.replace('\r\n', '\n')
        self.text = text if text.endswith('\n') else text + '\n'
        self.data = read_yaml(self.text)

    def take(self, texts, expected):
        """Take the first of `texts` that reads as `expected`; False when none does."""
        for text in texts:
            if read_yaml(text) == expected:
                self.text, self.data = text, expected
                return True
        return False

    def save(self):
        atomic.write_text(self.path, self.text.replace('\n', self.newline))

    def block(self, key):
        """The match of a top-level `key:` with the indented and blank lines under it (group 1), or None."""
        return re.search(rf'(?m)^{key}:[ \t]*(?:#.*)?\n((?:[ \t]+.*\n|[ \t]*\n)*)', self.text)

    def with_substitution(self, key, value):
        """The text with one substitution changed or added, or None when its block is no plain one."""
        text, line = self.text, f'{key}: {value}'
        block = re.search(r'(?m)^substitutions:[ \t]*(?:#.*)?\n', text)
        if not block:
            if 'substitutions' in self.data:
                return None
            # After the comments (and a document start) at the top of the file.
            head = re.match(r'(?:(?:#.*|[ \t]*|---[ \t]*)\n)*', text)
            return text[:head.end()] + f'substitutions:\n  {line}\n\n' + text[head.end():]
        # The block: indented lines, blank ones and comments, up to the next key at the start of a line.
        body = re.compile(r'(?:(?:[ \t]+.*|[ \t]*|#.*)\n)*').match(text, block.end())
        indent = re.search(r'(?m)^([ \t]+)\S', body[0])
        indent = indent[1] if indent else '  '
        current = re.search(rf'(?m)^[ \t]+["\']?{re.escape(key)}["\']?[ \t]*:.*$', body[0])
        if current:
            lines = body[0][:current.start()] + indent + line + body[0][current.end():]
        else:
            lines = indent + line + '\n' + body[0]
        return text[:body.start()] + lines + text[body.end():]

    def without_hotspot(self):
        """The text without `captive_portal:` and the `ap:` of `wifi:`."""
        # `captive_portal:` at the start of a line, with whatever is indented under it.
        text = re.sub(r'(?m)^captive_portal:.*\n(?:[ \t]+\S.*\n)*', '', self.text, count=1)
        # `ap:` inside the top-level wifi block, with every line indented deeper than it.
        block = re.search(r'(?m)^wifi:[ \t]*(?:#.*)?\n((?:[ \t]+.*\n|[ \t]*\n)*)', text)
        ap = re.search(r'(?m)^([ \t]+)ap:.*\n', block[1]) if block else None
        if not ap:
            return text
        deeper = re.compile(rf'(?:{re.escape(ap[1])}[ \t]+\S.*\n|[ \t]*\n(?={re.escape(ap[1])}[ \t]+\S))*')
        end = deeper.match(block[1], ap.end()).end()
        return text[:block.start(1)] + block[1][:ap.start()] + block[1][end:] + text[block.end(1):]

    def with_table_access(self):
        """The text with `allow_partition_access: true` in the `platform: esphome` item of `ota:`, or None."""
        block = self.block('ota')
        item = re.search(r'(?m)^([ \t]*)-([ \t]+)platform:[ \t]*["\']?esphome["\']?[ \t]*(?:#.*)?\n', block[1]) if block else None
        if not item:
            return None
        at = block.start(1) + item.end()
        return self.text[:at] + f'{item[1]} {item[2]}allow_partition_access: true\n' + self.text[at:]
