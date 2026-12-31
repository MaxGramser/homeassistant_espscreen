"""A plugin's manifest (`tessera-plugin.yaml`): read it, check it, and turn it into what the editor shows.

One file, no imports from the rest of the add-on, so the plugins repository runs the very same check on every plugin
(github.com/MaxGramser/tessera-plugins, `tools/check.py` fetches this file). The rules are in that repository's
docs/MANIFEST.md; every rule here has a line there.

A manifest holds no code and no words: names, labels and hints are keys into the plugin's `translations/<lang>.json`
(part `app`), so the editor shows them in its own language. Nothing in a manifest is ever run by the add-on: a fetch is
a description the add-on carries out with its own code (plugin_fetch.py).
"""
import ipaddress
import re
from urllib.parse import urlsplit

# The plugin API this core offers (components/smart_display/plugin_api.h, PLUGIN_API_MAJOR/MINOR; a test keeps them
# equal). A plugin names the API it was written for; it builds on every core with the same major and at least its minor.
# Something new raises the minor; a plugin builds on the same major from its own minor up. Only a break raises the major.
PLUGIN_API = (0, 41)
# Major 0 is the time before that promise: a minor may still change a name or a signature, or take a form away (a plugin
# that uses it then fails in the compiler, 0.24). A minor after which an older plugin would still build but work wrongly
# is listed here (and in __init__.py's PLUGIN_API_BREAKS; a test keeps them equal), so such a plugin is told so in one
# sentence. 0.4: Plugin::on_tick changed its meaning; the old one became on_interval.
PLUGIN_API_BREAKS = {0: (4,)}

ID = re.compile(r'^[a-z][a-z0-9_]{0,31}$')
VERSION = re.compile(r'^\d+\.\d+\.\d+$')
API = re.compile(r'^(\d+)\.(\d+)$')
SIZE = re.compile(r'^([1-9])x([1-9])$')
EVERY = re.compile(r'^(\d+)(s|m|h|d)$')
HOST = re.compile(r'^(?=.{1,253}$)([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z]{2,63}$')
MDI = re.compile(r'^[a-z0-9]+(-[a-z0-9]+)*$')
PLACEHOLDER = re.compile(r'\{([a-z][a-z0-9_]*)\}')
# A placeholder of a fetch's URL and headers (0.12): `{name}`, or `{name|,}` for a list option, its values joined by the
# separator after the bar (1 to 3 characters), as a service that takes several ids in one ask wants them.
FETCH_PLACEHOLDER = re.compile(r'\{([a-z][a-z0-9_]*)(?:\|([^{}]{1,3}))?\}')
# A placeholder of an entity's attribute (0.27): `{place.latitude}`, or `{place.latitude:2}` rounded to that many
# decimals, from Home Assistant's state of the entity a person chose for the tile's entity option `place` (`state` is its
# state). Never one of FETCH_PLACEHOLDER's: a name of that form has no dot. ATTRIBUTE_LIKE is what a maker meant as one,
# so a mistake in it is named instead of staying in the URL as text.
ATTRIBUTE_PLACEHOLDER = re.compile(r'\{([a-z][a-z0-9_]*)\.([a-z][a-z0-9_]*)(?::(\d+))?\}')
ATTRIBUTE_LIKE = re.compile(r'\{[a-z][a-z0-9_]*\.[^{}]*\}')
MAX_DECIMALS = 6
TEXT_KEY = re.compile(r'^[a-z][a-z0-9_]{0,47}$')

TOP = {'id', 'version', 'api', 'icon', 'maintainer', 'license', 'stage', 'topics', 'requires', 'provides', 'boards',
       'flash_kb', 'permissions', 'attributes', 'privacy', 'inputs', 'parts', 'tiles', 'fetch', 'answers', 'cards',
       'tap_actions', 'bar_items', 'settings', 'savers', 'popups', 'events', 'actions'}
ATTRIBUTES = ('cloud', 'commercial', 'ai-developed')
# How far along a plugin is, in the maker's word: ready for every day, still finding its feet, or there to show what a
# plugin can do and to learn from. The editor shows a badge for the last two; a manifest without it is beta.
STAGES = ('stable', 'beta', 'example')
# What a plugin is about, in the maker's word (0.7): one or two of these, so a person finds a countdown among weather,
# departures and games. The topics small always-on displays have in common (TRMNL, Tidbyt, LaMetric, AWTRIX,
# MagicMirror²), without a catch-all: a plugin that fits none asks for a new topic in the plugins repository. What a
# plugin adds (tiles, something for the whole screen, a board's hardware) is no topic: the app reads it from the
# manifest (plugin_type).
TOPICS = ('time', 'weather', 'calendar', 'home', 'energy', 'travel', 'money', 'sports', 'news', 'media', 'photos',
          'fun', 'voice', 'tech')
MAX_TOPICS = 2
# What a screen can have that a plugin may need (0.7), each a promise about one ESPHome component and its id, the way
# ESPHome's voice_assistant takes whatever speaker there is: a plugin that needs a speaker finds `ts_speaker`, whether a
# board brings it (boards.yaml) or a plugin (`provides`). One screen has one of each.
# 0.8: `camera`, the screen's own camera as an ESPHome camera (Home Assistant shows it, another plugin may use it), and
# `camera_sensor`, a board's own: the sensor a camera plugin drives. A board-only feature (no component) is hardware a
# plugin cannot bring; its promise is a substitution of the board file that a plugin's ESPHome file uses, here
# CAMERA_I2C, the I2C bus the sensor answers on. The board powers the sensor itself.
# `bluetooth`, a board's own too: a radio for Bluetooth and the memory to run ESPHome's Bluetooth stack beside the
# screen. Its promise is the component `esp32_hosted` in the board's files (a board-only feature is a name there, a
# substitution or a top-level component): an ESP32-C6 beside the chip that does Wi-Fi and Bluetooth, which ESPHome uses
# for Bluetooth by itself when that block is there. That is every ESP32-P4, by its hardware, never by a list. No ESP32-S3
# with an RGB panel: its internal memory is spoken for, and Bluetooth left it 4.8 KB (tests/test_board_extras.py).
# `sd_card` (0.33), a board's own: a slot Tessera drives (components/sd_card, docs/SD_CARD.md), by the component
# `sd_card` in the board's files. A plugin reads it through tessera::sd, never through an id of its own.
FEATURES = {'speaker': ('speaker', 'ts_speaker'), 'microphone': ('microphone', 'ts_microphone'),
            'media_player': ('media_player', 'ts_media_player'), 'camera': ('esp_video_camera', 'ts_camera'),
            'camera_sensor': (None, 'CAMERA_I2C'), 'bluetooth': (None, 'esp32_hosted'),
            'sd_card': (None, 'sd_card')}
BOARD_ONLY = tuple(name for name, (domain, _) in FEATURES.items() if domain is None)
INPUT_KINDS = ('secret', 'text', 'gpio', 'entity')
OPTION_KINDS = ('text', 'choice', 'number', 'toggle', 'entity')
# `numbers` (0.5): every value the path reaches, as one list of numbers (a price per quarter of an hour, a forecast).
# `url` (0.28): a web address, whole up to URL_BYTES (a picture's, for ui::set_picture), where a text stops at 48 bytes.
FIELD_KINDS = ('text', 'number', 'epoch', 'numbers', 'url', 'pages')
# 0.36: a tile's place on the page (docs/PAGES.md, "The console and the widgets"), a fetch of a news feed, a text longer
# than a tile's name and an article in pages.
PLACES_API = (0, 36)
# `sizes: { full: true, takeover: true }`: the tile over the whole page may draw to the edges of the glass (0.38).
TAKEOVER_API = (0, 38)
PLACES = ('grid', 'console', 'column')
FORMATS = ('json', 'feed')
TEXT_LEAST, TEXT_MOST = 48, 400
URL_API = (0, 28)
SD_API = (0, 33)
UNITS = {'s': 1, 'm': 60, 'h': 3600, 'd': 86400}
# Licences that go with AGPL-3.0, the licence the firmware a plugin is built into carries.
LICENSES = ('MIT', 'Apache-2.0', 'BSD-2-Clause', 'BSD-3-Clause', 'ISC', 'MPL-2.0', 'LGPL-2.1-or-later',
            'LGPL-3.0-or-later', 'GPL-3.0-or-later', 'AGPL-3.0-or-later', 'AGPL-3.0-only', 'GPL-3.0-only', 'Unlicense',
            '0BSD', 'CC0-1.0')

# How the editor draws a tile with data (it cannot run the plugin's C++): the first item's fields in a badge, a title
# and a value, or a countdown to a moment. Templates name fields as {field}.
PREVIEW = ('badge', 'title', 'value', 'countdown')
# What a plugin may ask Home Assistant through the app (tessera::send): a websocket command, or an action that answers
# (call_service:<domain>.<service>, sent with return_response). Never one that reads or changes Home Assistant itself.
HA_COMMAND = re.compile(r'^(call_service:[a-z_]+\.[a-z0-9_]+|[a-z_]+(/[a-z_]+)*)$')
FORBIDDEN_COMMANDS = ('auth', 'config', 'subscribe_events', 'subscribe_trigger', 'execute_script', 'call_service',
                      'fire_event', 'render_template', 'supervisor', 'hassio', 'get_config', 'lovelace', 'person', 'backup',
                      'cloud', 'application_credentials', 'repairs', 'blueprint', 'trace', 'validate_config')
MAX_ATTRIBUTES = 16
MAX_TEXTS = 6                # attributes of an entity option that are sentences
MAX_HAS_ATTRIBUTES = 8      # attributes an entity must have to be offered for a tile
MAX_ANSWERS = 8             # answers of Home Assistant commands a plugin maps
MAX_TILES = 8
MAX_OPTIONS = 32            # a tile's options (0.41; 24 from 0.26, twelve before, which a screensaver keeps)
MAX_SAVER_OPTIONS = 12
MAX_FETCHES = 8
MAX_INPUTS = 8
MAX_ITEMS = 48              # a list from a fetch: 24 hourly prices fit twice
MAX_FIELDS = 12             # a map's, a tile's and an answer's fields (0.27; eight before)
FIELDS_BEFORE = 8
MIN_EVERY = 30              # seconds between two asks for the same thing
MAX_TILE_BYTES = 16384      # what one plugin tile may say it costs of the screen's tile memory
MAX_TEXT = 64               # a text option's value, a pick's value and its label
# A list option (0.12, `multiple`): how many values it keeps at most, and what a tile's options take together as JSON,
# so the tile's data keeps most of the 4 KB message (core.PLUGIN_OPTIONS_BYTES and the editor keep the same number).
MAX_MULTIPLE = 16
OPTIONS_BYTES = 1600        # 0.41: a printer's 25 entities by their names in Home Assistant took 1310 of the 1280 before
# The text a person types in a searched list of choices (0.12, `search`): the placeholder `{search}` of its fetch.
SEARCH = 'search'
# Places for pictures on one tile (0.10, `pictures`): the screen asks for them as one picture (tile_picture.h's
# MAX_PARTS, a test keeps them equal), and the app paints at most this many frames for a tile.
MAX_PICTURES = 8
# A plugin's screensavers (0.14, docs/MANIFEST.md "savers"): a face of a step of the screensaver (the clock, the music,
# the photos) or a step of its own. `when` says when a step of its own has something to show.
MAX_SAVERS = 4
SAVER_STEPS = ('clock', 'media', 'photos', 'own')
SAVER_API = (0, 14)
# An option of kind entity (0.15): a tile's own choice of a Home Assistant entity, which the app follows and sends under
# x.entities (Plugins.tile_message). Only a tile's: a screensaver's options have no entities sent with them.
ENTITY_OPTION_API = (0, 15)
# More of a tile's options (0.26): up to MAX_OPTIONS of them instead of twelve, an entity option that says which entities
# it is for (`device_class`, `matches`), a tile whose entity options one device fills (`from_device`), options under a
# heading (`group`), and a number that may stay empty (`optional`, with `placeholder_from` for what applies then). All of
# it shapes the editor's inspector; the screen gets the same options, an empty number as no key at all.
OPTIONS_API = (0, 26)
OPTIONS_BEFORE = 12         # how many options a tile had at most before OPTIONS_API
MANY_OPTIONS_API = (0, 41)  # more than MANY_OPTIONS_BEFORE of them
MANY_OPTIONS_BEFORE = 24
OPTION_NEWER = ('device_class', 'matches', 'group', 'optional', 'placeholder_from')
MAX_FILTER = 8              # device classes, or words, an entity option names
WORD = re.compile(r'^[a-z0-9_]{1,64}$')
DOMAIN = re.compile(r'^[a-z_]+$')
ATTRIBUTE = re.compile(r'^[a-z_][a-z0-9_]{0,47}$')
TEXT_NAME = re.compile(r'^[A-Za-z0-9_][A-Za-z0-9 _-]{0,47}$')
# What a fetch may send and do more (0.27): a placeholder of an attribute of the entity a person chose for an option
# (`{place.latitude:2}`, ATTRIBUTE_PLACEHOLDER), a fetch the screen asks for with values of its own (`asked`, through
# tessera::send as `fetch:<id>`), up to MAX_FIELDS fields of a mapped item instead of eight, an entity option with a
# `default` (an entity id such as zone.home), and places for pictures in a popup (`popups`).
FETCH_API = (0, 27)
MAX_ASKED = 4               # names a fetch the screen asks for takes
ASKED_VALUE = re.compile(r'^[A-Za-z0-9_.:+ -]{1,64}$')   # each value the screen gives such a fetch
MAX_POPUPS = 8


class ManifestError(ValueError):
    """What is wrong, as a path into the manifest and a sentence a maker understands."""

    def __init__(self, where, message):
        super().__init__(f'{where}: {message}' if where else message)
        self.where = where
        self.message = message


def seconds(every):
    """`30s`, `5m`, `1h`, `1d` in seconds; None for anything else."""
    match = EVERY.match(str(every or ''))
    return int(match.group(1)) * UNITS[match.group(2)] if match else None


def api_fits(wanted, offered=PLUGIN_API, breaks=None):
    """Whether a plugin written for API `wanted` ("0.1") builds on a core that offers `offered`: the same major, at
    least its minor, and no minor between them that changed a name (PLUGIN_API_BREAKS)."""
    match = API.match(str(wanted or ''))
    if not match:
        return False
    major, minor = int(match.group(1)), int(match.group(2))
    breaks = PLUGIN_API_BREAKS if breaks is None else breaks
    return (major == offered[0] and minor <= offered[1]
            and not any(minor < broke <= offered[1] for broke in breaks.get(major, ())))


def span(size):
    match = SIZE.match(str(size or ''))
    return (int(match.group(1)), int(match.group(2))) if match else None


def is_private_host(host):
    """A literal address on the home network, or a name that only lives there. Names are resolved again at connect
    time (plugin_fetch.py); this check only refuses what is visibly local."""
    host = (host or '').lower()
    if host in ('localhost', 'homeassistant', 'hassio', 'supervisor') or host.endswith(('.local', '.lan', '.home',
                                                                                        '.internal', '.localdomain')):
        return True
    try:
        ip = ipaddress.ip_address(host)
    except ValueError:
        return False
    return ip.is_private or ip.is_loopback or ip.is_link_local or ip.is_multicast or ip.is_unspecified or ip.is_reserved


# ---- The path language of a fetch's map: $, .name, .{placeholder}, [*], [n], [:n]. No filters, no expressions. ----
STEP = re.compile(r'\.([A-Za-z_][A-Za-z0-9_-]*)|\.\{([a-z][a-z0-9_]*)\}|\[\*\]|\[(\d+)\]|\[:(\d+)\]')


def parse_path(path, root=True):
    """The steps of a path as tuples: ('key', name), ('var', placeholder), ('all',), ('at', n), ('first', n). A field
    path (root=False) starts without `$`, with a name or a list step: `a.b[0]`, `[*].price` (0.5, for an answer that
    files its list under a name the plugin cannot know, such as Nord Pool's area)."""
    text = str(path or '')
    if root:
        if not text.startswith('$'):
            raise ValueError('a path starts with $')
        text = text[1:]
    else:
        if not text or text.startswith(('.', '$')):
            raise ValueError('a field path starts with the name of a field or a list step such as [*]')
        if not text.startswith('['):
            text = '.' + text
    steps, at = [], 0
    while at < len(text):
        match = STEP.match(text, at)
        if not match:
            raise ValueError(f'cannot read the path at "{text[at:]}"')
        name, var, index, first = match.groups()
        if name is not None:
            steps.append(('key', name))
        elif var is not None:
            steps.append(('var', var))
        elif index is not None:
            steps.append(('at', int(index)))
        elif first is not None:
            steps.append(('first', int(first)))
        else:
            steps.append(('all',))
        at = match.end()
    return steps


def _object(value, where, allowed, required=()):
    if not isinstance(value, dict):
        raise ManifestError(where, 'must be a mapping')
    unknown = [key for key in value if key not in allowed and not str(key).startswith('x-')]
    if unknown:
        raise ManifestError(where, f'unknown field "{unknown[0]}" (fields: {", ".join(sorted(allowed))})')
    missing = [key for key in required if key not in value]
    if missing:
        raise ManifestError(where, f'"{missing[0]}" is required')
    return value


def _id(value, where):
    if not isinstance(value, str) or not ID.match(value):
        raise ManifestError(where, 'an id is 1 to 32 of a-z, 0-9 and _, starting with a letter')
    return value


def _features(value, where, strict, keep_unknown=False):
    """A list of features of FEATURES. One this app does not know: refused when `strict`; else kept when a plugin needs
    it (`keep_unknown`, so it fits no screen) and left out when a plugin brings it."""
    names = list(dict.fromkeys(_strings(value, where, len(FEATURES) + 4)))
    for i, name in enumerate(names):
        if not ID.match(name) or (strict and name not in FEATURES):
            raise ManifestError(f'{where}[{i}]', f'one of {", ".join(FEATURES)}')
    return [name for name in names if keep_unknown or name in FEATURES]


def plugin_type(manifest):
    """What a plugin adds, read from its manifest so a maker cannot say it wrong (the editor's tabs): `tiles` for one
    with tiles to put on a page, `hardware` for one that makes a part of a board work (it brings a feature, asks for a
    pin, or is made for certain boards), `functions` for the rest (the top bar, tap actions, a voice, a sound)."""
    if manifest['tiles']:
        return 'tiles'
    if manifest.get('savers'):
        return 'screensavers'
    if manifest['provides'] or manifest['boards'] != 'any' or any(i['kind'] == 'gpio' for i in manifest['inputs']):
        return 'hardware'
    return 'functions'


def _list(value, where, most):
    if value is None:
        return []
    if not isinstance(value, list):
        raise ManifestError(where, 'must be a list')
    if len(value) > most:
        raise ManifestError(where, f'at most {most} entries')
    return value


def _unique(items, where):
    seen = set()
    for i, item in enumerate(items):
        if item['id'] in seen:
            raise ManifestError(f'{where}[{i}].id', f'"{item["id"]}" is used twice')
        seen.add(item['id'])


def _text_key(value, where, keys):
    if not isinstance(value, str) or not TEXT_KEY.match(value):
        raise ManifestError(where, 'must be the key of a text in translations/en.json, part "app"')
    keys.add(value)
    return value


def _number(value, where, low=None, high=None, whole=False):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or (whole and not isinstance(value, int)):
        raise ManifestError(where, 'must be a whole number' if whole else 'must be a number')
    if (low is not None and value < low) or (high is not None and value > high):
        raise ManifestError(where, f'must be between {low} and {high}')
    return value


def _strings(value, where, most=32):
    items = _list(value, where, most)
    if not all(isinstance(item, str) and item for item in items):
        raise ManifestError(where, 'must be a list of words')
    return items


def check_option(option, where, keys, fetch_ids):
    """One option of a tile or a screensaver: what every kind has, and what its own kind adds (OF_KIND)."""
    option = _object(option, where, {'id', 'kind', 'label', 'hint', 'default', 'group', 'multiple', *KIND_FIELDS},
                     ('id', 'kind', 'label'))
    _id(option['id'], f'{where}.id')
    kind = option['kind']
    if kind not in OPTION_KINDS:
        raise ManifestError(f'{where}.kind', f'one of {", ".join(OPTION_KINDS)}')
    _text_key(option['label'], f'{where}.label', keys)
    if 'hint' in option:
        _text_key(option['hint'], f'{where}.hint', keys)
    out = {'id': option['id'], 'kind': kind, 'label': option['label'], 'hint': option.get('hint')}
    # The heading it stands under in the inspector (0.26): a text of the plugin, as its label. Options without one come
    # first; a group is folded until one of its options has a value.
    if 'group' in option:
        out['group'] = _text_key(option['group'], f'{where}.group', keys)
    if kind in OF_KIND:
        out.update(OF_KIND[kind](option, where, keys, fetch_ids))
    # A list (0.12): several texts, or several picks of a choice, in the order the person put them.
    if 'multiple' in option:
        if kind not in ('text', 'choice'):
            raise ManifestError(f'{where}.multiple', 'only a text or a choice keeps several values')
        out['multiple'] = _number(option['multiple'], f'{where}.multiple', 2, MAX_MULTIPLE, whole=True)
    for key in KIND_FIELDS:
        if key in option and key not in out:
            raise ManifestError(f'{where}.{key}', f'does not belong to an option of kind {kind}')
    if out['id'] == SEARCH and out.get('search'):
        raise ManifestError(f'{where}.id', f'"{SEARCH}" is what a searched list\'s fetch gets as the text typed')
    if 'default' in option:
        if keeps_picks(out) and option['default'] not in ([], ''):
            raise ManifestError(f'{where}.default', 'a choice that keeps picks starts empty: [] or no default')
        out['default'] = option_value(out, option['default'], f'{where}.default')
    elif 'multiple' in out:
        out['default'] = []
    return out


def _choice_option(option, where, keys, fetch_ids):
    out = {}
    if ('choices' in option) == ('options_from' in option):
        raise ManifestError(where, 'a choice has either "choices" or "options_from"')
    if 'choices' in option:
        out['choices'] = [_choice(choice, f'{where}.choices[{i}]', keys)
                          for i, choice in enumerate(_list(option['choices'], f'{where}.choices', 48))]
    else:
        if option['options_from'] not in fetch_ids:
            raise ManifestError(f'{where}.options_from', 'must name a fetch of this plugin')
        out['options_from'] = option['options_from']
    # A list found by searching (0.12): the editor sends what the person types as {search} of the fetch.
    if 'search' in option:
        if option['search'] is not True or 'options_from' not in option:
            raise ManifestError(f'{where}.search', 'true, for a choice with "options_from" whose fetch uses {search}')
        out['search'] = True
    return out


def _choice(choice, where, keys):
    choice = _object(choice, where, {'value', 'label'}, ('value', 'label'))
    if not isinstance(choice['value'], str) or not 0 < len(choice['value']) <= MAX_TEXT:
        raise ManifestError(f'{where}.value', f'a text of 1 to {MAX_TEXT} characters')
    return {'value': choice['value'], 'label': _text_key(choice['label'], f'{where}.label', keys)}


def _number_option(option, where, keys, fetch_ids):
    out = {}
    for key in ('min', 'max'):
        if key not in option:
            raise ManifestError(where, f'a number needs "{key}"')
    out['min'] = _number(option['min'], f'{where}.min')
    out['max'] = _number(option['max'], f'{where}.max')
    if out['min'] >= out['max']:
        raise ManifestError(where, '"min" must be less than "max"')
    out['step'] = _number(option.get('step', 1), f'{where}.step')
    if out['step'] <= 0:
        raise ManifestError(f'{where}.step', 'must be more than 0')
    if 'unit' in option:
        if not isinstance(option['unit'], str) or len(option['unit']) > 8:
            raise ManifestError(f'{where}.unit', 'a unit of at most 8 characters')
        out['unit'] = option['unit']
    # A number that may stay empty (0.26): no key in the tile's options then, never 0, so it has no default.
    if 'optional' in option:
        if option['optional'] is not True:
            raise ManifestError(f'{where}.optional', 'true, for a number that may stay empty')
        if 'default' in option:
            raise ManifestError(f'{where}.default', 'a number that may stay empty has no default: empty is its start')
        out['optional'] = True
    if 'placeholder_from' in option:
        if not out.get('optional'):
            raise ManifestError(f'{where}.placeholder_from', 'only a number with "optional: true" is ever empty')
        out['placeholder_from'] = _placeholder_from(option['placeholder_from'], f'{where}.placeholder_from')
    return out


def _placeholder_from(source, where):
    """What applies while a number is empty (0.26), by the value of a choice of the same tile: the editor shows that number
    in the empty field. Whether the choice exists is check_options's, which sees the tile's other options."""
    source = _object(source, where, {'option', 'values'}, ('option', 'values'))
    values = _object(source['values'], f'{where}.values', set(source['values']) if isinstance(source['values'], dict) else ())
    if not values or len(values) > 48 or not all(isinstance(key, str) for key in values):
        raise ManifestError(f'{where}.values', 'a number per value of the choice, the value as a text ("who": 1000), 1 to 48')
    return {'option': _id(source['option'], f'{where}.option'),
            'values': {key: _number(value, f'{where}.values.{key}') for key, value in values.items()}}


def _entity_option(option, where, keys, fetch_ids):
    out = {'domains': _strings(option.get('domains'), f'{where}.domains', 8)}
    if not out['domains'] or any(not ID.fullmatch(domain) for domain in out['domains']):
        raise ManifestError(f'{where}.domains', '1 to 8 Home Assistant domains')
    out['attributes'] = _strings(option.get('attributes', []), f'{where}.attributes', MAX_ATTRIBUTES)
    if any(not ID.fullmatch(name) for name in out['attributes']):
        raise ManifestError(f'{where}.attributes', f'up to {MAX_ATTRIBUTES} attribute names')
    # Attributes that are sentences (0.40): longer than any other text, and named as Home Assistant spells them ("1-Error").
    if 'texts' in option:
        out['texts'] = _strings(option['texts'], f'{where}.texts', MAX_TEXTS)
        if not out['texts'] or any(not TEXT_NAME.match(name) for name in out['texts']):
            raise ManifestError(f'{where}.texts', f'1 to {MAX_TEXTS} attribute names, as Home Assistant spells them')
    # Which entities it is for (0.26, entity_fits): Home Assistant's device classes, and words for sensors that have
    # none (an entity's translation key, or the end of its id). Only the editor's list: a tile keeps any entity of
    # its domains a person chose.
    for key, what in (('device_class', 'Home Assistant device classes, such as [carbon_dioxide]'),
                      ('matches', 'words of a-z, 0-9 and _, such as [voc_index]')):
        if key in option:
            out[key] = _strings(option[key], f'{where}.{key}', MAX_FILTER)
            if not out[key] or any(not WORD.match(word) for word in out[key]):
                raise ManifestError(f'{where}.{key}', f'1 to {MAX_FILTER} {what}')
    return out


# What an option of a kind has beside what every kind has, and the fields that belong to one kind only.
OF_KIND = {'choice': _choice_option, 'number': _number_option, 'entity': _entity_option}
KIND_FIELDS = ('choices', 'options_from', 'min', 'max', 'step', 'unit', 'search', 'domains', 'attributes', 'texts', 'device_class',
               'matches', 'optional', 'placeholder_from')


def check_options(options, where, api, most=OPTIONS_BEFORE):
    """What the options of one tile or screensaver must be together: what a `placeholder_from` names is a choice of the
    same tile with fixed choices, and every value it gives a number for is one of them (a value may lack one). And the
    API that brought what they use: more than `most` of them, or a field of OPTION_NEWER, is 0.26's."""
    by_id = {option['id']: option for option in options}
    for i, option in enumerate(options):
        source = option.get('placeholder_from')
        if not source:
            continue
        at = f'{where}[{i}].placeholder_from'
        choice = by_id.get(source['option'])
        if not choice or choice['kind'] != 'choice' or not choice.get('choices') or keeps_picks(choice):
            raise ManifestError(f'{at}.option', 'must name a choice of the same tile that has "choices" and keeps one value')
        known = [item['value'] for item in choice['choices']]
        for value in source['values']:
            if value not in known:
                raise ManifestError(f'{at}.values.{value}', f'is not one of the choices of "{choice["id"]}"')
    newer = next((f'"{key}"' for option in options for key in OPTION_NEWER if key in option), None)
    if newer is None and len(options) > most:
        newer = f'more than {most} options'
    needs_api(newer, where, api, OPTIONS_API)
    if len(options) > MANY_OPTIONS_BEFORE:
        needs_api(f'more than {MANY_OPTIONS_BEFORE} options', where, api, MANY_OPTIONS_API)
    # An entity option that starts with an entity chosen (0.27): `default: zone.home`, so a tile works before anyone
    # opens its settings. Its domain is one of the option's (option_value, in check_option).
    for i, option in enumerate(options):
        if option['kind'] == 'entity' and option.get('default'):
            needs_api('an entity option\'s "default"', f'{where}[{i}].default', api, FETCH_API)


# ---- What a plugin tells Home Assistant's automations and does for them (0.35) ----
# The app declares its own parts (Zoom) in this very form and signals.py carries both; docs/SIGNALS.md.
SIGNALS_API = (0, 35)
# The names a field cannot take: they say whose event it is, which one and on which screen.
RESERVED = ('source', 'event', 'action', 'screen')
SIGNAL_KINDS = ('text', 'number', 'toggle', 'choice')
# The parts of Events that are not a plugin: a plugin of such a name would hide behind it.
EVENT_PARTS = ('doorbell', 'alert', 'alerts', 'alarm', 'calls', 'zoom')
MAX_SIGNALS, MAX_SIGNAL_FIELDS, MAX_SIGNAL_TEXT = 8, 8, 255


def declared(raw, where, kind, text):
    """The events (`kind` 'events') or actions of a declaration, checked. `text(value, where)` is what takes a text's key."""
    if raw is None:
        return []
    if not isinstance(raw, list) or len(raw) > MAX_SIGNALS:
        raise ManifestError(where, f'a list of at most {MAX_SIGNALS}')
    out = []
    for i, item in enumerate(raw):
        at = f'{where}[{i}]'
        signal_keys(item, at, ('id', 'label', 'hint', 'fields', *(('screens',) if kind == 'actions' else ())), ('id', 'label'))
        found = {'id': signal_id(item['id'], f'{at}.id'), 'label': text(item['label'], f'{at}.label'),
                 'hint': text(item['hint'], f'{at}.hint') if 'hint' in item else None,
                 'fields': signal_fields(item.get('fields'), f'{at}.fields', kind, text)}
        if kind == 'actions':
            # one: exactly one screen, named (it speaks, or joins something); any: those named, else every one that can.
            found['screens'] = item.get('screens', 'any')
            if found['screens'] not in ('one', 'any'):
                raise ManifestError(f'{at}.screens', 'one or any')
        out.append(found)
    if len({item['id'] for item in out}) != len(out):
        raise ManifestError(where, 'every id once')
    return out


def signal_fields(raw, where, kind, text):
    if raw is None:
        return []
    if not isinstance(raw, list) or len(raw) > MAX_SIGNAL_FIELDS:
        raise ManifestError(where, f'a list of at most {MAX_SIGNAL_FIELDS}')
    out = []
    for i, item in enumerate(raw):
        at = f'{where}[{i}]'
        more = ('filter',) if kind == 'events' else ('default', 'hint')
        signal_keys(item, at, ('id', 'kind', 'label', 'options', *more), ('id', 'kind', 'label'))
        field = {'id': signal_id(item['id'], f'{at}.id'), 'kind': item['kind'], 'label': text(item['label'], f'{at}.label')}
        if field['id'] in RESERVED:
            raise ManifestError(f'{at}.id', f'not one of {", ".join(RESERVED)}')
        if field['kind'] not in SIGNAL_KINDS:
            raise ManifestError(f'{at}.kind', f'one of {", ".join(SIGNAL_KINDS)}')
        if (field['kind'] == 'choice') != ('options' in item):
            raise ManifestError(f'{at}.options', 'what a choice, and only a choice, has')
        if 'options' in item:
            options = item['options']
            if not isinstance(options, list) or not 1 < len(options) <= 12:
                raise ManifestError(f'{at}.options', 'a list of 2 to 12')
            field['options'] = [{'value': signal_id(signal_keys(o, f'{at}.options[{n}]', ('value', 'label'), ('value', 'label'))['value'], f'{at}.options[{n}].value'),
                                 'label': text(o['label'], f'{at}.options[{n}].label')} for n, o in enumerate(options)]
        if kind == 'events':
            # filter: the wizard asks which words this text must hold before the automation goes on.
            if not isinstance(item.get('filter', False), bool) or (item.get('filter') and field['kind'] != 'text'):
                raise ManifestError(f'{at}.filter', 'true, for a text')
            field['filter'] = item.get('filter', False)
        else:
            field['hint'] = text(item['hint'], f'{at}.hint') if 'hint' in item else None
            # Without a default the field must be given, but a toggle is off: nothing goes on that nobody asked for.
            field['default'] = item.get('default', False if field['kind'] == 'toggle' else None)
            if field['default'] is not None:
                field['default'] = value_of(field, field['default'])
                if field['default'] is None:
                    raise ManifestError(f'{at}.default', f'a {field["kind"]}')
        out.append(field)
    if len({item['id'] for item in out}) != len(out):
        raise ManifestError(where, 'every id once')
    return out


def signal_keys(item, where, keys, needed):
    if not isinstance(item, dict):
        raise ManifestError(where, 'an object')
    for key in item:
        if key not in keys:
            raise ManifestError(f'{where}.{key}', f'unknown; one of {", ".join(keys)}')
    for key in needed:
        if key not in item:
            raise ManifestError(f'{where}.{key}', 'is missing')
    return item


def signal_id(value, where):
    if not isinstance(value, str) or not ID.match(value):
        raise ManifestError(where, 'a-z, 0-9 and _, starting with a letter, at most 32')
    return value


def value_of(field, value):
    """What an automation or a plugin gave, as the field's kind; None when it is not one. Home Assistant hands a template's
    "123" on as the number 123, so a text takes a number and the other way round."""
    kind = field['kind']
    if kind == 'toggle':
        if isinstance(value, bool):
            return value
        return {'true': True, 'on': True, 'yes': True, '1': True, 'false': False, 'off': False, 'no': False, '0': False}.get(str(value).strip().lower())
    if isinstance(value, bool) or not isinstance(value, (str, int, float)):
        return None
    if kind == 'number':
        try:
            number = float(value)
        except ValueError:
            return None
        return None if number != number or abs(number) > 1e15 else int(number) if number == int(number) else number
    text = ' '.join(str(value).split())[:MAX_SIGNAL_TEXT]
    return text if kind == 'text' or text in {option['value'] for option in field['options']} else None


def needs_api(what, where, api, need):
    """Refuse `what` (None: nothing to refuse) in a manifest written for an API older than the one that brought it."""
    match = API.match(str(api or ''))
    if what and (not match or (int(match.group(1)), int(match.group(2))) < need):
        text = '.'.join(map(str, need))
        raise ManifestError(where, f'{what} needs plugin API {text} (api: "{text}")')


def entity_fits(option, entity, device_class=None, translation_key=None):
    """Whether an entity is one an option of kind entity is for (0.26): of its domains, and, where the option names
    `device_class` or `matches`, with one of those device classes (the state's attribute), or one of those words as its
    translation key (the entity registry's) or as the end of its id (`sensor.hall_voc_index` for `voc_index`). The
    editor offers these first (its entityFits, the same rule); it is no check of a value."""
    if not isinstance(entity, str) or entity.split('.', 1)[0] not in option.get('domains', ()):
        return False
    classes, words = option.get('device_class') or (), option.get('matches') or ()
    if not classes and not words:
        return True
    return bool((device_class and device_class in classes) or (translation_key and translation_key in words)
                or any(entity.endswith(f'_{word}') for word in words))


def keeps_picks(option):
    """Whether an option keeps picks (0.12): {value, label}, the label being the words the person saw in the list. A
    choice with several values, or one found by searching, keeps them: such a list may be gone or other later, so the
    label is kept with the value. A plain choice keeps its value, as since 0.1."""
    return option['kind'] == 'choice' and bool(option.get('multiple') or option.get('search'))


def _pick(value, option, where):
    if not isinstance(value, dict) or set(value) - {'value', 'label'} or 'value' not in value:
        raise ManifestError(where, 'a pick is {"value": ..., "label": ...}')
    word, label = value['value'], value.get('label', value['value'])
    if not isinstance(word, str) or not 0 < len(word) <= MAX_TEXT:
        raise ManifestError(f'{where}.value', f'a text of 1 to {MAX_TEXT} characters')
    if not isinstance(label, str) or len(label) > MAX_TEXT:
        raise ManifestError(f'{where}.label', f'a text of at most {MAX_TEXT} characters')
    if option.get('choices') and word not in [c['value'] for c in option['choices']]:
        raise ManifestError(f'{where}.value', 'is not one of the choices')
    return {'value': word, 'label': label or word}


def option_value(option, value, where='value'):
    """A tile's value for one option, as the screen gets it; raises ManifestError when it does not fit the option.
    A list option (0.12) is a list of texts or of picks, at most `multiple`, each once."""
    kind = option['kind']
    if option.get('multiple'):
        if not isinstance(value, list) or len(value) > option['multiple']:
            raise ManifestError(where, f'a list of at most {option["multiple"]} values')
        out = []
        for i, item in enumerate(value):
            if keeps_picks(option):
                out.append(_pick(item, option, f'{where}[{i}]'))
            else:
                if not isinstance(item, str) or not 0 < len(item) <= MAX_TEXT:
                    raise ManifestError(f'{where}[{i}]', f'a text of 1 to {MAX_TEXT} characters')
                out.append(item)
        words = [item['value'] if isinstance(item, dict) else item for item in out]
        if len(set(words)) != len(words):
            raise ManifestError(where, 'holds a value twice')
        return out
    if keeps_picks(option):
        return '' if value == '' else _pick(value, option, where)
    if kind == 'toggle':
        if not isinstance(value, bool):
            raise ManifestError(where, 'must be true or false')
        return value
    if kind == 'number':
        _number(value, where, option['min'], option['max'])
        return value
    if kind == 'entity' and value and isinstance(value, str):
        if not re.fullmatch(r'[a-z][a-z0-9_]*\.[a-z0-9_]+', value):
            raise ManifestError(where, 'must be a Home Assistant entity id')
        if value.split('.', 1)[0] not in option['domains']:
            raise ManifestError(where, 'must belong to one of the option domains')
    if not isinstance(value, str) or len(value) > MAX_TEXT:
        raise ManifestError(where, f'a text of at most {MAX_TEXT} characters')
    if kind == 'choice' and option.get('choices') and value and value not in [c['value'] for c in option['choices']]:
        raise ManifestError(where, 'is not one of the choices')
    return value


def check_fields(fields, where, each=False, api=None):
    """The fields of a map, of a tile of an entity or of an answer: {name: {path, as, tz}}. In a fetch that asks once per
    value of a list (`each`, 0.12), a field may be `{each: value}` or `{each: label}`: the pick that brought the item.
    More than FIELDS_BEFORE of them is plugin API 0.27's (`api`, the manifest's; None for this core's own)."""
    fields = _object(fields, where, set(fields) if isinstance(fields, dict) else ())
    if not fields or len(fields) > MAX_FIELDS:
        raise ManifestError(where, f'1 to {MAX_FIELDS} fields')
    if len(fields) > FIELDS_BEFORE:
        needs_api(f'more than {FIELDS_BEFORE} fields', where, api or '.'.join(map(str, PLUGIN_API)), FETCH_API)
    out = {}
    for name, field in fields.items():
        at = f'{where}.{name}'
        _id(name, at)
        if isinstance(field, str):
            field = {'path': field}
        if isinstance(field, dict) and 'each' in field:
            _object(field, at, {'each'})
            if not each:
                raise ManifestError(f'{at}.each', 'only in a fetch with "each"')
            if field['each'] not in ('value', 'label'):
                raise ManifestError(f'{at}.each', 'value or label: what of the pick that brought the item')
            out[name] = {'each': field['each'], 'as': 'text', 'path': [], 'tz': None}
            continue
        field = _object(field, at, {'path', 'as', 'tz', 'most', 'page'}, ('path',))
        kind = field.get('as', 'text')
        newest = api or '.'.join(map(str, PLUGIN_API))
        if kind not in FIELD_KINDS:
            raise ManifestError(f'{at}.as', f'one of {", ".join(FIELD_KINDS)}')
        if kind == 'url':
            needs_api('a field "as: url"', f'{at}.as', newest, URL_API)
        if 'most' in field:
            needs_api('"most"', f'{at}.most', newest, PLACES_API)
            if kind != 'text':
                raise ManifestError(f'{at}.most', 'the most bytes of a text')
            _number(field['most'], f'{at}.most', TEXT_LEAST, TEXT_MOST, whole=True)
        if kind == 'pages':
            needs_api('a field "as: pages"', f'{at}.as', newest, PLACES_API)
        if (kind == 'pages') != (isinstance(field.get('page'), str) and bool(PLACEHOLDER.fullmatch(field['page']))):
            raise ManifestError(f'{at}.page', 'which page of the text, "{<a name of asked>}", with "as: pages"')
        if 'tz' in field and (kind != 'epoch' or not isinstance(field['tz'], str)):
            raise ManifestError(f'{at}.tz', 'a time zone such as Europe/Amsterdam, only for "as: epoch"')
        try:
            path = parse_path(field['path'], root=False)
        except ValueError as error:
            raise ManifestError(f'{at}.path', str(error))
        out[name] = {'path': path, 'as': kind, 'tz': field.get('tz'),
                     **{key: field[key] for key in ('most', 'page') if key in field}}
    return out


def check_map(spec, where, has_items, each=False, api=None):
    spec = _object(spec, where, {'items', 'fields', 'where', 'skip', 'sort', 'limit', 'value', 'label'})
    out = {}
    if 'items' in spec:
        try:
            out['items'] = parse_path(spec['items'])
        except ValueError as error:
            raise ManifestError(f'{where}.items', str(error))
        out['items_text'] = spec['items']
    elif has_items:
        raise ManifestError(where, '"items" is required for a list of choices')
    if 'value' in spec or 'label' in spec:
        if 'fields' in spec or not has_items:
            raise ManifestError(where, '"value" and "label" belong to a fetch that fills a list of choices')
        for key in ('value', 'label'):
            paths = spec.get(key, spec.get('value'))
            paths = paths if isinstance(paths, list) else [paths]
            try:
                out[key] = [parse_path(path, root=False) for path in paths]
            except ValueError as error:
                raise ManifestError(f'{where}.{key}', str(error))
        return out
    if 'fields' not in spec:
        raise ManifestError(where, '"fields" names what the screen gets')
    out['fields'] = check_fields(spec['fields'], f'{where}.fields', each, api)
    for key in ('where', 'skip'):
        if key in spec:
            rules = _object(spec[key], f'{where}.{key}', set(out['fields']))
            out[key] = {}
            for name, values in rules.items():
                values = values if isinstance(values, list) else [values]
                if not values or not all(isinstance(v, (str, int, float)) and not isinstance(v, bool) for v in values):
                    raise ManifestError(f'{where}.{key}.{name}', 'a value or a list of values')
                out[key][name] = [str(v) for v in values]
    if 'sort' in spec:
        sort = str(spec['sort'])
        if sort.lstrip('-') not in out['fields']:
            raise ManifestError(f'{where}.sort', 'must name a field (with - in front for the other way round)')
        out['sort'] = sort
    out['limit'] = _number(spec.get('limit', MAX_ITEMS), f'{where}.limit', 1, MAX_ITEMS, whole=True)
    # A fetch that asks once per value (`each`) always gives a list: the items of every answer, or one item per answer
    # for a map of one object, so "sort" and "limit" work on that list too.
    if 'items' not in out and not each and any(key in spec for key in ('where', 'skip', 'sort', 'limit')):
        raise ManifestError(where, '"where", "skip", "sort" and "limit" work on "items"')
    return out


def check_fetch(fetch, where, network, inputs, options, choice_lists, searched=(), holders=None, used=None, api=None):
    """One fetch. `options`: {id: option} of the tiles that use it (through `data` or `options_from`); `searched`: the
    fetches that fill a list found by searching, which may use {search}. `holders`: the options ({id: option}) of every
    tile and screensaver whose `data` it is, each of which must have the entity option an attribute placeholder names
    (0.27); `used`: whether any tile or screensaver uses it at all, which a fetch the screen asks for (`asked`) may not.
    `api`: the manifest's."""
    fetch = _object(fetch, where, {'id', 'url', 'headers', 'every', 'map', 'each', 'asked', 'format'}, ('id', 'url', 'every', 'map'))
    _id(fetch['id'], f'{where}.id')
    return _Fetch(fetch, where, network, inputs, options, choice_lists, searched, holders or [], used,
                  api or '.'.join(map(str, PLUGIN_API))).checked()


class _Fetch:
    """The steps of check_fetch, whose arguments it keeps."""

    def __init__(self, fetch, where, network, inputs, options, choice_lists, searched, holders, used, api):
        self.fetch, self.where, self.api = fetch, where, api
        self.network, self.holders, self.used = network, holders, used
        self.url, self.headers = fetch['url'], fetch.get('headers') or {}
        self.inputs = {item['id'] for item in inputs}
        self.secrets = {item['id'] for item in inputs if item['kind'] == 'secret'}
        # A fetch the screen asks for has no tile, so no tile's options.
        self.options = {} if 'asked' in fetch else options
        self.lists = {key for key, option in self.options.items() if option.get('multiple')}
        self.fills_choices, self.searched = fetch['id'] in choice_lists, fetch['id'] in searched

    def fail(self, field, message):
        raise ManifestError(f'{self.where}.{field}' if field else self.where, message)

    def checked(self):
        self.check_url()
        self.check_headers()
        asked, each = self.asked(), self.each()
        known = {*self.options, *self.inputs, *(asked or ()), *((SEARCH,) if self.searched else ())}
        texts = [self.url, *self.headers.values()]
        names = self.placeholders(texts, known, asked, each)
        reads = self.reads(texts, asked)
        self.check_secrets(names)
        every = seconds(self.fetch['every'])
        if every is None or every < MIN_EVERY:
            self.fail('every', '30s or more, written as 30s, 5m, 1h or 1d')
        out = {'id': self.fetch['id'], 'url': self.url, 'headers': dict(self.headers), 'every': every,
               'map': check_map(self.fetch['map'], f'{self.where}.map', self.fills_choices, each is not None, self.api),
               'placeholders': sorted(names)}
        if 'format' in self.fetch:
            needs_api('"format"', f'{self.where}.format', self.api, PLACES_API)
            if self.fetch['format'] not in FORMATS:
                self.fail('format', f'one of {", ".join(FORMATS)}')
        out['format'] = self.fetch.get('format', 'json')
        if each is not None:
            out['each'] = each
        if asked is not None:
            out['asked'] = asked
        if reads:
            # {option, attribute, decimals} of each attribute placeholder, and the host they go to (`sends`, below).
            out['reads'] = reads
        # In `where`, `skip` and a step of `items`, a placeholder is one value: an option, an input, or the value of `each`.
        self.check_map_names(out['map'], known - (self.lists - {each}))
        return out

    def check_url(self):
        url = self.url
        if not isinstance(url, str) or len(url) > 512:
            self.fail('url', 'a URL of at most 512 characters')
        parts = urlsplit(url.replace('{', 'x').replace('}', 'x').replace('|', 'x'))
        host = urlsplit(url).hostname or ''
        # Nothing filled in reaches the host, a user or a port: no placeholder of any form before the path (0.27 made sure
        # an entity's attribute cannot choose where it goes).
        if parts.scheme not in ('https', 'http') or not host or '{' in host or '{' in urlsplit(url).netloc:
            self.fail('url', 'an https URL with a fixed host')
        if host not in self.network:
            self.fail('url', f'the host {host} must be named in permissions.network')
        try:
            port = parts.port
        except ValueError:
            port = -1
        if parts.username or parts.password or port not in (None, 80, 443):
            self.fail('url', 'no user, password or port of its own')

    def check_headers(self):
        headers = self.headers
        _object(headers, f'{self.where}.headers', set(headers) if isinstance(headers, dict) else ())
        if len(headers) > 8 or not all(isinstance(k, str) and isinstance(v, str) and len(v) <= 512
                                       for k, v in headers.items()):
            self.fail('headers', 'at most 8 headers, each a text')

    def asked(self):
        """The names of a fetch the screen asks for (0.27), placeholders the screen fills in with values of its own, the
        details of a row a finger tapped; None for any other. There is no tile: no tile's data, no list of choices."""
        if 'asked' not in self.fetch:
            return None
        needs_api('"asked"', f'{self.where}.asked', self.api, FETCH_API)
        asked = _strings(self.fetch['asked'], f'{self.where}.asked', MAX_ASKED)
        if not asked or len(set(asked)) != len(asked) or not all(ID.match(name) for name in asked):
            self.fail('asked', f'1 to {MAX_ASKED} different names (ids), each a placeholder of the URL or a header')
        clash = sorted(set(asked) & (self.inputs | {SEARCH}))
        if clash:
            self.fail('asked', f'"{clash[0]}" is an input of the plugin (or {SEARCH}): give the value another name')
        if self.used or self.fills_choices:
            self.fail('asked', 'a fetch the screen asks for is no tile\'s or screensaver\'s "data" and fills no list of '
                               'choices ("options_from")')
        if 'each' in self.fetch:
            self.fail('each', 'a fetch the screen asks for asks once, with the values the screen gives')
        return asked

    def each(self):
        """Once per value of a list option (0.12): `{<each>}` in the URL is one of its values, and the answers come
        together. None for a fetch that asks once."""
        each = self.fetch.get('each')
        if each is not None and each not in self.lists:
            self.fail('each', 'must name an option with "multiple" of every tile that uses this fetch')
        if each is not None and self.fills_choices:
            self.fail('each', 'a fetch that fills a list of choices asks once')
        return each

    def placeholders(self, texts, known, asked, each):
        """The names the URL and the headers fill in: each one known, and a list joined or asked once per value."""
        found = [match for text in texts for match in FETCH_PLACEHOLDER.findall(text)]
        names = {name for name, _ in found}
        unknown = sorted(names - known)
        if unknown and asked is not None:
            self.fail('', f'{{{unknown[0]}}} is no name of "asked" and no input: a fetch the screen asks for has no tile, '
                          f'so no tile\'s options')
        if unknown:
            self.fail('', f'{{{unknown[0]}}} is no option of a tile that uses this fetch and no input')
        missing = [name for name in asked or () if name not in names and name not in self.map_names()]
        if missing:
            self.fail('asked', f'"{missing[0]}" stands nowhere in the URL, a header or the map as {{{missing[0]}}}')
        mixed = sorted(name for name in names if self.options.get(name, {}).get('mixed'))
        if mixed:
            self.fail('', f'{{{mixed[0]}}} is a list in one tile that uses this fetch and one value in another')
        for name, joiner in found:
            if name in self.lists and name != each and not joiner:
                self.fail('', f'{{{name}}} holds several values: {{{name}|,}} joins them, or "each: {name}" asks once per '
                              f'value')
            if joiner and (name not in self.lists or name == each):
                self.fail('', f'{{{name}|{joiner}}} joins a list option that is not this fetch\'s "each"')
        return names

    def map_names(self):
        """The placeholders of the map: which items a question is about (`where`, `skip`) and which page of a text (0.36)."""
        spec = self.fetch['map'] if isinstance(self.fetch['map'], dict) else {}
        rules = [value for key in ('where', 'skip') if isinstance(spec.get(key), dict) for values in spec[key].values()
                 for value in (values if isinstance(values, list) else [values])]
        fields = spec['fields'].values() if isinstance(spec.get('fields'), dict) else ()
        return {name for text in [*rules, *(field.get('page') for field in fields if isinstance(field, dict))]
                if isinstance(text, str) for name in PLACEHOLDER.findall(text)}

    def reads(self, texts, asked):
        """The attributes of an entity a person chose (0.27): `{place.latitude}`, `{place.latitude:2}`. The option is an
        entity option of every tile whose data this is, and the attribute its `state` or one it names in `attributes`."""
        reads = []
        for whole in (whole for text in texts for whole in ATTRIBUTE_LIKE.findall(text)):
            match = ATTRIBUTE_PLACEHOLDER.fullmatch(whole)
            if not match:
                self.fail('', f'{whole} is no placeholder: an entity\'s attribute is {{option.attribute}} or '
                              f'{{option.attribute:decimals}}')
            name, attribute, decimals = match.groups()
            needs_api(f'{whole}, an attribute of an entity,', self.where, self.api, FETCH_API)
            if asked is not None or self.fills_choices or not self.holders:
                self.fail('', f'{whole}: only a fetch that is a tile\'s "data" reads the entity a person chose for the tile')
            for option in (held.get(name) for held in self.holders):
                if not option or option['kind'] != 'entity':
                    self.fail('', f'{whole}: "{name}" must be an option of kind entity of every tile that uses this fetch')
                if attribute != 'state' and attribute not in option.get('attributes', ()):
                    self.fail('', f'{whole}: "{attribute}" is no attribute "{name}" names in its "attributes" (or state)')
            if decimals is not None and not 0 <= int(decimals) <= MAX_DECIMALS:
                self.fail('', f'{whole}: decimals from 0 to {MAX_DECIMALS}')
            read = {'option': name, 'attribute': attribute, 'decimals': None if decimals is None else int(decimals)}
            if read not in reads:
                reads.append(read)
        return reads

    def check_secrets(self, names):
        parts = urlsplit(self.url)
        if any(name in self.secrets for name, _ in FETCH_PLACEHOLDER.findall(parts.path)):
            self.fail('url', 'a secret goes in a header or the query, never in the path')
        if parts.scheme == 'http' and names & self.secrets:
            self.fail('url', 'a fetch that carries a secret must use https')

    def check_map_names(self, spec, single):
        for value in (value for key in ('where', 'skip') for values in spec.get(key, {}).values() for value in values):
            for name in PLACEHOLDER.findall(value):
                if name not in single:
                    self.fail('map', f'{{{name}}} is no option or input of one value')
        for name, field in spec.get('fields', {}).items():
            if 'page' in field and field['page'][1:-1] not in (self.fetch.get('asked') or ()):
                self.fail(f'map.fields.{name}.page', f'{field["page"]} is no name of "asked"')
        for step in spec.get('items', []):
            if step[0] == 'var' and step[1] not in single:
                self.fail('map.items', f'{{{step[1]}}} is no option or input of one value')


def sends(manifest):
    """What the plugin's fetches send of the person's Home Assistant to a web service (0.27): per fetch that reads an
    attribute of an entity a person chose, its host and the `option.attribute` pairs its URL and headers use, in their
    order. A person agrees to it (permission_hash), and the editor says it under "What it may do"."""
    out = []
    for fetch in manifest.get('fetch') or ():
        if fetch.get('reads'):
            pairs = list(dict.fromkeys(f'{read["option"]}.{read["attribute"]}' for read in fetch['reads']))
            out.append({'fetch': fetch['id'], 'host': urlsplit(fetch['url']).hostname.lower(), 'reads': pairs})
    return out


def check(manifest, english=None, strict=True):
    """The manifest as the add-on uses it, or ManifestError. `english` is the plugin's translations/en.json; when it is
    given, every text the manifest names must be in its part "app". `strict` (a maker's check, a folder being made)
    refuses a topic or feature this file does not know; the app reading the index (strict=False) leaves an unknown topic
    out and keeps an unknown feature a plugin needs, which then fits no screen, so a newer index never hides a plugin."""
    if not isinstance(manifest, dict):
        raise ManifestError('', 'the manifest must be a mapping')
    out = _Manifest(_object(manifest, '', TOP, ('id', 'version', 'api', 'icon', 'maintainer', 'license')), strict).checked()
    if english is not None:
        missing_texts(out, english)
    return out


class _Manifest:
    """The parts of a manifest, a method each, in the order a maker reads what is wrong. `out` fills up as they go, so a
    part can lean on the ones before it."""

    def __init__(self, manifest, strict):
        self.manifest, self.strict = manifest, strict
        self.out = {}
        self.keys = {'name', 'summary'}  # the texts it names
        self.raw_fetches = _list(manifest.get('fetch'), 'fetch', MAX_FETCHES)
        self.fetch_ids = {item['id'] for item in self.raw_fetches if isinstance(item, dict) and isinstance(item.get('id'), str)}
        # What the tiles and the screensavers ask of the fetches: which fill a list of choices, which of those are found by
        # searching, and every option by the id of its tile or `saver:<id>`.
        self.choice_lists, self.searched, self.options_of = set(), set(), {}

    def checked(self):
        for part in (self.identity, self.topics, self.requires, self.boards, self.permissions, self.attributes):
            part()
        out = self.out
        out['inputs'] = self.each('inputs', MAX_INPUTS, self.input)
        out['parts'] = self.each('parts', 4, self.part)
        out['tiles'] = self.each('tiles', MAX_TILES, self.tile)
        out['savers'] = self.each('savers', MAX_SAVERS, self.saver, since=SAVER_API)
        self.fetches()
        self.previews()
        out['answers'] = self.answers()
        out['cards'] = self.each('cards', 8, self.card)
        out['popups'] = self.each('popups', MAX_POPUPS, self.popup, since=FETCH_API)
        out['tap_actions'] = self.each('tap_actions', 8, self.tap_action)
        out['bar_items'] = self.each('bar_items', 4, self.bar_item)
        out['settings'] = [self.setting(item, f'settings[{i}]')
                           for i, item in enumerate(_list(self.manifest.get('settings'), 'settings', 8))]
        self.signals()
        out['text_keys'] = sorted(self.keys)
        return out

    def each(self, name, most, check_one, since=None):
        """A list of the manifest, each entry through `check_one(entry, where)`, their ids all different. `since`: the
        plugin API that brought it."""
        raw = _list(self.manifest.get(name), name, most)
        needs_api(f'"{name}"' if raw and since else None, name, self.out['api'], since)
        items = [check_one(item, f'{name}[{i}]') for i, item in enumerate(raw)]
        _unique(items, name)
        return items

    def text(self, item, field, where):
        return _text_key(item[field], f'{where}.{field}', self.keys)

    def text_or_none(self, item, field, where):
        return self.text(item, field, where) if field in item else None

    def icon(self, item, where):
        """Its own icon, or the plugin's."""
        icon = item.get('icon', self.out['icon'])
        if not isinstance(icon, str) or not MDI.match(icon):
            raise ManifestError(f'{where}.icon', 'a Material Design Icons name')
        return icon

    @staticmethod
    def pictures(item, where, least=0):
        """How many places for pictures it has at most (0.10). The app paints a picture only for what says it has places,
        from a host of permissions.network or Home Assistant's own pictures of a tile of an entity
        (plugin_pictures.allowed)."""
        return _number(item.get('pictures', 0), f'{where}.pictures', least, MAX_PICTURES, whole=True)

    @staticmethod
    def flag(item, field, where):
        if field in item and not isinstance(item[field], bool):
            raise ManifestError(f'{where}.{field}', 'true or false')
        return bool(item.get(field, False))

    # ----- The plugin itself

    def identity(self):
        manifest, out = self.manifest, self.out
        out['id'] = _id(manifest['id'], 'id')
        for field, fits, what in (
                ('version', VERSION.match, 'three numbers, such as 1.0.0 (quote it in YAML)'),
                ('api', API.match, 'major.minor in quotes, such as "0.1"'),
                ('icon', MDI.match, 'a Material Design Icons name, such as bus-clock'),
                ('maintainer', lambda name: 0 < len(name) <= 39, 'the GitHub name of whoever looks after the plugin'),
                ('license', LICENSES.__contains__, f'an SPDX name that goes with AGPL-3.0: {", ".join(LICENSES)}')):
            if not isinstance(manifest[field], str) or not fits(manifest[field]):
                raise ManifestError(field, what)
            out[field] = manifest[field]
        out['stage'] = manifest.get('stage', 'beta')
        if out['stage'] not in STAGES:
            raise ManifestError('stage', f'one of {", ".join(STAGES)}')

    def topics(self):
        topics = _strings(self.manifest.get('topics'), 'topics', MAX_TOPICS)
        if self.strict and any(topic not in TOPICS for topic in topics) or not all(ID.match(topic) for topic in topics):
            raise ManifestError('topics', f'one or two of {", ".join(TOPICS)}')
        # A maker names one or two; the app never leaves a plugin out for a missing word (it shows under no topic).
        if not topics and self.strict:
            raise ManifestError('topics', f'what the plugin is about: one or two of {", ".join(TOPICS)}')
        # A topic this app does not know yet (a newer plugins repository) is left out, not the plugin.
        self.out['topics'] = list(dict.fromkeys(topic for topic in topics if topic in TOPICS))

    def requires(self):
        """What it needs, and what it brings for others (0.7): a feature of FEATURES, as the ESPHome component and id the
        feature promises."""
        out = self.out
        requires = _object(self.manifest.get('requires') or {}, 'requires', {'esphome', 'psram', 'plugins', 'features'})
        out['requires'] = {'psram': bool(requires.get('psram', False)),
                           'plugins': [_id(plugin, f'requires.plugins[{i}]')
                                       for i, plugin in enumerate(_list(requires.get('plugins'), 'requires.plugins', 8))],
                           'features': _features(requires.get('features'), 'requires.features', self.strict, keep_unknown=True)}
        if out['id'] in out['requires']['plugins']:
            raise ManifestError('requires.plugins', 'a plugin cannot need itself')
        out['provides'] = _features(self.manifest.get('provides'), 'provides', self.strict)
        for i, name in enumerate(out['provides']):
            if name in BOARD_ONLY:
                raise ManifestError(f'provides[{i}]', 'a board brings this one itself, never a plugin')
        if set(out['provides']) & set(out['requires']['features']):
            raise ManifestError('provides', 'a plugin cannot need a feature it brings itself')
        if 'esphome' in requires:
            if not isinstance(requires['esphome'], str) or not re.match(r'^\d{4}\.\d+\.\d+$', requires['esphome']):
                raise ManifestError('requires.esphome', 'an ESPHome version such as 2026.6.2')
            out['requires']['esphome'] = requires['esphome']
        self.flag(requires, 'psram', 'requires')

    def boards(self):
        boards = self.manifest.get('boards', 'any')
        if boards != 'any':
            boards = _strings(boards, 'boards')
            if not boards or not all(ID.match(board) for board in boards):
                raise ManifestError('boards', '"any", or a list of board keys from boards.yaml')
        self.out['boards'] = boards
        self.out['flash_kb'] = _number(self.manifest.get('flash_kb', 0), 'flash_kb', 0, 8192)

    def permissions(self):
        permissions = _object(self.manifest.get('permissions') or {}, 'permissions',
                              {'read_entities', 'home_assistant_actions', 'network', 'ha_commands'})
        network = [host.lower() for host in _strings(permissions.get('network'), 'permissions.network', 8)]
        for i, host in enumerate(network):
            if not HOST.match(host) or is_private_host(host):
                raise ManifestError(f'permissions.network[{i}]', 'a public host name, such as api.example.org')
        self.out['permissions'] = {
            'read_entities': _strings(permissions.get('read_entities'), 'permissions.read_entities'),
            'home_assistant_actions': _strings(permissions.get('home_assistant_actions'), 'permissions.home_assistant_actions'),
            'network': network,
            'ha_commands': _strings(permissions.get('ha_commands'), 'permissions.ha_commands', 8),
        }
        for i, command in enumerate(self.out['permissions']['ha_commands']):
            plain = ':' not in command
            if not HA_COMMAND.match(command) or (plain and command.split('/')[0] in FORBIDDEN_COMMANDS):
                raise ManifestError(f'permissions.ha_commands[{i}]', 'a Home Assistant websocket command such as '
                                                                     'history/history_during_period, or call_service:<domain>.<service> '
                                                                     'for an action that answers')

    def attributes(self):
        network = self.out['permissions']['network']
        attributes = _strings(self.manifest.get('attributes'), 'attributes', len(ATTRIBUTES))
        if any(attribute not in ATTRIBUTES for attribute in attributes):
            raise ManifestError('attributes', f'only {", ".join(ATTRIBUTES)}')
        self.out['attributes'] = attributes
        if 'cloud' in attributes or network:
            privacy = self.manifest.get('privacy')
            if not isinstance(privacy, str) or not privacy.startswith('https://'):
                raise ManifestError('privacy', 'a plugin that reaches a service outside the home links its privacy '
                                               'statement (https://...)')
            self.out['privacy'] = privacy
        if network and 'cloud' not in attributes:
            raise ManifestError('attributes', 'a plugin with permissions.network has the attribute cloud')

    def input(self, item, where):
        item = _object(item, where, {'id', 'kind', 'scope', 'label', 'hint', 'domains'}, ('id', 'kind', 'label'))
        if item['kind'] not in INPUT_KINDS:
            raise ManifestError(f'{where}.kind', f'one of {", ".join(INPUT_KINDS)}')
        # An entity the plugin's ESPHome part reads itself (a `homeassistant` sensor): which domains it takes.
        domains = _strings(item.get('domains'), f'{where}.domains', 8)
        if (item['kind'] == 'entity') != bool(domains) or not all(DOMAIN.match(domain) for domain in domains):
            raise ManifestError(f'{where}.domains', 'an input of kind entity names its domains, such as [calendar]')
        scope = item.get('scope', 'all' if item['kind'] == 'secret' else 'screen')
        if scope not in ('all', 'screen'):
            raise ManifestError(f'{where}.scope', 'all or screen')
        return {'id': _id(item['id'], f'{where}.id'), 'kind': item['kind'], 'scope': scope, 'domains': domains,
                'label': self.text(item, 'label', where), 'hint': self.text_or_none(item, 'hint', where)}

    def part(self, item, where):
        item = _object(item, where, {'id', 'file', 'label', 'hint', 'flash_kb', 'default', 'features'}, ('id', 'file', 'label'))
        if not isinstance(item['file'], str) or not re.match(r'^[a-z0-9_/-]+\.yaml$', item['file']) or '..' in item['file']:
            raise ManifestError(f'{where}.file', 'a .yaml file inside the plugin, such as parts/tests.yaml')
        return {'id': _id(item['id'], f'{where}.id'), 'file': item['file'],
                'label': self.text(item, 'label', where), 'hint': self.text_or_none(item, 'hint', where),
                'flash_kb': _number(item.get('flash_kb', 0), f'{where}.flash_kb', 0, 8192),
                'default': bool(item.get('default', False)),
                # A part that uses a feature when the screen has one (0.7): offered, and built, only then. A voice plugin
                # answers out loud with a part that needs a speaker, and listens without one.
                'features': _features(item.get('features'), f'{where}.features', self.strict, keep_unknown=True)}

    # ----- What it draws: tiles and screensavers

    def tile(self, item, where):
        item = _object(item, where, {'id', 'name', 'icon', 'sizes', 'memory', 'domains', 'data', 'options', 'example', 'preview',
                                     'attributes', 'has_attributes', 'fields', 'pictures', 'from_device', 'places'},
                       ('id', 'name', 'sizes', 'memory'))
        tile = {'id': _id(item['id'], f'{where}.id'), 'name': self.text(item, 'name', where), 'icon': self.icon(item, where),
                **self.sizes(item['sizes'], f'{where}.sizes'),
                'memory': _number(item['memory'], f'{where}.memory', 64, MAX_TILE_BYTES, whole=True),
                'pictures': self.pictures(item, where), 'places': self.places(item, where)}
        tile.update(self.drawn_from(item, where, 'a tile'))
        tile['options'] = self.options(item, where, MAX_OPTIONS)
        if any(option['kind'] == 'entity' for option in tile['options']):
            needs_api('an option of kind entity', f'{where}.options', self.out['api'], ENTITY_OPTION_API)
        check_options(tile['options'], f'{where}.options', self.out['api'])
        tile['from_device'] = self.from_device(item, where, tile['options'])
        self.keep_options(tile['id'], tile['options'])
        if 'example' in item:
            tile['example'] = self.text(item, 'example', where)
        if 'preview' in item:
            tile['preview'] = self.preview(item['preview'], f'{where}.preview', tile)
        return tile

    def places(self, item, where):
        """Where on a page the tile may stand (0.36): the grid, as every tile before it, the console at the top or the
        column of widgets at the left. A tile that names only `column` is offered there alone."""
        if 'places' not in item:
            return ['grid']
        needs_api('"places"', f'{where}.places', self.out['api'], PLACES_API)
        places = _strings(item['places'], f'{where}.places', len(PLACES))
        if not places or any(place not in PLACES for place in places):
            raise ManifestError(f'{where}.places', f'one or more of {", ".join(PLACES)}')
        return [place for place in PLACES if place in places]

    def sizes(self, sizes, where):
        """A tile takes the rectangles from min to max, and the whole page with `full: true` (0.25). `full: true` without
        min and max: only the whole page. `takeover: true` (0.38): as the whole page it can take the page over, which
        the person switches on per tile."""
        sizes = _object(sizes, where, {'min', 'max', 'full', 'takeover'})
        full, takeover = bool(sizes.get('full', False)), bool(sizes.get('takeover', False))
        if takeover:
            needs_api('"takeover"', f'{where}.takeover', self.out['api'], TAKEOVER_API)
            if not full:
                raise ManifestError(f'{where}.takeover', 'only with full: true, as a tile takes over the page it is the whole of')
        if full and 'min' not in sizes and 'max' not in sizes:
            return {'min': None, 'max': None, 'full': True, 'takeover': takeover}
        low, high = span(sizes.get('min')), span(sizes.get('max'))
        if not low or not high:
            raise ManifestError(where, 'min and max as columns x rows, such as 1x1 and 2x2')
        if low[0] > high[0] or low[1] > high[1]:
            raise ManifestError(where, 'min must not be larger than max')
        return {'min': sizes['min'], 'max': sizes['max'], 'full': full, 'takeover': takeover}

    def drawn_from(self, item, where, what):
        """What a tile or a screensaver's own step is drawn from: an entity of the `domains` it names (as a tap action and an
        input of kind entity do; the inspector offers the entities of those domains), with the attributes it names and the
        fields taken out of them, and a fetch (`data`)."""
        domains = _strings(item.get('domains'), f'{where}.domains', 8)
        if not all(DOMAIN.match(domain) for domain in domains):
            raise ManifestError(f'{where}.domains', 'Home Assistant domains, such as [climate]')
        out = {'domains': domains}
        # `attributes`: what it gets of its entity besides the state, bounded as every tile's. `has_attributes` (0.5): the
        # ones an entity must have to be offered: `[raw_today]` keeps the inspector's list to the price sensors among a
        # home's hundreds. Only the list: a tile keeps its entity when an attribute is gone for a while (an entity that is
        # unavailable has none).
        for field, most, example in (('attributes', MAX_ATTRIBUTES, 'next_date'), ('has_attributes', MAX_HAS_ATTRIBUTES, 'raw_today')):
            names = _strings(item.get(field), f'{where}.{field}', most)
            if names and not domains:
                raise ManifestError(f'{where}.{field}', f'only {what} with "domains" belongs to an entity and has {field}')
            if not all(ATTRIBUTE.match(name) for name in names):
                raise ManifestError(f'{where}.{field}', f'attribute names such as {example}')
            out[field] = names
        # Fields taken out of the entity's attributes (0.5), with the map's paths and kinds: `raw_today[*].value` as
        # numbers is one list of prices instead of a list of objects the screen has no room for.
        out['fields'] = {}
        if 'fields' in item:
            if not domains:
                raise ManifestError(f'{where}.fields', f'only {what} with "domains" belongs to an entity and has fields')
            out['fields'] = check_fields(item['fields'], f'{where}.fields', api=self.out['api'])
            for name in out['fields']:
                if name in out['attributes'] or name in ('state', 'name'):
                    raise ManifestError(f'{where}.fields.{name}', 'a field is named apart from the attributes, state and name')
        if 'data' in item:
            if item['data'] not in self.fetch_ids:
                raise ManifestError(f'{where}.data', 'must name a fetch of this plugin')
            out['data'] = item['data']
        return out

    def options(self, item, where, most):
        options = [check_option(option, f'{where}.options[{i}]', self.keys, self.fetch_ids)
                   for i, option in enumerate(_list(item.get('options'), f'{where}.options', most))]
        _unique(options, f'{where}.options')
        return options

    def keep_options(self, key, options):
        self.options_of[key] = {option['id']: option for option in options}
        for option in options:
            if option.get('options_from'):
                self.choice_lists.add(option['options_from'])
                if option.get('search'):
                    self.searched.add(option['options_from'])

    def from_device(self, item, where, options):
        """Its entity options filled from one device (0.26): the inspector offers the Home Assistant devices that have an
        entity for two or more of them, and one choice sets those options. Nothing of it is kept: the options are."""
        wanted = self.flag(item, 'from_device', where)
        if 'from_device' in item:
            needs_api('"from_device"', f'{where}.from_device', self.out['api'], OPTIONS_API)
        if wanted and sum(1 for option in options if option['kind'] == 'entity'
                          and (option.get('device_class') or option.get('matches'))) < 2:
            raise ManifestError(f'{where}.from_device', 'needs two or more options of kind entity that say which entities '
                                                        'they are for ("device_class" or "matches")')
        return wanted

    @staticmethod
    def preview(preview, where, tile):
        if 'data' not in tile and not tile['domains']:
            raise ManifestError(where, 'a preview is drawn from the tile\'s data or entity: it needs "data" or "domains"')
        preview = _object(preview, where, set(PREVIEW))
        for key, value in preview.items():
            if not isinstance(value, str) or not 0 < len(value) <= 64:
                raise ManifestError(f'{where}.{key}', 'a text of at most 64 characters')
        if 'value' in preview and 'countdown' in preview:
            raise ManifestError(where, 'either "value" or "countdown"')
        return dict(preview)

    def saver(self, item, where):
        """A screensaver (0.14). A face draws a step the screen already has (`step: clock`, `media`, `photos`) from the
        step's own contract; a step of its own (`step: own`) draws from a fetch (`data`) and/or an entity (`domains`,
        `attributes`, `fields`, as a tile of an entity), and says when it has something to show (`when`)."""
        item = _object(item, where, {'id', 'name', 'icon', 'step', 'memory', 'pictures', 'taps', 'moves', 'backdrop',
                                     'options', 'example', 'data', 'domains', 'attributes', 'fields', 'when'},
                       ('id', 'name', 'step', 'memory'))
        saver = {'id': _id(item['id'], f'{where}.id'), 'name': self.text(item, 'name', where), 'icon': self.icon(item, where)}
        if item['step'] not in SAVER_STEPS:
            raise ManifestError(f'{where}.step', f'one of {", ".join(SAVER_STEPS)}')
        # Among its pictures, `step:` is the step's own (the cover, the photo).
        saver.update(step=item['step'], memory=_number(item['memory'], f'{where}.memory', 64, MAX_TILE_BYTES, whole=True),
                     pictures=self.pictures(item, where), taps=self.flag(item, 'taps', where), moves=self.flag(item, 'moves', where),
                     backdrop=self.flag(item, 'backdrop', where))
        # `backdrop` (0.14): the screen shows the step's own picture under the saver, over the whole glass and moving
        # where the person chose so (the photos' motion), and the saver draws over it. Only a step with a picture.
        if saver['backdrop'] and saver['step'] not in ('media', 'photos'):
            raise ManifestError(f'{where}.backdrop', 'only a face of the music or the photos has the step\'s picture under it')
        own = saver['step'] == 'own'
        for field in ('data', 'domains', 'attributes', 'fields', 'when'):
            if field in item and not own:
                raise ManifestError(f'{where}.{field}', f'only a step of its own (step: own) has "{field}": a face draws '
                                                        f'from its step')
        saver.update(self.drawn_from(item, where, 'a step'))
        if own:
            saver['when'] = self.when(item, where, saver)
        saver['options'] = self.options(item, where, MAX_SAVER_OPTIONS)
        if any(option['kind'] == 'entity' for option in saver['options']):
            raise ManifestError(f'{where}.options', 'an option of kind entity belongs to a tile; a screensaver step of an '
                                                    'entity names its domains')
        check_options(saver['options'], f'{where}.options', self.out['api'])
        saver['options_key'] = f'saver:{saver["id"]}'
        self.keep_options(saver['options_key'], saver['options'])
        if 'example' in item:
            saver['example'] = self.text(item, 'example', where)
        return saver

    def when(self, item, where, saver):
        """When a step of its own has something to show."""
        when = item.get('when', 'always')
        # 0.33: a step of what the screen has itself (the photos of its SD card), which says so with `when: always`.
        if 'data' not in saver and not saver['domains']:
            if item.get('when') != 'always':
                raise ManifestError(where, 'a step of its own draws from a fetch ("data") or an entity ("domains"), or with '
                                           '"when: always" from what the screen has itself, such as its SD card')
            needs_api('a step without "data" or "domains"', where, self.out['api'], SD_API)
        if isinstance(when, dict):
            when = _object(when, f'{where}.when', {'state'}, ('state',))
            states = _strings(when['state'], f'{where}.when.state', 16)
            if not states or not saver['domains']:
                raise ManifestError(f'{where}.when.state', 'the states of its entity in which the step shows, such as '
                                                           '[rainy, pouring]; it needs "domains"')
            return {'state': states}
        if when == 'data' and 'data' not in saver:
            raise ManifestError(f'{where}.when', '"data" needs a fetch ("data")')
        if when not in ('always', 'data'):
            raise ManifestError(f'{where}.when', 'always, data, or {state: [...]}')
        return when

    # ----- What it asks the web and Home Assistant for

    def fetches(self):
        fetches = [self.fetch(item, f'fetch[{i}]') for i, item in enumerate(self.raw_fetches)]
        _unique(fetches, 'fetch')
        for fetch in fetches:
            fills_choices = fetch['id'] in self.choice_lists
            if fills_choices and 'value' not in fetch['map']:
                raise ManifestError(f'fetch.{fetch["id"]}.map', 'a fetch that fills a list of choices maps "value" and "label"')
            if not fills_choices and 'fields' not in fetch['map']:
                raise ManifestError(f'fetch.{fetch["id"]}.map', 'a fetch a tile shows maps "fields"')
        self.out['fetch'] = fetches
        self.out['sends'] = sends(self.out)

    def fetch(self, item, where):
        named = item.get('id') if isinstance(item, dict) else None
        drawn = [*self.out['tiles'], *self.out['savers']]
        of = lambda drawing: self.options_of[drawing.get('options_key', drawing['id'])]
        shown = [drawing for drawing in drawn if drawing.get('data') == named]
        users = [drawing for drawing in drawn if drawing.get('data') == named
                 or any(option.get('options_from') == named for option in drawing['options'])]
        # The options of the tiles that use it; an option is a list only when it is one in every tile that has it.
        options = {}
        for key, option in (pair for drawing in users for pair in of(drawing).items()):
            if key in options and bool(options[key].get('multiple')) != bool(option.get('multiple')):
                options[key] = {**option, 'multiple': None, 'mixed': True}
            else:
                options.setdefault(key, option)
        return check_fetch(item, where, self.out['permissions']['network'], self.out['inputs'], options, self.choice_lists,
                           self.searched, [of(drawing) for drawing in shown], bool(users), self.out['api'])

    def previews(self):
        """Whether each tile's preview names fields the tile has: known only now, with the fetches read."""
        for i, tile in enumerate(self.out['tiles']):
            fields = self.fields_of(tile) if 'preview' in tile else {}
            for key, value in tile.get('preview', {}).items():
                for name in [value] if key == 'countdown' else PLACEHOLDER.findall(value):
                    if name not in fields:
                        raise ManifestError(f'tiles[{i}].preview.{key}', f'"{name}" is no field of the tile\'s data')
                if key == 'countdown' and fields[value]['as'] != 'epoch':
                    raise ManifestError(f'tiles[{i}].preview.countdown', f'"{value}" must be a field with "as: epoch"')

    def fields_of(self, tile):
        """The fields of its fetch; for a tile of an entity its state, its name, the attributes it names (a moment as
        seconds) and the fields it takes out of them."""
        if tile.get('data'):
            return next(fetch for fetch in self.out['fetch'] if fetch['id'] == tile['data'])['map'].get('fields') or {}
        return {**{name: {'as': 'text'} for name in ('state', 'name', *tile['attributes'])},
                **{name: {'as': 'epoch'} for name in tile['attributes'] if name.endswith(('_at', '_time', 'date'))},
                **tile['fields']}

    def answers(self):
        """What the screen gets of an answer to a command of `permissions.ha_commands` (0.5): its fields, as a fetch's, so
        96 prices of a quarter of an hour arrive as one list of numbers instead of 8 KB of objects cut to a quarter. A
        command without an entry here sends its answer as it is, bounded."""
        answers = {}
        for i, item in enumerate(_list(self.manifest.get('answers'), 'answers', MAX_ANSWERS)):
            where = f'answers[{i}]'
            item = _object(item, where, {'command', 'fields'}, ('command', 'fields'))
            command = item['command']
            if command not in self.out['permissions']['ha_commands']:
                raise ManifestError(f'{where}.command', 'must be a command of permissions.ha_commands')
            if command in answers:
                raise ManifestError(f'{where}.command', f'"{command}" is mapped twice')
            answers[command] = check_fields(item['fields'], f'{where}.fields', api=self.out['api'])
        return [{'command': command, 'fields': fields} for command, fields in answers.items()]

    # ----- What it adds around the tiles

    def card(self, item, where):
        """A card over the page, with places for pictures as a tile's (0.13)."""
        item = _object(item, where, {'id', 'name', 'wide', 'pictures'}, ('id', 'name'))
        return {'wide': self.flag(item, 'wide', where), 'id': _id(item['id'], f'{where}.id'),
                'name': self.text(item, 'name', where), 'pictures': self.pictures(item, where)}

    def popup(self, item, where):
        """Places for pictures in a popup (0.27): a popup's ui::picture asks as a card's does (owner plugin_card, answered
        as "pcard"), so a popup names its id and how many places it has, and shares the ids of the cards. Its pictures come
        from a host of permissions.network only: a popup is shown for no entity."""
        item = _object(item, where, {'id', 'pictures'}, ('id', 'pictures'))
        popup = {'id': _id(item['id'], f'{where}.id'), 'pictures': self.pictures(item, where, least=1)}
        if any(popup['id'] == card['id'] for card in self.out['cards']):
            raise ManifestError(f'{where}.id', f'"{popup["id"]}" is a card too: a card and a popup share their ids')
        return popup

    def tap_action(self, item, where):
        item = _object(item, where, {'id', 'label', 'domains', 'card'}, ('id', 'label', 'domains'))
        domains = _strings(item['domains'], f'{where}.domains', 16)
        if not domains or not all(DOMAIN.match(domain) for domain in domains):
            raise ManifestError(f'{where}.domains', 'Home Assistant domains, such as climate')
        if 'card' in item and not any(item['card'] == card['id'] for card in self.out['cards']):
            raise ManifestError(f'{where}.card', 'must name a card of this plugin')
        return {'id': _id(item['id'], f'{where}.id'), 'label': self.text(item, 'label', where), 'domains': domains,
                'card': item.get('card')}

    def bar_item(self, item, where):
        item = _object(item, where, {'id', 'label', 'icon', 'example'}, ('id', 'label'))
        return {'icon': self.icon(item, where), 'id': _id(item['id'], f'{where}.id'), 'label': self.text(item, 'label', where),
                'example': self.text_or_none(item, 'example', where)}

    def setting(self, item, where):
        """A setting as the editor shows it under Screen settings: an ESPHome entity of its plugin.yaml, by the end of the
        entity's id on the screen's device ("waste_in_top_bar"). A key is the entity's name in plugin.yaml as ESPHome writes
        it in an id ("Tap sound" is tap_sound), which is also the end of its entity id until someone renames it. A switch,
        number, select, text or button (0.6); `status` (0.6) names a text sensor the row shows beside a button, live
        ("Heard: Okay Nabu")."""
        item = _object(item, where, {'key', 'label', 'hint', 'status'}, ('key', 'label'))
        for field in ('key', 'status'):
            if field in item and (not isinstance(item[field], str) or not WORD.match(item[field])):
                raise ManifestError(f'{where}.{field}', 'the name of the entity in plugin.yaml as an id: "Tap sound" is tap_sound')
        return {'key': item['key'], 'label': self.text(item, 'label', where), 'hint': self.text_or_none(item, 'hint', where),
                'status': item.get('status')}

    def signals(self):
        """What it tells Home Assistant's automations and does for them (0.35, signals.py), under its own id as the source."""
        for kind in ('events', 'actions'):
            if self.manifest.get(kind):
                needs_api(f'"{kind}"', kind, self.out['api'], SIGNALS_API)
                if self.out['id'] in EVENT_PARTS:
                    raise ManifestError('id', f'"{self.out["id"]}" is a part of Events itself: a plugin with events or actions has another')
            self.out[kind] = declared(self.manifest.get(kind), kind, kind, lambda value, where: _text_key(value, where, self.keys))


def missing_texts(manifest, english):
    """Raise when translations/en.json lacks a text the manifest names."""
    app = (english or {}).get('app') if isinstance(english, dict) else None
    if not isinstance(app, dict):
        raise ManifestError('translations/en.json', 'needs a part "app" with the texts the editor shows')
    for key in manifest['text_keys']:
        if not isinstance(app.get(key), str) or not app[key].strip():
            raise ManifestError('translations/en.json', f'part "app" lacks "{key}"')
    screen = english.get('screen', {})
    if not isinstance(screen, dict) or not all(isinstance(v, str) for v in screen.values()):
        raise ManifestError('translations/en.json', 'part "screen" holds texts only')


def texts(manifest, translations):
    """The words the editor shows for this plugin, per key and language: {key: {lang: text}}. English is always there
    (checked); another language may lack a key, and the editor then falls back to English and says so."""
    out = {}
    for key in manifest['text_keys']:
        out[key] = {lang: data['app'][key] for lang, data in translations.items()
                    if isinstance(data, dict) and isinstance(data.get('app'), dict)
                    and isinstance(data['app'].get(key), str)}
    return out


def complete_languages(manifest, translations):
    """The languages whose part "app" has every key the manifest names, and whose part "screen" has every key English
    has."""
    english = set((translations.get('en') or {}).get('screen') or {})
    done = []
    for lang, data in sorted(translations.items()):
        if not isinstance(data, dict):
            continue
        app, screen = data.get('app') or {}, data.get('screen') or {}
        if all(key in app for key in manifest['text_keys']) and english <= set(screen):
            done.append(lang)
    return done


def permission_hash(manifest):
    """What a person agreed to, as one short fingerprint: when an update asks for more, it differs."""
    import hashlib
    import json
    # The rights of plugin API 0.1 always count; a kind of right added since counts only when the plugin asks for it,
    # so a new kind in this app never makes every installed plugin ask again.
    first = ('read_entities', 'home_assistant_actions', 'network')
    permissions = {key: value for key, value in manifest['permissions'].items() if key in first or value}
    data = {'permissions': permissions, 'attributes': sorted(manifest['attributes'])}
    # What its fetches send of the person's Home Assistant (0.27, sends): per host the option.attribute pairs, only when
    # there are any, so a plugin that sends none keeps the fingerprint it had. A fetch's id is no right: a new name for
    # the same sending asks nothing again; a new attribute, or another host, does.
    sent = {}
    for item in manifest.get('sends') or sends(manifest):
        sent.setdefault(item['host'], set()).update(item['reads'])
    if sent:
        data['sends'] = {host: sorted(pairs) for host, pairs in sorted(sent.items())}
    return hashlib.sha256(json.dumps(data, sort_keys=True).encode()).hexdigest()[:16]
