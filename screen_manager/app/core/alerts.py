"""An alert on a screen: its fields, what each may be, the choice of screens, and the reference the cheatsheet shows.
tests/test_alerts_reference.py"""
import json
import math
import re

import tile_icons
from i18n import english, t
from core.screens import BOARD_KEYS, SHAPES
from core.tile_events import loose
from core.tiles import ACTION_NAME, backgrounds, CAMERA_DOMAINS
from core.top_bar import MESSAGE_ACTION
from core.versions import parse_firmware, screen_firmware


def message_action(node):
    """Home Assistant action that hands a screen one whole message, or None without a node name."""
    return alert_service(node, MESSAGE_ACTION)


# ----- Alerts (firmware 0.2.31+): the reference the cheatsheet shows. tests/test_alerts_reference.py
# keeps every value here equal to what the board profiles compile. The texts in English, as the Claude skill
# writes them; the cheatsheet gets them in the editor's language (alert_reference, app 0.2.90). -----
ALERT_MIN_FIRMWARE = '0.2.31'
ALERT_EVENT = 'esphome.screen_alert'
ALERT_ENDINGS = (('ok', 'The button was pressed'), ('button2', 'The second button was pressed'), ('timeout', 'The timeout ran out'),
                 ('replaced', 'The same alert came again, or more than five stood'), ('remote', 'dismiss_alert from Home Assistant'))
ALERT_FALLBACK_ICON = 'alert-outline'

# (field, ESPHome type, label, explanation, example) in the order Home Assistant shows them.
ALERT_FIELDS = (
    ('title', 'string', 'Title', 'A single line at the top of the card; what doesn\'t fit gets an ellipsis. Empty becomes "Notification".', 'Someone is at the door'),
    ('subtitle', 'string', 'Subtitle', 'Explanation under the title, across multiple lines; a line break is fine. Empty is fine.', 'Door 3, back'),
    ('icon', 'string', 'Icon', 'A name from the list, also as mdi:name or as a hex codepoint (F12E6). Unknown or empty gives the warning triangle.', 'doorbell'),
    ('color', 'string', 'Color', 'One of the nine pastel colors of the tiles. Empty gives the white card.', 'orange'),
    ('button_text', 'string', 'Button text', 'The text on the button. Empty is "OK".', 'Coming'),
    ('timeout', 'int', 'Timeout', 'Seconds after which the card disappears on its own. 0 waits for the button, however long that takes. The button always closes it immediately, even with a timeout.', 0),
    ('flash', 'bool', 'Blinking', 'On makes the backlight blink four times when the alert arrives; the screen then just stays on.', True),
)

# Examples that are words for people, which the cheatsheet shows in the editor's language; an icon, a colour or a number
# is a value to type as it is.
ALERT_TEXT_EXAMPLES = frozenset(('title', 'subtitle', 'button_text'))

# Bytes per field the firmware keeps, per look (ALERT_*_MAX in packages/looks/); an accented letter takes two.
ALERT_LIMITS = {'compact': {'title': 48, 'subtitle': 160, 'button_text': 12}, 'standard': {'title': 64, 'subtitle': 240, 'button_text': 16}}
ALERT_SUGGESTED_ICONS = ('doorbell', 'bell', 'bell-ring', 'alert-outline', 'alarm-light', 'lock', 'lock-open-variant', 'door-open',
                         'window-closed-variant', 'motion-sensor', 'cctv', 'smoke-detector', 'water-alert', 'fire', 'mailbox', 'car',
                         'account', 'account-group', 'washing-machine', 'robot-vacuum', 'timer-outline', 'check')

# Not an argument of show_alert: the app sends the image itself to screens that can draw it (app 0.2.66, a Guition with
# firmware 0.2.57+) and leaves it out for the others. (name, label, explanation, example) like ALERT_FIELDS.
ALERT_CAMERA_FIELD = ('camera', 'Camera', 'A camera or image entity. Every screen but the CYD, with firmware 0.2.57+, shows its picture of that moment on the card, in the proportions of the camera itself (above the words, or beside them on a wide, low screen); a tap on it opens the camera full screen. The CYD shows the alert without it. Only through the esp_screens_show_alert event.', 'camera.front_door')

# An action behind the button (app 0.2.91): the event names a Home Assistant action, with data for its fields, that the
# app performs when the button is pressed on any screen, once per alert. Not an argument of show_alert either: the
# screen only reports the press (ALERT_EVENT, action "ok") and the app does the rest, so every firmware from 0.2.31 has it.
ALERT_ACTION_FIELD = ('action', 'Action', 'A Home Assistant action, such as script.open_gate or light.turn_off, performed once when the button is pressed on any screen. `data` gives its fields (entity_id, brightness, ...). A timeout leaves it unperformed. Only through the esp_screens_show_alert event.', 'script.open_gate')
ALERT_ACTION_MAX_BYTES = 4096

# Who gets it (app 0.2.133): without a `screen` the event goes to every screen, as it always did; with one, only to the
# screens it names. That is how one screen gets a camera picture or a button action, which its own show_alert action cannot
# take: Home Assistant makes every field of a device's action required, so show_alert keeps its seven. A name is the
# device name, the name Home Assistant shows, or a room (every screen in it), written loosely (case, spaces, dashes and
# underscores don't matter); a list names several. A name that matches no screen sends nothing, never to everyone.
ALERT_SCREEN_FIELD = ('screen', 'Screen', 'Which screen gets the alert: its device name (such as kitchen-screen), the name Home Assistant shows, or a room, which reaches every screen in it. A list, such as [kitchen-screen, hallway], reaches several. Leave it out for every screen. A name that matches no screen sends nothing; the ESP Screen Manager log names the screens it knows. Only through the esp_screens_show_alert and esp_screens_dismiss_alert events.', 'kitchen-screen')

# A second button and a colour per button (firmware 0.3.3+): the screen's own show_alert_choice action, which takes the seven
# fields of show_alert and these three. Through the event they are optional: an alert that uses any of them goes to a screen
# with that firmware as show_alert_choice, and to an older one as show_alert, with its one button. (field, ESPHome type,
# label, explanation, example) like ALERT_FIELDS, in the order show_alert_choice declares them after button_text.
ALERT_CHOICE_MIN_FIRMWARE = '0.3.3'
ALERT_CHOICE_ACTION = 'show_alert_choice'
ALERT_CHOICE_FIELDS = (
    ('button_color', 'string', 'Button color', 'The button in a color of its own: red, orange, yellow, green, mint, blue, purple, pink or gray, as a full key color with white words. Empty keeps the dark button.', 'green'),
    ('button2_text', 'string', 'Second button text', 'A second button on the left of the first, for a choice such as Decline and Accept. Empty gives one button.', 'Not now'),
    ('button2_color', 'string', 'Second button color', 'The second button in one of the same colors. Empty keeps the light button.', 'red'),
)
ALERT_CHOICE_ORDER = ('title', 'subtitle', 'icon', 'color', 'button_text', 'button_color', 'button2_text', 'button2_color', 'timeout', 'flash')

# What the second button does, like `action` and `data` for the first (app 0.3.8): performed once when it is pressed.
ALERT_ACTION2_FIELD = ('button2_action', 'Second button action', 'A Home Assistant action performed once when the second button is pressed on any screen, like `action` for the first. `button2_data` gives its fields. Only through the esp_screens_show_alert event.', 'script.snooze_reminder')

# The firmware's MAX_TIMEOUT_SECONDS.
ALERT_MAX_TIMEOUT = 86400

# One alert for every screen (app 0.2.45): an automation fires one of these Home Assistant events and the
# app calls the matching action on each screen that can show it, screens added later included.
BROADCAST_SHOW, BROADCAST_DISMISS = 'esp_screens_show_alert', 'esp_screens_dismiss_alert'
BROADCAST_EVENTS = {BROADCAST_SHOW: 'show_alert', BROADCAST_DISMISS: 'dismiss_alert'}


def alert_service(node, action='show_alert'):
    """Home Assistant registers a device's actions as esphome.<node>_<action>, dashes as underscores."""
    return f"esphome.{node.replace('-', '_')}_{action}" if isinstance(node, str) and node else None


def limit_boards():
    """{look: the catalog's names of the boards with that look} (boards.json), so whatever shows the alert limits
    says whose limit is whose without naming a board itself."""
    return {look: list(dict.fromkeys(SHAPES[board].get('catalog', {}).get('name', board) for board in BOARD_KEYS
                                     if SHAPES[board].get('look') == look)) for look in ALERT_LIMITS}


def alert_reference():
    """Everything the Alerts cheatsheet shows besides the screens themselves, in the editor's language (app 0.2.90)."""
    def example(name, value):
        return t(f'addon.alerts.fields.{name}.example') if name in ALERT_TEXT_EXAMPLES else value
    camera = ALERT_CAMERA_FIELD[0]
    return {'min_firmware': ALERT_MIN_FIRMWARE, 'event': ALERT_EVENT,
            'broadcast': {'show': BROADCAST_SHOW, 'dismiss': BROADCAST_DISMISS},
            'endings': [{'action': action, 'label': t(f'addon.alerts.endings.{action}')} for action, _ in ALERT_ENDINGS],
            'fallback_icon': ALERT_FALLBACK_ICON, 'fallback_cp': tile_icons.GLYPHS[ALERT_FALLBACK_ICON],
            'fields': [{'name': name, 'type': kind, 'label': t(f'addon.alerts.fields.{name}.label'),
                        'help': t(f'addon.alerts.fields.{name}.help'), 'example': example(name, value)}
                       for name, kind, _, _, value in ALERT_FIELDS],
            'camera': {'name': camera, 'label': t(f'addon.alerts.fields.{camera}.label'), 'help': t(f'addon.alerts.fields.{camera}.help'),
                       'example': ALERT_CAMERA_FIELD[3]},
            'screen': {'name': ALERT_SCREEN_FIELD[0], 'label': t(f'addon.alerts.fields.{ALERT_SCREEN_FIELD[0]}.label'),
                       'help': t(f'addon.alerts.fields.{ALERT_SCREEN_FIELD[0]}.help'), 'example': ALERT_SCREEN_FIELD[3]},
            'action': {'name': ALERT_ACTION_FIELD[0], 'label': t(f'addon.alerts.fields.{ALERT_ACTION_FIELD[0]}.label'),
                       'help': t(f'addon.alerts.fields.{ALERT_ACTION_FIELD[0]}.help'), 'example': ALERT_ACTION_FIELD[3]},
            'choice': {'min_firmware': ALERT_CHOICE_MIN_FIRMWARE, 'action': ALERT_CHOICE_ACTION,
                       'fields': [{'name': name, 'type': kind, 'label': t(f'addon.alerts.fields.{name}.label'),
                                   'help': t(f'addon.alerts.fields.{name}.help'),
                                   'example': t(f'addon.alerts.fields.{name}.example') if name == 'button2_text' else value}
                                  for name, kind, _, _, value in ALERT_CHOICE_FIELDS],
                       'action2': {'name': ALERT_ACTION2_FIELD[0], 'label': t(f'addon.alerts.fields.{ALERT_ACTION2_FIELD[0]}.label'),
                                   'help': t(f'addon.alerts.fields.{ALERT_ACTION2_FIELD[0]}.help'), 'example': ALERT_ACTION2_FIELD[3]}},
            'limits': ALERT_LIMITS,
            'limit_boards': limit_boards(),
            'colors': [{'name': name, 'label': item['label'], 'color': item['color']} for name, item in backgrounds().items() if item['color']],
            'suggested_icons': [{'name': name, 'cp': tile_icons.GLYPHS[name]} for name in ALERT_SUGGESTED_ICONS],
            'extra_icons': [{'name': name, 'cp': cp} for name, cp in tile_icons.FIXED]}


def whole_number(value):
    """A whole number from an int, a finite float or a numeric string; None for anything else."""
    if isinstance(value, bool):
        return None
    if isinstance(value, str):
        try:
            value = float(value.strip())
        except ValueError:
            return None
    if isinstance(value, float):
        return int(value) if math.isfinite(value) else None
    return value if isinstance(value, int) else None


def _flag(value):
    """True/False from a bool, 0/1 or the words Home Assistant accepts; None for anything else."""
    if isinstance(value, bool):
        return value
    if isinstance(value, (int, float)) and value in (0, 1):
        return bool(value)
    text = value.strip().lower() if isinstance(value, str) else None
    return True if text in ('true', 'on', 'yes', '1') else False if text in ('false', 'off', 'no', '0') else None


def alert_data(data):
    """(service data, unusable field names): the seven show_alert fields from an event's data, typed the way
    Home Assistant validates ESPHome actions. A missing field is empty; so is an unusable one (YAML turns a bare
    `Yes` into a boolean), so one bad value never loses the whole alert. The firmware clips texts itself."""
    data = data if isinstance(data, dict) else {}
    service, unusable = {}, []
    for name, kind, *_ in ALERT_FIELDS:
        value = data.get(name)
        missing = value is None or value == ''
        if kind == 'string':
            usable = isinstance(value, (str, int, float)) and not isinstance(value, bool)
            service[name] = str(value) if usable and not missing else ''
        elif kind == 'int':
            number = whole_number(value)
            usable = number is not None
            service[name] = min(max(number, 0), ALERT_MAX_TIMEOUT) if usable else 0
        else:
            flag = _flag(value)
            usable = flag is not None
            service[name] = bool(flag)
        if not usable and not missing:
            unusable.append(name)
    return service, unusable


def alert_choice(data):
    """(choice fields, unusable field names): the second button's text and the buttons' colours from an event's data, as
    strings; {} when the event uses none of them, so the alert goes out as show_alert."""
    data = data if isinstance(data, dict) else {}
    fields, unusable = {}, []
    for name, *_ in ALERT_CHOICE_FIELDS:
        value = data.get(name)
        if value is None or value == '':
            continue
        if isinstance(value, (str, int, float)) and not isinstance(value, bool):
            fields[name] = str(value)
        else:
            unusable.append(name)
    if not fields:
        return {}, unusable
    return {name: fields.get(name, '') for name, *_ in ALERT_CHOICE_FIELDS}, unusable


def choice_service(service_data, choice):
    """show_alert_choice's ten fields in the order it declares them."""
    merged = {**service_data, **choice}
    return {name: merged[name] for name in ALERT_CHOICE_ORDER}


def alert_camera(data):
    """(entity, usable): the alert's `camera` field when it names a camera or image entity; ('', True) without one."""
    value = data.get(ALERT_CAMERA_FIELD[0]) if isinstance(data, dict) else None
    if value is None or value == '':
        return '', True
    usable = isinstance(value, str) and re.fullmatch(r'[a-z0-9_]+\.[a-z0-9_]+', value.strip()) is not None and value.strip().split('.')[0] in CAMERA_DOMAINS
    return (value.strip(), True) if usable else ('', False)


def alert_action(data, name=ALERT_ACTION_FIELD[0], data_name='data'):
    """((action, data), usable): the alert's `action` and `data` (or `button2_action` and `button2_data`) when they name a
    Home Assistant action with a mapping of fields; (None, True) without one, (None, False) when it is unusable."""
    value = data.get(name) if isinstance(data, dict) else None
    if value is None or value == '':
        return None, True
    fields = data.get(data_name)
    if not isinstance(value, str) or not ACTION_NAME.fullmatch(value.strip()) or len(value) > 64 or (fields is not None and not isinstance(fields, dict)):
        return None, False
    try:
        if len(json.dumps(fields or {}, ensure_ascii=False, allow_nan=False).encode()) > ALERT_ACTION_MAX_BYTES:
            return None, False
    except (TypeError, ValueError):
        return None, False
    return (value.strip(), dict(fields or {})), True


def alert_screen_names(data):
    """(names, usable): what the event's `screen` field asks for, as a list; ([], True) without one, ([], False) when it is
    neither a name nor a list of names."""
    value = data.get(ALERT_SCREEN_FIELD[0]) if isinstance(data, dict) else None
    if value is None or value == '' or value == []:
        return [], True
    values = value if isinstance(value, list) else [value]
    if not all(isinstance(item, (str, int)) and not isinstance(item, bool) and loose(item) for item in values):
        return [], False
    return [str(item).strip() for item in values], True


def alert_screen_choice(screens, names):
    """(chosen, unknown): the screens `names` mean, in the order of `screens`, and the names that match none. A name
    matches a screen's device name, the name Home Assistant shows for it, or its room, whole and loosely written; a room
    matches every screen in it."""
    def names_of(screen):
        return {loose(value) for value in (screen.get('node'), screen.get('name'), screen.get('device'), screen.get('area')) if value}
    wanted = [(name, loose(name)) for name in names]
    chosen = [screen for screen in screens if any(key in names_of(screen) for _, key in wanted)]
    unknown = [name for name, key in wanted if not any(key in names_of(screen) for screen in screens)]
    return chosen, unknown


def alert_targets(screens):
    """(ready, skipped): the paired screens that can show an alert now, and the others with the reason, in English for the
    log (the editor shows it in its own language, app 0.2.90).

    One call per device: a screen that shows up twice (an old inbox next to a renamed one) counts once."""
    minimum = parse_firmware(ALERT_MIN_FIRMWARE)
    ready, skipped, nodes = [], [], set()
    for screen in screens:
        version = screen_firmware(screen)
        node = screen.get('node')
        if node in nodes:
            continue
        if not node:
            skipped.append((screen, english('addon.errors.alerts.no_device_name')))
        elif not screen.get('online'):
            skipped.append((screen, english('addon.errors.alerts.offline')))
        elif version is None or version < minimum:
            # The sensor's own "unknown" reads as ours, which translates.
            firmware = screen.get('firmware')
            if firmware in (None, '', 'unknown'):
                firmware = english('addon.errors.alerts.unknown_version')
            skipped.append((screen, english('addon.errors.alerts.firmware', version=firmware)))
        else:
            ready.append(screen)
            nodes.add(node)
    return ready, skipped
