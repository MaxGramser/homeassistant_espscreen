"""What a tile can be: the entity types and built-in cards, their faces, taps, controls and colours, from the tile catalogue
(docs/CATALOGUE.md), with the firmware each one asks for."""
import re

import catalogue
import text_tile
import tile_icons
from i18n import english, screen_t, t
from core.grid import span_of


# The entity types a tile shows, as the tile catalogue has them (catalogue/*.yaml, catalogue.py): a type exists here only
# where it has a file there, which comes after the firmware's UI for it (docs/CATALOGUE.md).
DOMAINS = catalogue.DOMAINS

# Built-in cards without a Home Assistant entity; firmware 0.2.14+ renders them. The names in English: a screen gets them in
# its language and the editor in its own (builtin_name, app 0.2.90).
BUILTIN = {'screen.clock': 'Clock', 'screen.nightstand': 'Bedside clock', 'screen.settings': 'Settings', 'screen.map': 'Map', 'screen.energy': 'Energy', 'screen.text': 'Template', 'screen.call': 'Call', 'screen.energy_today': 'Used today', 'screen.solar_today': 'Solar today', 'screen.button': 'Button', **{f'screen.page_{n}': f'Go to page {n}' for n in range(1, 33)}}

# A navigation tile (firmware 0.2.62+): screen.page_<n> goes to page n, up to page 32 on a board that holds that many
# (firmware 0.34.0+); whether the screen has page n is the screen's Grid's to say. Firmware 0.2.65+ takes the same one on several
# pages (a "Back to page 1" on every page), firmware 0.16.0+ any entity on several tiles (GitHub #83) but the bedside
# clock, whose keys name it by its entity.
PAGE_TILE = 'screen.page_'


def page_target(entity):
    """The page a navigation tile opens, counted from one; 0 for any other entity."""
    return int(entity[len(PAGE_TILE):]) if isinstance(entity, str) and entity in BUILTIN and entity.startswith(PAGE_TILE) else 0


def builtin_name(entity, text=screen_t):
    """A built-in card's name in the screens' language, for the tile on the screen; `text=t` gives the editor's."""
    page = page_target(entity)
    if page:
        return text('addon.screen.builtin.page', page=page)
    # The settings tile is named like the settings page it opens.
    if entity == 'screen.nightstand':
        return text('addon.screen.builtin.nightstand')
    if entity == MAP_TILE:
        return text('addon.screen.builtin.map')
    if entity == ENERGY_TILE:
        return text('addon.screen.builtin.energy')
    if entity == text_tile.TEXT_TILE:
        return text('addon.screen.builtin.text')
    if entity == 'screen.call':
        return text('addon.screen.builtin.call')
    if entity == 'screen.energy_today':
        return text('addon.screen.builtin.energy_today')
    if entity == 'screen.solar_today':
        return text('addon.screen.builtin.solar_today')
    if entity == 'screen.button':
        return text('addon.screen.builtin.button')
    return text('screen.settings.title' if entity == 'screen.settings' else 'addon.screen.builtin.clock')


# A camera or an image entity opens full screen on a Guition with firmware 0.2.57+ (docs/PICTURES.md).
CAMERA_DOMAINS = frozenset(('camera', 'image'))
CAMERA_MIN_FIRMWARE = (0, 2, 57)

# A live picture on a camera tile ("display": "live", app 0.2.91): firmware from here asks for the page's strip.
LIVE_MIN_FIRMWARE = (0, 2, 77)

# The paces a live tile may choose, in seconds (5 and 10 since app 0.3.13; every firmware with live pictures takes
# 5 to 3600), and the one it has when it chose none.
LIVE_REFRESH = tuple(catalogue.of_type('camera')['picture']['refresh'])
LIVE_REFRESH_DEFAULT = 15

# A media tile's album cover in the icon's place ("display": "cover", app 0.2.92): the same strip, firmware from here.
COVER_TILE_MIN_FIRMWARE = (0, 2, 78)

# A new clock starts with the fan (app 0.4.118, the clock library): a screen without the library draws it as the calm dial.
CLOCK_DEFAULT_DISPLAY = 'fan'

# The bedside clock (firmware 0.8.0+): a clock that always takes the whole page, digits as large as the page allows and
# up to three keys under them, each a tile of its own (a lamp, a temperature, a lock). It starts without a card behind
# it, so the digits stand on the dark page at night; any background can still be chosen.
NIGHTSTAND = 'screen.nightstand'
NIGHTSTAND_MIN_FIRMWARE = (0, 8, 0)
NIGHTSTAND_KEYS = 3

# A key is a tile without a cell of its own (app 0.4.12): in the compiled tiles it names the tile it stands under
# (`in`, that tile's entity: the bedside clock, which is on a screen once) and its place there (`key`, from 0), and it follows the placed
# tiles. The tiles that hold keys and how many each holds; a key takes a tile's own settings but its size, and any
# domain but a picture, which has no round form.
KEY_HOLDERS = {NIGHTSTAND: NIGHTSTAND_KEYS}

# A key's name under its circle can be hidden (`overlay`: "none", firmware 0.17.0+), as a picture's name on it can.
KEY_OPTIONS = ('icon', 'tap', 'action', 'guard', 'overlay')

# A tile's name and its second line roll by when they are too wide for their room (firmware dev); "off" ends them in dots.
SCROLL_OPTIONS = ('name_scroll', 'sub_scroll')
KEY_DOMAINS = catalogue.key_domains()


def is_key(tile):
    """A key of a bedside clock: a tile that stands under another instead of in a cell."""
    return 'in' in tile


def placed(tiles):
    """The tiles that have a cell: every tile but the keys."""
    return [tile for tile in tiles if 'in' not in tile]


# The media card with its cover (app 0.2.77): firmware from here draws it and asks for the cover.
COVER_MIN_FIRMWARE = (0, 2, 64)

# The first firmware of the three types below is the `firmware:` of their file in catalogue/, named here for the tests.
# An alarm panel as a tile with its card and keypad (components/smart_display/alarm_panel.h); older firmware refuses the
# domain, so a layout with one waits for the update.
ALARM_MIN_FIRMWARE = catalogue.parse_version(catalogue.of_type('alarm_control_panel')['firmware'])

# A lock as a tile with its card (components/smart_display/lock_panel.h): locks with one tap, unlocks after a second, the
# alarm panel's keypad for a code. Older firmware refuses the domain, so a layout with one waits for the update.
LOCK_MIN_FIRMWARE = catalogue.parse_version(catalogue.of_type('lock')['firmware'])

# How far a lock's tile may go (the `guard` option): unlock after a second tap, or lock only.
LOCK_GUARDS = tuple(catalogue.of_type('lock')['guards'])

# Where a cover's slats stand open (the `tilt_open` option): 100 as Home Assistant's rule has it, the default and never
# stored, or 50 for a blind that reports 0 and 100 as closed one way and the other (catalogue/cover.yaml).
COVER_TILT_OPEN = tuple(catalogue.of_type('cover')['tilt_open'])

# How a cover is drawn (docs/COVERS.md): its kind, the edge it closes from, its style and its cloth. `auto`, the first
# of each, is never stored; firmware that does not know an option reads past it.
COVER_DRAWN = {key: tuple(values) for key, values in catalogue.of_type('cover')['drawn'].items() if key != 'sides'}

# The hello flag of a screen that draws a cover as a window (module cover_window): it gets the sun's times for the light.
COVER_WINDOW = 'cover_window'

# The module of a screen that draws a light as its glow and the weather as its sky (docs/SCENES.md).
SCENE_TILES = 'scene_tiles'

# An automation as a tile (GitHub #62): a tap switches it on or off and holding runs its actions, or with the tap option
# `run` the other way round. Older firmware refuses the domain, so a layout with one waits for the update.
AUTOMATION_MIN_FIRMWARE = catalogue.parse_version(catalogue.of_type('automation')['firmware'])

# The attributes of its entity a tile sends the screen are the tile catalogue's (catalogue.attributes): every tile's in
# catalogue/_tile.yaml, ATTRS here, and a type's own in its file (a humidifier's range and modes, a text's mode, the
# assumed state of a lock, a player and a cover, a weather's week for a screen that draws it). Every other stays here.
ATTRS = frozenset(catalogue.TILE_ATTRIBUTES)

# A text (text, input_text, firmware 0.61.0, docs/TEXT_ENTITY.md): its state is its value, sent whole (TEXT_STATE_BYTES).
TEXT_DOMAINS = ('text.', 'input_text.')

# Home Assistant's longest state is 255 characters (MAX_LENGTH_STATE_STATE): a text's value travels whole, so its field
# on the screen never sends back a value cut short; any other state is cut to what a tile shows.
STATE_BYTES, TEXT_STATE_BYTES = 160, 4 * 255

# The attributes of a tile that are only shown, never read as a state or sent back: they go through `words`.
SHOWN_ATTRS = frozenset(('media_title',))

# The hello flag of a screen that draws the weather card's week (weather_week.h): seven days with their weekday, the
# next 48 hours with their hour, and the attributes catalogue/weather.yaml sends such a screen alone.
WEATHER_WEEK = 'weather_week'

# Attributes whose boolean value the screen needs; every other bool stays behind.
BOOL_ATTRS = frozenset(['is_volume_muted', 'code_arm_required', 'assumed_state'])

# The lists a thermostat's card shows as a row of keys, or past six as a list it pages through (firmware 0.73.0,
# CLIMATE_ROW_MOST in tile_controls.h): an air conditioner with nine fan speeds sends all nine. They run to sixty-four,
# as long as the list stays within the 512 bytes the screen keeps of one (runtime_tiles::list), which would drop the
# whole list. Older firmware reads the first six and leaves the rest.
ROW_LISTS, ROW_LIST_MOST, ROW_LIST_BYTES = frozenset(('hvac_modes', 'fan_modes', 'swing_modes', 'preset_modes', 'available_modes')), 64, 512

# The labels in English, as the Claude skill writes them; the editor gets them in its language (backgrounds()).
TILE_BACKGROUNDS = {
    'auto': {'label': 'Default', 'color': None},
    # No card behind the tile: contents keep their size and place on the screen background.
    'none': {'label': 'None', 'color': None},
    'red': {'label': 'Red', 'color': '#FADADD'},
    'orange': {'label': 'Orange', 'color': '#FFE1C6'},
    'yellow': {'label': 'Yellow', 'color': '#FFF0C2'},
    'green': {'label': 'Green', 'color': '#D9EEDC'},
    'mint': {'label': 'Mint', 'color': '#D5F0EA'},
    'blue': {'label': 'Blue', 'color': '#D9EAFB'},
    'purple': {'label': 'Purple', 'color': '#E9DDF5'},
    'pink': {'label': 'Pink', 'color': '#F7DDEC'},
    'gray': {'label': 'Gray', 'color': '#E5E7EB'},
}


def backgrounds():
    """TILE_BACKGROUNDS with their labels in the editor's language (app 0.2.90)."""
    return {name: {**item, 'label': t(f'addon.labels.backgrounds.{name}')} for name, item in TILE_BACKGROUNDS.items()}


# Display modes per domain, as the catalogue has them; a type that only has standard and watch (large value) is left out.
DISPLAYS = {domain: tuple(catalogue.display_keys(domain)) for domain in sorted(DOMAINS)
            if catalogue.display_keys(domain) != ['standard', 'watch']}

# A live picture on a 1x2 or 2x2 tile fills the card (app 0.3.8, firmware 0.3.3): cut to fill it or whole on black, with
# its name on it or nothing. The first choice of each is the default and is never stored.
PICTURE_OPTIONS = {key: tuple(catalogue.of_type('camera')['picture'][key]) for key in ('fit', 'overlay')}

# A map on a person tile ("display": "map", app 0.4.33, docs/MAP.md): the app draws the card and it travels in the page's
# picture strip like a live camera. How it frames its people and how far out it reaches; the first choice of each is the
# default and is never stored. `map` lists who rides along beside the tile's own person, people and device trackers.
# None of it reaches a screen (screen_options): the screen gets pixels, never a place.
MAP_CARD = catalogue.of_type('person')['map']
MAP_OPTIONS = {key: tuple(MAP_CARD[key]) for key in ('framing', 'distance', 'follow', 'markers', 'names', 'zones', 'streets', 'look')}

# The map of the screen's own cards (app 0.4.36, firmware 0.21.0): the same map without a person of its own, following
# everyone Home Assistant knows the place of or the people and trackers chosen (`follow`).
MAP_TILE = 'screen.map'
MAP_TILE_MIN_FIRMWARE = (0, 21, 0)

# The energy card (app 0.4.77, firmware 0.47.0): the house's power now, drawn as Home Assistant's own live view and
# power-flow-card-plus draw it, from the Energy settings (energy_flow.py). It is a diagram and nothing else.
ENERGY_TILE = 'screen.energy'
ENERGY_MIN_FIRMWARE = (0, 47, 0)

# How the energy card shows power along a line (catalogue/screen.yaml `energy`): running dots, the default and never
# stored, or calm lines with an arrow. A firmware that doesn't know the choice keeps the dots.
ENERGY_FLOWS = tuple(catalogue.of_type('screen')['energy']['flow'])

# The clock's faces that can show their seconds, a tile's choice (`"seconds": true`, docs/CLOCK_FACES.md "Seconds").
CLOCK_SECONDS = tuple(catalogue.of_type('screen').get('clock', {}).get('seconds', ()))
MAP_DOMAINS = frozenset(MAP_CARD['with'])
MAP_MAX_ENTITIES = MAP_CARD['max']
MAP_OWN = ('map', *MAP_OPTIONS)

# Displays that only work on a double-width card (`wide` in the catalogue).
WIDE_ONLY = tuple(sorted({item['key'] for entry in catalogue.TYPES.values() for item in entry['displays'] if item.get('wide')}))

# Direct controls on the right half of a double-width card (firmware 0.2.19+), like
# Home Assistant's own entity rows. The first choice is what a wide card shows
# when the tile has no explicit choice; 'none' keeps the plain card. The labels in English,
# as the Claude skill writes them; the editor gets them in its language (controls_catalogue).
# The direct controls per type, as the catalogue has them, the default first, with their words in English (the Claude
# skill writes them; the editor gets them in its language, controls_catalogue).
CONTROLS = {domain: tuple((key, english(f'addon.labels.controls.{domain}.{key}')) for key in catalogue.control_keys(domain))
            for domain in sorted(DOMAINS) if catalogue.control_keys(domain)}


def controls_catalogue():
    """Editor choices per domain: the default first, then 'none'; labels in the editor's language (app 0.2.90)."""
    return {domain: {'default': choices[0][0], 'choices': [{'key': key, 'label': t(f'addon.labels.controls.{domain}.{key}')} for key, _ in choices]
                     + [{'key': 'none', 'label': t('addon.labels.controls.none')}]}
            for domain, choices in CONTROLS.items()}


def resolve_controls(tile):
    """Control set a card shows on the screen, or None (catalogue.resolve_controls: the chosen one or its type's default,
    and on a card one row high what fits there)."""
    return catalogue.resolve_controls(tile, span_of)


# The parts a thermostat tile's own line may say, in the order it says them, and the ones it says without a choice
# (firmware 0.68.0, tile_controls::climate_tile_line; web/src/model/tile-text.ts CLIMATE_PARTS).
CLIMATE_LINE_PARTS = ('mode', 'action', 'target', 'now')
CLIMATE_LINE_DEFAULT = 'show:mode,target,now'

# The parts each thermostat in degrees may say (tile_controls::degrees): a water heater reports no action.
LINE_PARTS = {'climate': CLIMATE_LINE_PARTS, 'water_heater': ('mode', 'target', 'now')}

# A tile of a plugin (docs/PLUGINS.md): plugin:<plugin>.<tile>. Not an entity: entity_id() stays for Home Assistant's own
# ids, which commands and events use; a layout takes either.
PLUGIN_TILE = re.compile(r'^plugin:([a-z][a-z0-9_]{0,31})\.([a-z][a-z0-9_]{0,31})$')


def plugin_tile(value):
    """(plugin, tile) for a plugin tile's entity, else None."""
    match = PLUGIN_TILE.match(value) if isinstance(value, str) else None
    return (match.group(1), match.group(2)) if match else None


def entity_id(value):
    if not (isinstance(value, str) and len(value) <= 120 and re.fullmatch(r'[a-z0-9_]+\.[a-z0-9_]+', value)):
        return False
    return value in BUILTIN if value.startswith('screen.') else value.split('.')[0] in DOMAINS


# A tap's own action (app 0.2.67): Home Assistant's `domain.action` with data for its fields. It always acts on the tile's
# entity, so the keys that name a target stay out of the data. Text travels as data and every other value as a template
# Home Assistant renders back into that value (ESPHome's action data is text only); both stay small for the CYD.
ACTION_NAME = re.compile(r'[a-z0-9_]+\.[a-z0-9_]+')


def tile_icon(tile, attrs, state=None, entry=None):
    """Codepoint the screen shows: the chosen icon, else HA's own mdi icon, else the icon Home Assistant's frontend shows
    for this state (app 0.2.67); None keeps the firmware default."""
    choice = tile.get('options', {}).get('icon', 'auto')
    # A chosen icon this screen's firmware does not have (yet) is left to Home Assistant's, as `auto` is (docs/ICONS.md).
    return tile_icons.carried(choice) or tile_icons.ha_icon(attrs) or tile_icons.default_glyph(tile['entity'], state, attrs, entry)
