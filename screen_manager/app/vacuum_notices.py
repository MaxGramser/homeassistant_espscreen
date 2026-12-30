"""What a robot vacuum asks of its people: why it stopped, what its tanks and bins need, what is due for care.

Read from Home Assistant's entities of the robot's own device and of its dock's (Registry.robot_entries: Roborock makes
the dock a device of its own). Only what an integration says is wrong counts: a sensor of an error, a binary sensor of
the class "problem" or one of the few that say it without that class (PROBLEMS), a part whose life ran out (CARE).

A notice is [level, icon, title, what to do, what its key does, the key's word]. Level 0: the robot stopped. Level 1: it
needs a hand. Level 2: care that is due, which only the list shows, never the tile. What a key does is a button's
entity, the robot itself (go on) or `locate`. One notice for one meaning: a dock whose error says `water_empty` and a
sensor that says the clean tank is empty are the same empty tank.

The words come from here in the screen's own language (addon.screen.vacuum_notice), so a screen needs no room for them
and a robot of another make needs no new firmware. The screen: vacuum_notices in vacuum_card_lvgl.h.
"""
import json
import math

import catalogue
import core
from i18n import screen_t
from light_effects import entity_name, strip_device_name

# The hello flag of a screen that shows them.
FEATURE = 'vacuum_notices'
MOST = 8
# A state message holds 4096 bytes (page_delivery.MAX_MESSAGE); its `x` keeps under this much with the notices in it.
ROOM = 3300
TEXT = 'addon.screen.vacuum_notice.'
NEUTRAL = frozenset(('', 'none', 'ok', 'no_error', 'no_warning', 'normal', 'unknown', 'unavailable', 'installed'))
GLYPH = {'water': 'F058D', 'dirty': 'F1502', 'bin': 'F0A79', 'robot': 'F070D', 'filter': 'F0D43', 'brush': 'F00E2', 'alert': 'F0028'}

# meaning: (icon, the buttons that act on it, the word on their key). Its title and what to do are texts of its name.
MEANINGS = {
    'water': ('water', (), ''), 'clean': ('water', (), ''), 'dirty': ('dirty', (), ''), 'fluid': ('dirty', (), ''),
    'bin': ('bin', ('empty_dustbin', 'station_action_empty_dustbin'), 'empty'), 'bag': ('bin', (), ''), 'no_bin': ('bin', (), ''),
    'duct': ('alert', ('resolve_dock_error',), 'solved'), 'stuck': ('robot', (), ''), 'lifted': ('robot', (), ''), 'lost': ('robot', (), ''),
    'filter': ('filter', (), ''), 'side': ('alert', (), ''), 'brush': ('alert', (), ''), 'stopped': ('alert', (), ''),
}
# It stands somewhere in the house: the room it was in last, and a key that makes it call.
FAR = ('stuck', 'lifted', 'lost')
# Binary sensors that are on when something is wrong.
PROBLEMS = {'water_shortage': 'water', 'is_water_shortage': 'water', 'clean_box_empty': 'clean', 'water_tank_empty': 'clean',
            'dirty_box_full': 'dirty', 'clean_fluid_empty': 'fluid', 'bin_full': 'bin', 'robot_cleaner_dust_bag': 'bag'}
# Sensors that say an error in a word, and those that say it of one tank.
ERROR_KEYS = ('vacuum_error', 'operational_error', 'dock_error', 'error')
TANKS = {'low_water_warning': 'clean', 'clean_water_tank_status': 'clean', 'dirty_water_tank_status': 'dirty'}
ERRORS = {
    **dict.fromkeys(('robot_trapped', 'stuck', 'wheels_jammed', 'bumper_stuck', 'robot_on_carpet', 'trapped', 'wheelblocked', 'unabletomove',
                     'cannot_reach_target_area'), 'stuck'),
    **dict.fromkeys(('wheels_suspended', 'robot_tilted', 'cliff_sensor_error', 'trappedcliff'), 'lifted'),
    **dict.fromkeys(('return_to_dock_fail', 'failed_to_find_charging_dock', 'unabletofinddock'), 'lost'),
    **dict.fromkeys(('no_dustbin', 'dust_bin_missing', 'dustbinremoved'), 'no_bin'),
    **dict.fromkeys(('filter_blocked', 'strainer_error', 'filter_screen_exception'), 'filter'),
    **dict.fromkeys(('side_brush_jammed', 'side_brush_error', 'sidebrushstuck'), 'side'),
    **dict.fromkeys(('main_brush_jammed', 'brush_jammed', 'mainbrushstuck'), 'brush'),
    **dict.fromkeys(('water_empty', 'clear_water_box_exception', 'water_tank_empty'), 'clean'),
    **dict.fromkeys(('waste_water_tank_full', 'dirty_water_tank_full'), 'dirty'),
    'dust_bin_full': 'bin', 'duct_blockage': 'duct',
}
# What is left of a part's life: (icon, the text of its name, the buttons that start its count again).
CARE = {
    'main_brush_time_left': ('brush', 'main_brush', ('reset_main_brush_consumable',)),
    'side_brush_time_left': ('brush', 'side_brush', ('reset_side_brush_consumable',)),
    'filter_time_left': ('filter', 'air_filter', ('reset_air_filter_consumable',)),
    'sensor_time_left': ('robot', 'sensors', ('reset_sensor_consumable',)),
    'strainer_time_left': ('filter', 'dock_strainer', ('reset_dock_strainer_consumable',)),
    'cleaning_brush_time_left': ('brush', 'dock_brush', ('reset_dock_cleaning_brush_consumable',)),
    'main_brush_left': ('brush', 'main_brush', ('reset_vacuum_main_brush',)),
    'side_brush_left': ('brush', 'side_brush', ('reset_vacuum_side_brush',)),
    'filter_left': ('filter', 'air_filter', ('reset_vacuum_filter',)),
    'sensor_dirty_left': ('robot', 'sensors', ('reset_vacuum_sensor_dirty',)),
    'lifespan_brush': ('brush', 'main_brush', ('reset_lifespan_brush',)),
    'lifespan_main_brush': ('brush', 'main_brush', ('reset_lifespan_main_brush',)),
    'lifespan_side_brush': ('brush', 'side_brush', ('reset_lifespan_side_brush',)),
    'lifespan_filter': ('filter', 'air_filter', ('reset_lifespan_filter',)),
}
HOURS = {'s': 3600, 'min': 60, 'h': 1, 'd': 1 / 24}
ACTIONS = {key for _, keys, _ in MEANINGS.values() for key in keys} | {key for _, _, keys in CARE.values() for key in keys}


def _usable(item):
    return isinstance(item, dict) and isinstance(item.get('entity_id'), str) and not item.get('disabled_by') and not item.get('hidden_by')


def _key(item, table):
    """Which of `table` a registry entry is: by its translation key, or without one by the end of its entity id."""
    key = item.get('translation_key')
    if key:
        return key if key in table else None
    eid = item['entity_id']
    # "last_error" keeps what once was wrong.
    return next((k for k in table if eid.endswith('_' + k) and not eid.endswith('_last_' + k)), None)


def _reads(item, states):
    """Whether an entity says something here: what the block is read from, and so what sends it again."""
    kind = item['entity_id'].split('.')[0]
    if kind == 'binary_sensor':
        return bool(_key(item, PROBLEMS)) or ((states.get(item['entity_id']) or {}).get('attributes') or {}).get('device_class') == 'problem'
    if kind == 'sensor':
        return bool(_key(item, ERROR_KEYS) or _key(item, TANKS) or _key(item, CARE))
    return kind == 'button' and bool(_key(item, ACTIONS))


def related(entries, states):
    """The entities whose change changes the notices."""
    return [item['entity_id'] for item in entries or () if _usable(item) and _reads(item, states)]


def _late(left, unit):
    """How far over: the integrations count the hours a part has worked, not the days on the calendar."""
    hours = int(-left / HOURS[unit]) if unit in HOURS else 0
    return screen_t(TEXT + 'over', n=hours) if hours > 0 else screen_t(TEXT + 'due')


def rows(entity, entries, states, words=None, device_name=None, room=None):
    """The notices of a robot, the gravest first."""
    robot = states.get(entity) or {}
    attrs = robot.get('attributes') or {}
    state = robot.get('state')
    if state in (None, 'unavailable', 'unknown'):
        return []
    features = attrs.get('supported_features') or 0
    entries = [item for item in entries or () if _usable(item) and _reads(item, states)]
    buttons = {_key(item, ACTIONS): item['entity_id'] for item in entries if item['entity_id'].startswith('button.')
               and (states.get(item['entity_id']) or {}).get('state') not in (None, 'unavailable')}
    found = {}

    def add(meaning, level):
        icon, keys, word = MEANINGS[meaning]
        button = next((buttons[k] for k in keys if k in buttons), '')
        if meaning == 'bin' and state != 'docked':
            button = ''  # only a robot in its dock can be emptied there
        if meaning not in found or level < found[meaning][0]:
            found[meaning] = [level, GLYPH[icon], screen_t(TEXT + meaning), screen_t(TEXT + meaning + '_do'), button, screen_t(TEXT + word) if button else '']

    def say(key, level, title):
        found.setdefault(key, [level, GLYPH['alert'], title, screen_t(TEXT + 'stopped_do'), '', ''])

    for item in entries:
        eid = item['entity_id']
        kind, sensor = eid.split('.')[0], states.get(eid) or {}
        value, more = str(sensor.get('state', '')).lower(), sensor.get('attributes') or {}
        if kind == 'binary_sensor':
            if value != 'on':
                continue
            if meaning := PROBLEMS.get(_key(item, PROBLEMS)):
                add(meaning, 1)
            else:
                say(eid, 1, strip_device_name(entity_name(eid, item, states, words), device_name))
        elif kind == 'sensor' and value not in NEUTRAL:
            if tank := TANKS.get(_key(item, TANKS)):
                add(tank, 1)
            elif error := _key(item, ERROR_KEYS):
                level = 0 if state == 'error' and error != 'dock_error' else 1
                if value in ERRORS:
                    add(ERRORS[value], level)
                elif value.isdigit():
                    # A number is a code of its maker's (Ecovacs, 100 for "nothing", 0 elsewhere); the words stand beside it.
                    if value not in ('0', '100') and isinstance(more.get('description'), str) and more['description']:
                        say(value, level, more['description'])
                else:
                    say(value, level, core.state_word(eid, value, more, item, words) or value.replace('_', ' ').capitalize())
            elif part := CARE.get(_key(item, CARE)):
                try:
                    left = float(value)
                except ValueError:
                    continue
                if math.isfinite(left) and left <= 0:
                    icon, name, keys = part
                    button = next((buttons[k] for k in keys if k in buttons), '')
                    found[name] = [2, GLYPH[icon], screen_t(TEXT + name), _late(left, more.get('unit_of_measurement')),
                                   button, screen_t(TEXT + 'done') if button else '']
    # The dock's clean tank and "short of water" on the robot at once: the tank is the cause.
    if 'clean' in found:
        found.pop('water', None)
    # It stopped, and no sensor says why: what an older integration says beside its state, else that it did.
    if state == 'error' and not any(row[0] == 0 for row in found.values()):
        said = next((attrs[k] for k in ('error', 'error_message') if isinstance(attrs.get(k), str) and attrs[k].lower() not in NEUTRAL), None)
        if said:
            say('said', 0, said)
        else:
            add('stopped', 0)
    for meaning in FAR:
        if row := found.get(meaning):
            if room:
                row[3] = f'{room} · {row[3]}'
            if features & catalogue.bits('vacuum', 'LOCATE'):
                row[4], row[5] = 'locate', screen_t(TEXT + 'find')
    # What stopped it goes on from here, once it is solved.
    if features & catalogue.bits('vacuum', 'START'):
        for row in found.values():
            if row[0] == 0 and not row[4]:
                row[4], row[5] = entity, screen_t(TEXT + 'go_on')
    order = sorted(found.values(), key=lambda row: row[0])
    return [[level, icon, core.words(title, 64), core.words(todo, 96), act, core.words(word, 32)] for level, icon, title, todo, act, word in order[:MOST]]


def payload(entity, entries, states, words=None, device_name=None, room=None):
    """The `nt` block of a vacuum's state message; None while there is nothing."""
    found = rows(entity, entries, states, words, device_name, room)
    return {'t': core.words(screen_t(TEXT + 'title'), 32), 'n': core.words(screen_t(TEXT + 'now'), 32),
            'c': core.words(screen_t(TEXT + 'care'), 32), 'l': found} if found else None


def fitted(block, beside):
    """The block with as many notices as still fit beside the rest of the message, the least grave given up first."""
    def size():
        return len(json.dumps([beside, block], ensure_ascii=False, separators=(',', ':')).encode())
    while block and size() > ROOM:
        block = {**block, 'l': block['l'][:-1]} if len(block['l']) > 1 else None
    return block
