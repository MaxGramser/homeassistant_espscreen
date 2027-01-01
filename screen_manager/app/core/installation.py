"""The YAML a new screen is installed from (docs/EASY_SETUP.md)."""
import base64
import json
import re
import secrets

import board_file
import chip_revision
from i18n import t
from core.release import ref, REF, REPO
from core.screens import BOARD_KEYS, ORIENTATIONS, SHAPES

__all__ = ('hotspot_name', 'installation_yaml', 'old_hotspot_name')


def hotspot_name(friendly):
    """The Wi-Fi fallback hotspot's network name (app 0.4.63): "Tessera" and the screen's name as Tessera shows it, so ten
    screens that lost a changed network each say which one they are. A network name holds at most 32 bytes (ESPHome counts
    characters, the radio bytes), so a long name is cut after a whole word, or a whole character when one word is that long.
    A screen someone named "Tessera attic" says Tessera already."""
    own = ' '.join(friendly.split())
    full = own if re.match(r'tessera\b', own, re.IGNORECASE) else f'Tessera {own}'
    name = full
    while len(name.encode('utf-8')) > 32:
        name = name[:-1]
    if name != full and full[len(name)] != ' ' and ' ' in name[len('Tessera '):]:
        name = name[:name.rindex(' ')]
    return name.rstrip()


def old_hotspot_name(device):
    """The hotspot name this app wrote from app 0.4.32 to 0.4.62: the device name, cut to leave room for " Setup"."""
    return device[:26] + ' Setup'


def quote(text):
    return json.dumps(text, ensure_ascii=False)


def installation_yaml(data):
    board, name, friendly = data.get('board'), data.get('name'), data.get('friendly_name')
    # A board someone added (docs/OWN_BOARDS.md) builds from the shared entry and its own file beside this YAML.
    added = 'own' in SHAPES.get(board, {}) if isinstance(board, str) else False
    if (board not in BOARD_KEYS and not added) or not isinstance(name, str) or not re.fullmatch(r'[a-z][a-z0-9-]{0,29}', name):
        raise ValueError(t('addon.errors.firmware.board_and_name'))
    if not isinstance(friendly, str) or not friendly.strip() or len(friendly) > 60:
        raise ValueError(t('addon.errors.firmware.friendly_name'))
    # The name goes into C++ strings of the firmware (packages/core.yaml), where " or \ ends or breaks the string and
    # the build fails far from here (#453): said now, before a build.
    if '"' in friendly or '\\' in friendly:
        raise ValueError(t('addon.errors.firmware.friendly_name_quote'))
    # The language of the screen's texts (app 0.2.90): Settings -> Language & region, which ESP Screens passes in.
    language = data.get('language')
    if not isinstance(language, str) or not re.fullmatch(r'[a-z]{2,3}(-[A-Za-z0-9]{2,8})?', language):
        language = 'en'
    shape = SHAPES[board]
    own = {**hanging(shape, data), **own_choices(shape, data), **own_chip(data)}
    # The components and fonts come from the branch the board package does (packages/<key>.yaml), main unless the app
    # runs in another channel.
    if ref() != REF or added:
        own['GITHUB_REF'] = ref()
    if added:
        own['BOARD_ID'] = board   # over the maker's own word, so it never reads as a board of Tessera's
    own_lines = ''.join(f'  {key}: {quote(value)}\n' for key, value in own.items())
    # An OTA password, not yet `ota: encryption:` with the api key: ESPHome before 2026.9 refuses that, and the owner's
    # ESPHome Device Builder may still be older (docs/RELEASING.md, "ESPHome versions").
    key, ota = base64.b64encode(secrets.token_bytes(32)).decode(), secrets.token_urlsafe(24)
    # What lets ESP Screens replace the partition table over Wi-Fi (boards.json `wide_slots`, app 0.4.56): a board with
    # 4 MB of flash builds for wider update slots than ESPHome's own table has, and a screen that still has that table
    # gets the wide one after an update (docs/FLASH_LAYOUT.md). It has to stand here, in the screen's own YAML: ESPHome's
    # default for it would win over a line in a package.
    table_access = '    allow_partition_access: true\n' if shape.get('wide_slots') else ''
    entry, board_line = (board_file.ENTRY, f'  board: !include {name}.board.yaml\n') if added else (f'packages/{board}.yaml', '')
    # Swipe between pages is on for a screen set up here: the line is the screen's start value until it stores a choice
    # of its own (packages/core.yaml, SWIPE_PAGES_DEFAULT). A profile written before has no line and keeps the core's off,
    # so an update never turns swiping on for a screen that is out there.
    return f'''# Keep this file safe: it contains the unique keys for this screen.
# Wi-Fi comes from the secrets.yaml of ESPHome Device Builder.
substitutions:
  DEVICE_NAME: {quote(name)}
  DEVICE_FRIENDLY_NAME: {quote(friendly.strip())}
  LANGUAGE: {quote(language)}
  SWIPE_PAGES_DEFAULT: "1"
{own_lines}
esphome:
  name: {quote(name)}
  friendly_name: {quote(friendly.strip())}

packages:
  display:
    url: {REPO}
    ref: {ref()}
    files: [{entry}]
    refresh: 0s
{board_line}  local_overrides: !include {name}.local.yaml

api:
  encryption:
    key: {quote(key)}
ota:
  - platform: esphome
    password: {quote(ota)}
{table_access}wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password
  power_save_mode: none
{hotspot(friendly) if shape.get('hotspot', True) else ''}'''


def hanging(shape, data):
    """The substitutions for how the screen hangs and the grid it starts with; none for what the board file does itself.

    Which way it hangs (app 0.2.107): the board file already lays its panel out lying down, so only a screen that
    stands up needs a line. A landscape profile then reads exactly like every profile written before this choice
    existed, and there is one less number in the file that can go stale when a board file changes. Square glass has
    no second way to hang, and its two orientations carry the same angle, so asking for portrait there writes nothing
    and builds the same screen.

    The grid (app 0.4.85): the board's own unless New screen's Advanced chose another for the way it hangs, within the
    range that way takes (boards.json min and max). The screen's own YAML then wins over the board file's. ESP Screens
    changes it later without a build."""
    orientation = data.get('orientation', 'landscape')
    if orientation not in ORIENTATIONS:
        raise ValueError(t('addon.errors.firmware.orientation'))
    sides = shape.get('orientations') or {}
    side = sides.get(orientation) or {}
    own = {}
    if side.get('rotation') not in (None, (sides.get('landscape') or {}).get('rotation')):
        own['LVGL_ROTATION'] = str(side['rotation'])
    grid = data.get('grid')
    if grid is None:
        return own
    least, most = side.get('min') or [1, 1], side.get('max') or [side.get('columns'), side.get('rows')]
    if (not isinstance(grid, dict) or set(grid) != {'columns', 'rows'} or not all(type(grid[k]) is int for k in grid)
            or not least[0] <= grid['columns'] <= most[0] or not least[1] <= grid['rows'] <= most[1]):
        raise ValueError(t('addon.errors.firmware.grid'))
    suffix = '_PORTRAIT' if orientation == 'portrait' and side.get('width') != side.get('height') else ''
    return {**own, **{f'{key}{suffix}': str(grid[name]) for name, key in (('columns', 'GRID_COLS'), ('rows', 'GRID_ROWS'))
                      if grid[name] != side.get(name)}}


def own_choices(shape, data):
    """The board's other choices (app 0.2.129): a part that differs between boards sold under one name, like the CYD's
    display controller, offered in boards.yaml with the board file's own value first. That one writes nothing, like
    lying down; another is a line of the screen's own substitutions, which win over the board file's."""
    offered = shape.get('catalog', {}).get('choices') or {}
    chosen = data.get('choices') or {}
    if not isinstance(chosen, dict) or any(key not in offered or value not in offered[key] for key, value in chosen.items()):
        raise ValueError(t('addon.errors.firmware.choice'))
    return {key: chosen[key] for key in offered if chosen.get(key, offered[key][0]) != offered[key][0]}


def own_chip(data):
    """The revision of the chip the screen goes on, when the installer read it from the chip on the cable (app after
    0.4.100): the packages build what that revision needs (chip_revision.py, docs/CHIP_REVISIONS.md). Unknown, the line
    is left out and the board's own default builds, as before."""
    revision = chip_revision.valid(data.get('chip_revision'))
    if revision is None and data.get('chip_revision') is not None:
        raise ValueError(t('addon.errors.firmware.chip_revision'))
    return {} if revision is None else {chip_revision.KEY: str(revision)}


def hotspot(friendly):
    """The Wi-Fi fallback hotspot and its captive portal, where the board has room for them (boards.json `hotspot`,
    app 0.4.5+): a board with 4 MB of flash leaves both out, some 90 KB of its 1.75 MB update slot. A screen whose Wi-Fi
    changed is then installed again over USB (docs/EASY_SETUP.md). Its name says which screen it is (hotspot_name)."""
    return f'''  ap:
    ssid: {quote(hotspot_name(friendly))}
    password: {quote(secrets.token_urlsafe(12))}
captive_portal:
'''
