"""The settings of a screen: the one table that says what each may be, the entities a screen offers them as, and the
actions that change them (docs/SETTINGS.md)."""
import math

from i18n import t


# Additive schema 1 extension. An absent object retains old firmware/YAML defaults.
SETTING_RULES = {
    'standby_enabled': (True, None, None),
    'standby_seconds': (600, 60, 86400),
    'brightness': (100, 5, 100),
    'standby_brightness': (20, 0, 100),
    'night_enabled': (True, None, None),
    'night_start': (1320, 0, 1439),
    'night_end': (420, 0, 1439),
    'night_brightness': (10, 0, 100),
    'show_clock': (True, None, None),
    'clock_24h': (True, None, None),
    'home_on_standby': (False, None, None),
    'swipe_pages': (False, None, None),
    'rotation': (0, 0, 270),
    # Back to page 1 by itself (firmware 0.2.44+): closes an open card and any page but the first
    # after this many seconds without a touch. Older firmware ignores both keys.
    'auto_home': (True, None, None),
    'auto_home_seconds': (120, 30, 3600),
    # The dark look for a screen beside a bed (firmware 0.2.54+). Only a screen that owns its settings has it: it
    # never travels in the layout message.
    'dark_mode': (False, None, None),
    # The Previous and Next bar under the tiles (firmware 0.2.69+); off, the tiles grow into its room. Only a screen
    # that owns its settings has it, like dark_mode.
    'page_buttons': (True, None, None),
    'loop_pages': (True, None, None),
    # The house at the far left of the top bar (firmware 0.2.100+), which takes the screen back to page 1. Page 1
    # draws none. Only a screen that owns its settings has it, like dark_mode.
    'home_button': (True, None, None),
    # The Dock always at the bottom of the glass, in place of the page bar (firmware 0.87.0+); off, a swipe up brings it.
    # Only a lit glass larger than 4 inches with the Dock (docs/MODULES.md) has it, and only as its own setting.
    'dock_standing': (False, None, None),
}

# Where each setting is seen, and so where it can be changed (docs/SETTINGS.md, "Where a setting is seen"). The one table:
# the editor and the MCP server read it here, the screen from the header tools/setting_places.py writes of it.
#   both            on the screen's own settings page and in Tessera
#   screen          on the screen alone
#   home            in Tessera alone: whoever stands at the screen cannot find it there
#   home_with_code  both, until the screen has a code (docs/LOCK.md); then in Tessera alone, since it says when it locks
SETTING_PLACES = {
    'standby_enabled': 'home_with_code',
    'standby_seconds': 'home_with_code',
    'brightness': 'both',
    'standby_brightness': 'both',
    'night_enabled': 'both',
    'night_start': 'both',
    'night_end': 'both',
    'night_brightness': 'both',
    'show_clock': 'home',
    'clock_24h': 'home',
    'home_on_standby': 'both',
    'swipe_pages': 'both',
    'rotation': 'both',
    'auto_home': 'both',
    'auto_home_seconds': 'both',
    'dark_mode': 'both',
    'page_buttons': 'both',
    'loop_pages': 'both',
    'home_button': 'both',
    'dock_standing': 'both',
    # Beside the table above: no entity and no value of the layout.
    'debug_mode': 'both',
    'lock': 'home',
}
assert SETTING_RULES.keys() <= SETTING_PLACES.keys()
# What the editor and the MCP server may offer of the table above.
HOME_SETTINGS = tuple(key for key in SETTING_RULES if SETTING_PLACES[key] != 'screen')

# The `settings` block, frozen: firmware before 0.2.44 accepts a `settings` object with exactly these eleven keys and
# refuses any other size, and the screen keeps them in one preference record (screen_settings::Settings in
# components/smart_display/screen_settings.h, the same names). It never grows (AGENTS.md).
SETTINGS_BLOCK = ('standby_enabled', 'standby_seconds', 'brightness', 'standby_brightness', 'night_enabled',
                  'night_start', 'night_end', 'night_brightness', 'show_clock', 'clock_24h', 'home_on_standby')
assert len(SETTINGS_BLOCK) == 11 and set(SETTINGS_BLOCK) <= SETTING_RULES.keys()

# Every other setting travels as its own key in the layout message, beside the block. Old firmware ignores a key it
# does not know; a new screen with an old add-on keeps what it saved itself. docs/SETTINGS.md walks through adding one.
SETTINGS_BESIDE_BLOCK = tuple(key for key in SETTING_RULES if key not in SETTINGS_BLOCK)

# ----- The screen owns its settings (firmware 0.2.49+) -----
# A screen offers every setting as an entity of its own device, and the settings page on the screen, Home
# Assistant and ESP Screens all change them there. ESP Screens reads them from those entities, changes them
# with the entity's own action, and leaves them out of the layout message, so it never overwrites what
# someone changed on the screen or in an automation. A screen without these entities (older firmware) gets
# its settings in the layout message as before. `show_clock` has no entity: the top bar decides the clock.
# key: (Home Assistant domain, the entity's name in the board profiles)
SETTING_ENTITIES = {
    'brightness': ('number', 'Normal brightness'),
    'standby_enabled': ('switch', 'Auto standby'),
    'standby_seconds': ('number', 'Standby after'),
    'standby_brightness': ('number', 'Standby brightness'),
    'night_enabled': ('switch', 'Night mode'),
    'night_start': ('time', 'Night starts'),
    'night_end': ('time', 'Night ends'),
    'night_brightness': ('number', 'Night brightness'),
    'auto_home': ('switch', 'Back to page 1'),
    'auto_home_seconds': ('number', 'Back to page 1 after'),
    'home_on_standby': ('switch', 'Back to page 1 on standby'),
    'swipe_pages': ('switch', 'Swipe between pages'),
    'rotation': ('select', 'Rotation'),
    'dark_mode': ('switch', 'Dark mode'),
    'page_buttons': ('switch', 'Page buttons'),
    'loop_pages': ('switch', 'Loop pages'),
    'home_button': ('switch', 'Show home button'),
    'dock_standing': ('switch', 'Dock always visible'),
}

# Entities firmware 0.2.49 added; one of them on a device means the screen owns its settings. The first five
# existed before, so they cannot tell.
# The 12 or 24 hours is Settings -> Language & region's since app 0.2.90, for every screen at once: firmware 0.2.76 has no
# "24-hour clock" entity any more, and the one of older firmware is only a marker.
OWNED_SETTINGS_MARKERS = frozenset(('Night mode', 'Night starts', 'Night ends', '24-hour clock', 'Back to page 1',
                                    'Back to page 1 after', 'Back to page 1 on standby', 'Swipe between pages'))
ROTATION_OPTIONS = ('0°', '90°', '180°', '270°')

# Every board turns since this firmware; the Guition turned since 0.2.9.
ROTATION_MIN_FIRMWARE = (0, 2, 80)

# The screensaver (screen_saver.py): what the screen shows in standby instead of its dimmed tiles; its hello lists it.
SCREENSAVER_MIN_FIRMWARE = (0, 29, 0)

# The button that starts a screen's calibration wizard again (app 0.2.117). Only a board whose glass is one you
# calibrate builds it, so the button being on the device is what says this screen can be calibrated at all: no
# board list here, and a board added later needs nothing of this app. A resistive panel reads a voltage off the
# film and has to be told what that voltage means in pixels; a capacitive one reports the point it was touched on.
CALIBRATE_BUTTON = ('button', 'Calibrate touch')


def turns_of(shape):
    """The angles a screen of this shape may be turned to: a half turn on any glass (its canvas, its grid and its size
    table stay), the quarter turns as well on a square one."""
    return (0, 90, 180, 270) if shape.get('width') == shape.get('height') else (0, 180)


def setting_entities(items):
    """{key: entity_id} of a screen's setting entities, from the registry entries of its device (disabled ones
    included), or None when the screen does not own its settings yet (firmware before 0.2.49)."""
    found, owned = {}, False
    for item in items:
        if item.get('platform') != 'esphome':
            continue
        name, domain = item.get('original_name'), item['entity_id'].split('.', 1)[0]
        owned = owned or name in OWNED_SETTINGS_MARKERS
        for key, (wanted_domain, wanted_name) in SETTING_ENTITIES.items():
            if name == wanted_name and domain == wanted_domain and key not in found:
                found[key] = item['entity_id']
    return found if owned else None


def calibrate_entity(items):
    """The entity id of a screen's Calibrate touch button, from the registry entries of its device, or None when
    this screen's panel has no calibration wizard (every capacitive board, and firmware before 0.2.44)."""
    domain, name = CALIBRATE_BUTTON
    for item in items:
        if (item.get('platform') == 'esphome' and item.get('original_name') == name
                and item['entity_id'].split('.', 1)[0] == domain):
            return item['entity_id']
    return None


def setting_from_state(key, state):
    """The value of one setting from its entity's state, or None while Home Assistant has none."""
    value = (state or {}).get('state')
    if not isinstance(value, str) or value in ('', 'unknown', 'unavailable'):
        return None
    domain = SETTING_ENTITIES[key][0]
    try:
        if domain == 'switch':
            return {'on': True, 'off': False}.get(value)
        if domain == 'number':
            number = float(value)
            return int(round(number)) if math.isfinite(number) else None
        if domain == 'time':
            hour, minute = (int(part) for part in value.split(':')[:2])
            return hour * 60 + minute if 0 <= hour < 24 and 0 <= minute < 60 else None
        if domain == 'select':
            return int(value.rstrip('°')) if value in ROTATION_OPTIONS else None
    except ValueError:
        return None
    return None


def setting_action(key, entity, value):
    """(action, data) that gives one setting entity `value`."""
    domain = SETTING_ENTITIES[key][0]
    if domain == 'switch':
        return ('switch.turn_on' if value else 'switch.turn_off'), {'entity_id': entity}
    if domain == 'number':
        return 'number.set_value', {'entity_id': entity, 'value': value}
    if domain == 'time':
        return 'time.set_value', {'entity_id': entity, 'time': f'{value // 60:02d}:{value % 60:02d}:00'}
    return 'select.select_option', {'entity_id': entity, 'option': f'{value}°'}


def validate_settings(data):
    if not isinstance(data, dict) or set(data) - SETTING_RULES.keys():
        raise ValueError(t('addon.errors.settings.unknown'))
    clean = {}
    for key, (default, minimum, maximum) in SETTING_RULES.items():
        value = data.get(key, default)
        if minimum is None:
            valid = type(value) is bool
        else:
            valid = type(value) is int and minimum <= value <= maximum
        if key == "rotation": valid = valid and value in (0, 90, 180, 270)
        if not valid:
            raise ValueError(t('addon.errors.settings.invalid_value', setting=key))
        clean[key] = value
    if max(clean['standby_brightness'], clean['night_brightness']) > clean['brightness']:
        raise ValueError(t('addon.errors.settings.dim_above_normal'))
    return clean
