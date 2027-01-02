"""What a screen is and can do: its board and shape (boards.json), and the features its hello names."""
import json
from pathlib import Path
import re

from core.grid import DEFAULT_GRID, FIRMWARE_MAX_BAR_ITEMS, FIRMWARE_MAX_PAGES, FIRMWARE_MAX_TILES, Grid
from core.top_bar import BATTERY_FEATURE
from core.versions import FIRMWARE_VERSION, parse_firmware


# Diagnostic entities every ESP Screens firmware exposes; the manager watches them for screens.
# Firmware built before the English translation still registers the Dutch originals, so both
# forms are recognised until every board has been reflashed with an English `name:`.
NAME_TILE_SETTINGS = ('Tile settings', 'Tegelinstellingen')
NAME_SCREEN_FIRMWARE = ('Screen firmware', 'Schermfirmware')
NAME_GUITION_TYPE = ('Guition screen type', 'Guition schermtype')
NAME_DEVICE_NAME = ('Device name', 'Apparaatnaam')
NAME_IP_ADDRESS = ('IP address', 'IP-adres')

# The language a screen's firmware was built in (firmware 0.2.76+, app 0.2.90); older firmware speaks English.
NAME_SCREEN_LANGUAGE = ('Screen language',)

# The shape of a screen (firmware 0.2.80, app 0.2.94): "800x480 3x2" is its canvas and the grid of cells a page
# holds. Firmware from before it says nothing, and then the board it was built for decides (LAYOUTS below).
NAME_SCREEN_LAYOUT = ('Screen layout',)

# Which board a screen is (firmware 0.2.80, app 0.2.94): the key of its file in packages/boards, the same key
# boards.json is written under. Firmware from before it says nothing, and then the Guition's own sensor or the
# YAML the screen is built from has to tell (board_of below).
NAME_SCREEN_BOARD = ('Screen board',)

# What a screen can do with its backlight (firmware 0.2.99, app 0.2.120): "dimmable", "standby", both, or "none".
# Firmware from before it says nothing, and then the board's own row in boards.json decides (dimmable/can_standby below).
NAME_SCREEN_FEATURES = ('Screen features',)

# What a screen with 4 MB of flash says about its partition table (firmware 0.33.1 of those boards, app 0.4.56;
# components/flash_layout, docs/FLASH_LAYOUT.md): "wide", ready for the wide one ("widen", or "widen_next" when it
# takes one more update first), or "old" and "other" when it keeps what it has. No other board has the sensor.
NAME_SCREEN_FLASH = ('Screen flash',)

# The chip and its silicon revision (firmware after 0.63.0), "ESP32-P4 v3.2": every build of the screen is made for that
# revision (chip_revision.py, docs/CHIP_REVISIONS.md). Older firmware says nothing.
NAME_SCREEN_CHIP = ('Screen chip',)
SCREEN_ENTITY_NAMES = frozenset(NAME_TILE_SETTINGS + NAME_SCREEN_FIRMWARE + NAME_GUITION_TYPE + NAME_DEVICE_NAME + NAME_IP_ADDRESS
                                + NAME_SCREEN_LANGUAGE + NAME_SCREEN_LAYOUT + NAME_SCREEN_BOARD + NAME_SCREEN_FEATURES
                                + NAME_SCREEN_FLASH + NAME_SCREEN_CHIP)


# What a board looks like: the glass it draws on and the cells of one page, for each way the board can hang. These
# come straight from the board files (tools/generate_board_shapes.py writes boards.json from PANEL_W, GRID_COLS and
# the rest), so the numbers live in one place: the YAML a screen is built from. A screen that is online reports its
# own shape as well (firmware 0.2.80) and that one wins, because it knows how it was built and turned.
def _board_shapes():
    try:
        return json.loads((Path(__file__).resolve().parent.parent / 'boards.json').read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return {}


SHAPES = _board_shapes()

# The boards New screen offers, in the catalog's order (boards.yaml, through boards.json): the entries keyed by a
# board's own word, not the entry files that share its shape.
BOARD_KEYS = tuple(sorted((board for board, shape in SHAPES.items() if shape.get('board') == board),
                          key=lambda board: SHAPES[board].get('catalog', {}).get('order', len(SHAPES))))
DEFAULT_SHAPE = SHAPES.get('cyd', {'width': 320, 'height': 240, 'columns': 2, 'rows': 3})

# The most pages, tiles and top bar items any board takes (its SCREEN_MAX_* through boards.json): the editor's firmware
# preview is built with these (web/wasm/build.py) and its endpoint takes a draft up to them, so a screen with more than
# the eight pages every screen once had is previewed too.
PREVIEW_CEILINGS = tuple(max([shape.get(key, low) for shape in SHAPES.values()] + [low])
                         for key, low in (('max_pages', FIRMWARE_MAX_PAGES), ('max_tiles', FIRMWARE_MAX_TILES),
                                          ('max_bar_items', FIRMWARE_MAX_BAR_ITEMS)))


def firmware_target(board):
    """The firmware a screen of this board is offered (app 0.3.21): what a build of the board makes today, boards.json's
    `firmware`, and never less than the shared FIRMWARE_VERSION; an unknown board gets the shared one. A board that went
    ahead with a fix of its own (its board file sets SCREEN_FIRMWARE_VERSION) is the only one offered that update. A
    number reads as core and board (firmware 0.4.0+): 0.4.2 is core 4 with the board's second fix, so it passes the
    gates of core 4 and no newer one."""
    shared = parse_firmware(FIRMWARE_VERSION)
    own = parse_firmware((SHAPES.get(board) or {}).get('firmware')) if isinstance(board, str) else None
    return '.'.join(map(str, max(shared, own) if own else shared))


# The two ways a screen can hang (app 0.2.107). Which one it is, is chosen when the screen is built: the canvas, the
# grid and every size on it follow from the angle LVGL draws at, so it is not something a screen can be told later.
ORIENTATIONS = ('landscape', 'portrait')


def board_shape(board, orientation=None):
    """A board's shape the way the screen hangs: its entry with the width, the height and the grid of that
    orientation. The table of both stays out, because it says something about the board and a shape is about one
    screen. Anything but the two words, and a board file from before they existed, reads as lying down."""
    shape = {key: value for key, value in board.items() if key != 'orientations'}
    side = (board.get('orientations') or {}).get(orientation if orientation in ORIENTATIONS else 'landscape')
    if side:
        # The angle is how the board file gets there; what a screen looks like is the canvas and the grid.
        shape.update({key: value for key, value in side.items() if key != 'rotation'})
    return shape


def orientation_shown(board, reported):
    """Which of a board's two orientations a screen is reporting, by the canvas it says it has, or None when that is
    neither of them (a board this app has never heard of, a canvas nothing matches). A screen that is online knows
    better than any YAML here, and what side it is on decides more than the grid: the camera boxes differ too."""
    if not isinstance(reported, dict):
        return None
    for name in ORIENTATIONS:
        side = (board.get('orientations') or {}).get(name) or {}
        if side.get('width') == reported.get('width') and side.get('height') == reported.get('height'):
            return name
    return None


def orientation_at(board, rotation):
    """Which way a board hangs at this LVGL angle. A half turn keeps the canvas and the grid (turns_of offers it on
    any glass), so an angle counts as the orientation it is a half turn away from. Square glass answers lying down
    for every angle, its two orientations being the same thing. Landscape when the angle says nothing, which is what
    a profile without an LVGL_ROTATION line means: the board file's own default."""
    try:
        angle = int(rotation) % 360
    except (TypeError, ValueError):
        return 'landscape'
    for name in ORIENTATIONS:
        side = (board.get('orientations') or {}).get(name) or {}
        if 'rotation' in side and (angle - int(side['rotation'])) % 180 == 0:
            return name
    return 'landscape'


# The text of the "Screen layout" sensor: the canvas, the grid and, since firmware 0.2.80, the density and the look.
SHAPE_TEXT = r'(\d{2,5})x(\d{2,5}) (\d{1,2})x(\d{1,2})(?: (\d{2,4})dpi)?(?: (standard|compact))?'


def parse_shape(text):
    """The screen's own "<width>x<height> <columns>x<rows>", followed since firmware 0.2.80 by its density and its
    look ("800x480 3x3 217dpi standard"); None for anything else. The density and the look are kept when given, so
    a board this app has never heard of still draws right in the editor."""
    match = re.fullmatch(SHAPE_TEXT, str(text or '').strip())
    if not match:
        return None
    width, height, columns, rows = (int(value) for value in match.groups()[:4])
    if not (1 <= columns <= 12 and 1 <= rows <= 12 and columns * rows <= FIRMWARE_MAX_TILES):
        return None
    shape = {'width': width, 'height': height, 'columns': columns, 'rows': rows}
    if match[5]:
        shape['dpi'] = int(match[5])
    if match[6]:
        shape['look'] = match[6]
    return shape


def update_in_tessera(screen):
    """Whether this screen's next update has to come from Tessera itself (app 0.4.82): its board builds for the wide
    partition table (boards.json `wide_slots`) and the screen does not say it has that table yet. Its firmware no longer
    fits the update slot of ESPHome's own table, so an update from ESPHome Device Builder is refused by the screen; only
    Tessera moves it to the wide table on the way (docs/FLASH_LAYOUT.md). A screen that is away says nothing, and one with
    a table of its owner's own ('other') is left as it is."""
    if not isinstance(screen, dict) or not screen.get('online'):
        return False
    if not SHAPES.get(board_of(screen), {}).get('wide_slots'):
        return False
    return screen.get('flash') in (None, 'old', 'widen', 'widen_next')


def board_of(screen):
    """Which board a screen is, in the order of what knows best: what it reported itself (firmware 0.2.80, or
    the Guition's own sensor), else the board package the YAML of its profile includes. 'unknown' for a screen
    that says nothing and has no profile here, which is what a screen flashed by hand looks like."""
    if not isinstance(screen, dict):
        return 'unknown'
    board = screen.get('board')
    # A board only guessed from the old Guition-only sensor (board_hinted) comes after the YAML: that sensor stays in
    # Home Assistant's registry after newer firmware, and while the screen is away (its "Screen board" unavailable) it
    # took a Guition 10.1 for the 4-inch Guition, with a square grid of 5 x 5 in the editor (2026-12-06).
    if board in SHAPES and not screen.get('board_hinted'):
        return board
    package = screen.get('package')
    if isinstance(package, str) and package in SHAPES:
        return SHAPES[package].get('board', 'unknown')
    return board or 'unknown'


# ---- what a screen can do
# One row per ability (app 0.2.120): the word a screen reports for it in its "Screen features" sensor, and the key
# boards.json carries for a screen that cannot report yet. Adding an ability is a row here and a line in
# settings_screen::features() on the firmware side; the sensor, the reading of it and the fallback stay as they are.
# Nothing asks about a word that is not in this table, so a screen may report one an older app has never heard of,
# and a word may be retired here without the firmware having to stop sending it. Whether a board draws pictures is
# the obvious next one: it is still read from boards.json alone (picture_question.board_boxes), because the memory for a
# picture is the board's and not this screen's.
FEATURES = {
    # The backlight takes levels, not just lit or dark (app 0.2.105). One board so far says no: the Waveshare's
    # backlight is a single line on an I2C expander, and there a brightness percentage is a number that lies.
    'dimmable': 'dimmable',
    # The screen can go dark and come back (app 0.2.106). The Waveshare's backlight line also enables the boost
    # converter behind its LEDs, and switching that on from a dark screen pulls the 3.3 V rail under the brownout
    # level: measured on 2026-09-21, every wake from a dark standby reset the board or left its I2C bus dead.
    'standby': 'can_standby',
}

# How a screen writes them: lower case words, space separated, or "none" for a screen that can do none of them.
# Wide enough for words this app does not know yet, and bounded so a sensor full of something else is no answer.
FEATURES_TEXT = r'[a-z][a-z0-9_]{0,15}(?: [a-z][a-z0-9_]{0,15}){0,7}'


def features_of(screen):
    """What a screen said it can do, as a set of words, or None when it never said so.

    A screen reports this itself from firmware 0.2.99, because a board can be changed: a Waveshare whose backlight
    was rewired to a PWM pin (docs/WAVESHARE7.md) really does dim, and a table per board would keep saying it cannot.
    None is silence, which is firmware from before that sensor or a screen that is offline, and then the board's own
    row in boards.json decides. "none" is an answer: a screen that can do none of them.
    """
    if not isinstance(screen, dict):
        return None
    words = screen.get('features')
    if not isinstance(words, str) or not re.fullmatch(FEATURES_TEXT, words):
        return None
    return {word for word in words.split() if word != 'none'}


def able(screen, feature):
    """Whether this screen can do `feature` (a key of FEATURES): its own word when it said one, else the board's row
    in boards.json, which is the same fact its firmware was built with (settings_screen::dimmable and can_standby),
    so the settings panel and the screen's own page agree. A board this app has never heard of can do everything,
    which is what every board but one does."""
    words = features_of(screen)
    if words is not None:
        return feature in words
    return bool(SHAPES.get(board_of(screen), {}).get(FEATURES[feature], True))


def has_battery(screen, said=()):
    """Whether this screen has a battery the top bar can show (firmware 0.41.0, docs/BATTERY.md): the word `battery` in
    its Screen features or in its hello (`said`), which a battery in its own Override YAML gives too, or its board's
    `battery` in boards.json, so a Tab5 that still runs older firmware is offered the item with the note to update.
    Unlike the other abilities a board this app does not know has none."""
    if BATTERY_FEATURE in (features_of(screen) or ()) or BATTERY_FEATURE in (said or ()):
        return True
    return bool(SHAPES.get(board_of(screen), {}).get('battery'))


# What a browser has none of, whatever the board: a live stream, a battery, a speaker, a buzzer, a card of photos.
PREVIEW_WITHOUT = frozenset(('live', 'battery', 'sounds', 'buzzer', 'saver_card'))


class PreviewFeatures:
    """What the editor's firmware preview of a board says for a hello: every feature of this app's own firmware, less
    what a preview of that board is built without (boards.json `preview_lacks`) and what a browser lacks. Read as the
    list a screen's hello gives (`feature in features`), so the preview is sent what a screen of the board is."""

    def __init__(self, board):
        self.lacks = PREVIEW_WITHOUT | frozenset(SHAPES.get(board, {}).get('preview_lacks', ()))

    def __contains__(self, feature):
        return feature not in self.lacks

    def __eq__(self, other):
        return isinstance(other, PreviewFeatures) and other.lacks == self.lacks

    def __hash__(self):
        return hash(self.lacks)


def has_module(screen, name):
    """Whether this screen's board has the firmware module `name` (docs/MODULES.md): boards.json's `modules`, worked
    out from the board's flash as the firmware does. A board this app does not know has none."""
    return name in SHAPES.get(board_of(screen), {}).get('modules', ())


# A glass of ink (docs/PAPER.md): the word a screen says for it (settings_screen::features), and the settings such a
# glass has no use for. It is read by the light of the room, so it has no brightness and no night; standby stays, as
# the picture it keeps while it rests, and so does its dark look (ink and paper traded).
PAPER_FEATURE = 'paper'

# A paper screen whose panel prints four greys now says so (firmware settings_screen::features, the board's setting
# Greys, docs/PAPER.md "Four greys"). What a screen that has not said so yet starts with is its board's
# (inks_at_first).
GREYS_FEATURE = 'greys'
PAPER_KEYS = ('brightness', 'standby_brightness', 'night_enabled', 'night_start', 'night_end', 'night_brightness')


def inks_at_first(shape):
    """The inks a new screen of this board prints with (boards.json): its `greys` where the board starts with its
    setting Greys on (`greys_at_first`, the board file's PAPER_GREYS_AT_FIRST), its `inks` otherwise. The one place
    that says it: a screen that has not said its features yet, New screen's board choice and the preview made of it."""
    return int((shape.get('greys') if shape.get('greys_at_first') else 0) or shape.get('inks') or 0)


def inks_of(screen):
    """The inks this screen's glass prints with now: 0 for a glass that is lit, 2 for black and white, 4 for four
    greys. A screen says it itself in its features: `paper greys` prints the greys of its board (`greys` in
    boards.json, four where the app has none for it), and `paper` without that word prints black and white on a
    board whose greys are a setting (the board's own Greys, off) and its board's `inks` on any other. A screen that
    says nothing (offline, not installed yet) prints what its board starts with (inks_at_first). A
    board this app does not know is a glass that is lit unless the screen says `paper`. The editor's preview, a screen
    of its own here, says the inks it draws (preview_images.screen_of)."""
    if isinstance(screen, dict) and screen.get('inks') in (2, 4):
        return screen['inks']
    shape = SHAPES.get(board_of(screen), {})
    said = features_of(screen)
    if said is None:
        return inks_at_first(shape)
    words = said
    if PAPER_FEATURE in words and GREYS_FEATURE in words:
        return int(shape.get('greys') or 4)
    inks = shape.get('inks') or 0
    if not inks and PAPER_FEATURE in words:
        inks = 2
    return int(inks)


def is_paper(screen):
    """Whether this screen's glass is ink without a light."""
    return inks_of(screen) > 0


def dimmable(screen):
    """Whether this screen's backlight takes levels: no normal brightness without it, and standby and night as the
    switch they really are."""
    return able(screen, 'dimmable')


# The settings that only mean something on a screen that can go dark: standby, night (standby with a clock) and
# going back to page 1 when standby starts.
STANDBY_KEYS = ('standby_enabled', 'standby_seconds', 'standby_brightness', 'night_enabled', 'night_start',
                'night_end', 'night_brightness', 'home_on_standby')


def can_standby(screen):
    """Whether this screen can go dark at all: without it there is no standby and no night, on the screen, in Home
    Assistant or in the settings panel, and the editor drops a group that has no rows left."""
    return able(screen, 'standby')


def shape_of(screen):
    """The shape of a screen as the editor needs it: its canvas, the cells of one page, its density, its look and,
    for a board that draws pictures, the camera sizes. What the screen reported itself (firmware 0.2.80+) wins,
    because that is the canvas after its rotation; the board it is (board_of: reported, or the YAML its profile
    builds from) fills in the rest from boards.json, the way that screen was built to hang ('orientation', which
    the manager reads from the profile for a screen that is not online); a screen that says nothing at all is taken
    for the smallest screen there is."""
    if not isinstance(screen, dict):
        return DEFAULT_SHAPE
    board = SHAPES.get(board_of(screen), DEFAULT_SHAPE)
    reported = screen.get('shape')
    reported = reported if isinstance(reported, dict) and reported.get('columns') else None
    # Which way it hangs, in the order of what knows best as well: the canvas the screen reports is one of its
    # board's two, and only when it says nothing does the word from its own profile decide.
    shape = board_shape(board, orientation_shown(board, reported) or screen.get('orientation'))
    # The grid its own YAML was built with (rows since app 0.4.31, columns and rows either way since app 0.4.85), for the
    # way it hangs: lying down, which on square glass is the grid either way, or standing up.
    built = screen.get('built_grid') if isinstance(screen.get('built_grid'), dict) else {}
    standing = shape.get('height', 0) > shape.get('width', 0)
    for key in ('columns', 'rows'):
        value = built.get(f'{key}_portrait' if standing else key)
        if type(value) is int and value > 0:
            shape = {**shape, key: value}
    if reported:
        shape = {**shape, **reported}
    return shape


def grid_of(screen):
    """The grid of a screen's pages (shape_of), on which every slot of its layout is counted."""
    shape = shape_of(screen)
    try:
        return Grid(shape.get('columns', DEFAULT_GRID.columns), shape.get('rows', DEFAULT_GRID.rows))
    except (TypeError, ValueError):
        return DEFAULT_GRID


# A text for a screen is one of two kinds (drawn_text.py, imported above). `words(value, limit)` is a text that is only
# shown (a name, a title, a room): what the screen's fonts cannot draw is left out of it, and a known emoji is the icon
# that stands for it on a screen that draws icons in a text (TEXT_ICONS_FEATURE). `short(value, limit)` is a word the
# screen sends back to Home Assistant as it got it (a select's option, an effect, a source) or reads as a state: it is
# only cut, with the micro sign for a mu (one_mu) and without the characters that steer an emoji (STEERING).

# A screen whose text fonts have an icon font behind them (firmware 0.70.0, components/smart_display/text_icons.h) says
# so in its Screen features and in its hello: it draws the icon the app sends for an emoji in a text.
TEXT_ICONS_FEATURE = 'text_icons'


def draws_text_icons(screen, said=()):
    """Whether this screen draws an icon that stands in a text: the word in its hello (`said`) or in its Screen
    features. No board decides it: a firmware that never said so gets its texts without."""
    return TEXT_ICONS_FEATURE in (said or ()) or TEXT_ICONS_FEATURE in (features_of(screen) or ())


# A screen whose firmware carries the whole Material Design Icons font says so (docs/ICONS.md, "A screen that has them
# all"). Tessera's own firmware compiles its icons in and never does; TECHO5 on an Echo Show draws from the font itself.
ALL_ICONS_FEATURE = 'all_icons'


def draws_all_icons(screen, said=()):
    """Whether this screen draws every icon of mdi_icons.json: the word in its hello (`said`) or in its Screen features.
    As with draws_text_icons no board decides it."""
    return ALL_ICONS_FEATURE in (said or ()) or ALL_ICONS_FEATURE in (features_of(screen) or ())
