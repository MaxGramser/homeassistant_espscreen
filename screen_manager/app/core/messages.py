"""The messages a screen gets for its tiles: the state in Home Assistant's own words, the extras of its type, and the
packets they travel in."""
import base64
import hashlib
import json
import math
import secrets

import button as button_tile
import calendar_feed
import catalogue
import light_presets
import meter
import text_tile
import todo_feed
from drawn_text import short, words
from core.actions import action_for_screen, FAVORITE_OWN, validate_tap_action
from core.grid import span_of
from core.tiles import (BOOL_ATTRS, BUILTIN, builtin_name, MAP_OWN, resolve_controls, ROW_LIST_BYTES, ROW_LIST_MOST,
                        ROW_LISTS, SHOWN_ATTRS, STATE_BYTES, TEXT_DOMAINS, TEXT_STATE_BYTES, tile_icon, WEATHER_WEEK)


def screen_options(tile, attrs, state=None, entry=None, key=0):
    """Stored options on the wire; `icon` travels as the resolved codepoint (firmware 0.2.18+, ignored before)
    and `controls` only as the set the card really shows (firmware 0.2.19+, ignored before)."""
    # A map's own choices stay in the app: who is on it and how it frames them say where people are (app 0.4.33).
    # So do a favourite's own (app 0.4.42): the screen asks to play its tile, never an id.
    # A calendar's filters stay too (calendar_feed.OWN): the screen gets the events they let through.
    options = {k: v for k, v in tile.get('options', {}).items() if k not in ('icon', 'controls', 'action', 'button', 'takeover', text_tile.OPTION, *MAP_OWN, *FAVORITE_OWN, *calendar_feed.OWN, *todo_feed.OWN)}
    # Whether a tile takes the page over is said once its size and its screen are known (TileMessage.takeover).
    # A meter's colours travel as numbers (firmware 0.56.0): the screen keeps no table of names.
    options = meter.screen_options(options)
    # A light preset's device settings travel as [entity, value] pairs.
    if isinstance(options.get(light_presets.OPTION), list):
        options[light_presets.OPTION] = light_presets.screen_presets(options[light_presets.OPTION])
    icon = tile_icon(tile, attrs, state, entry)
    if icon:
        options['icon'] = icon
    controls = resolve_controls(tile)
    if controls:
        options['controls'] = controls
    # Perform action travels in the firmware's compact form (0.2.58+); older firmware taps automatically.
    action = tile.get('options', {}).get('action')
    if options.get('tap') == 'action' and isinstance(action, dict):
        try:
            options['act'] = action_for_screen(validate_tap_action(action))
        except ValueError:
            pass
    # The presses someone chose, a button's or another tile's, as the screen does them (button.wire): `key`, the tile's
    # slot, comes back with a press.
    if tile.get('options', {}).get('button') or tile['entity'] == button_tile.ENTITY:
        options.update(button_tile.wire(tile.get('options', {}).get('button') or {}, key))
    return options if options or 'options' in tile else None


def rounded_state(value, precision):
    """A sensor's state as Home Assistant shows it with a display precision (app 0.2.67): "21.456" at 1 becomes "21.5".
    No thousands separators, so the screen still reads the number; anything that isn't a number stays as it is."""
    if type(precision) is not int or not 0 <= precision <= 6:
        return value
    try:
        number = float(value)
    except (TypeError, ValueError):
        return value
    if not math.isfinite(number):
        return value
    from decimal import ROUND_HALF_UP, Decimal, InvalidOperation
    try:
        text = format(Decimal(str(value)).quantize(Decimal(1).scaleb(-precision), rounding=ROUND_HALF_UP), 'f')
    except InvalidOperation:  # more digits than Decimal's context holds, such as 1e30: the value is fine as it is
        return value
    return text[1:] if text.startswith('-') and not text.strip('-0.') else text


def ha_word(entity_id, suffix, attributes, entry, words):
    """Home Assistant's English word for `suffix` (`state.<state>`, or `state_attributes.<attribute>.state.<value>`) as its
    frontend picks it: the integration's word for the entity's translation key, then the domain's word for the state's
    device class, then the domain's. None when Home Assistant has none (frontend/get_translations `entity` and
    `entity_component`, app 0.2.67)."""
    if not isinstance(words, dict) or not words or not isinstance(entity_id, str):
        return None
    domain = entity_id.split('.', 1)[0]
    entry = entry if isinstance(entry, dict) else {}
    device_class = attributes.get('device_class') if isinstance(attributes, dict) else None
    keys = []
    if entry.get('platform') and entry.get('translation_key'):
        keys.append(f"component.{entry['platform']}.entity.{domain}.{entry['translation_key']}.{suffix}")
    if isinstance(device_class, str) and device_class:
        keys.append(f'component.{domain}.entity_component.{device_class}.{suffix}')
    keys.append(f'component.{domain}.entity_component._.{suffix}')
    return next((words[key] for key in keys if isinstance(words.get(key), str) and words[key]), None)


def state_word(entity_id, state, attributes, entry, words):
    """Home Assistant's word for a state ("rinsing" is "Rinsing", "heat_cool" is "Heat/Cool"), or None."""
    return ha_word(entity_id, f'state.{state}', attributes, entry, words) if isinstance(state, str) and state else None


def attribute_word(entity_id, attribute, value, attributes, entry, words):
    """Home Assistant's word for an attribute's value, such as a robot's suction level, or None."""
    if not isinstance(value, str) or not value:
        return None
    return ha_word(entity_id, f'state_attributes.{attribute}.state.{value}', attributes, entry, words)


def state_message(index, tile, states, extra=None, precision=None, entry=None, units=None, week=False):
    if tile['entity'] in BUILTIN:
        message = {'v': 1, 'op': 'state', 'i': index, 'entity': tile['entity'],
                   'name': words(tile['name'] or builtin_name(tile['entity']), 80), 'state': 'ok', 'a': {}}
        # The same wire form as any tile, so a chosen icon travels as its codepoint (app 0.2.74+).
        options = screen_options(tile, {}, key=tile.get('slot', index))
        if tile['entity'] == button_tile.ENTITY:
            message['name'] = words(tile['name'] or '', 80)
        if options is not None:
            message['o'] = options
        # The map tile's movement mark (app 0.4.36), as any map's.
        if extra:
            message['x'] = extra
        return message
    state = states.get(tile['entity'], {})
    attrs = state.get('attributes', {})
    bounded = {}
    # The type's attributes (the tile catalogue): every tile's and its own, a weather's week only to a screen that draws it.
    for key in catalogue.attributes(tile['entity'].split('.', 1)[0], (WEATHER_WEEK,) if week else ()):
        value = attrs.get(key)
        if isinstance(value, bool):
            if key in BOOL_ATTRS:
                bounded[key] = value
            continue
        if value is None:
            continue
        if isinstance(value, (int, float)):
            # supported_features is a bit field (media players exceed 8 million); other numbers are display values.
            if math.isfinite(value) and abs(value) <= (2**31 if key == 'supported_features' else 1000000):
                bounded[key] = value
        elif isinstance(value, str):
            # What a player plays is only shown; any other word can be one the screen reads or sends back.
            bounded[key] = (words if key in SHOWN_ATTRS else short)(value, 48)
        elif isinstance(value, list):
            # Attribute lists have bounded lengths, strings and numeric ranges.
            # A select's options run to sixteen (firmware 0.3.3 pages through them; older firmware keeps the first eight).
            # A remote's activities (firmware 0.22.0+) are a select's options on its card, so they run to sixteen too.
            # A thermostat's modes, fan speeds and swings run to what its card lists (ROW_LISTS).
            limit = (2 if key == 'hs_color' else 4 if key == 'fan_speed_list' else 16 if key in ('options', 'activity_list')
                     else ROW_LIST_MOST if key in ROW_LISTS else 8)
            bounded[key] = [short(v, 48) if isinstance(v, str) else v for v in value[:limit]
                            if isinstance(v, str) or isinstance(v, (float, int)) and math.isfinite(v) and abs(v) <= 1000000]
            while key in ROW_LISTS and len(json.dumps(bounded[key], ensure_ascii=False, separators=(',', ':')).encode()) > ROW_LIST_BYTES:
                bounded[key].pop()
    # A thermostat or a water heater without a step of its own steps as Home Assistant's own controls step it: 1 degree in Fahrenheit,
    # half a degree otherwise (hui-target-temperature-card-feature), which also decides the decimals it shows.
    if tile['entity'].startswith(('climate.', 'water_heater.')) and 'target_temp_step' not in bounded and units is not None:
        bounded['target_temp_step'] = 1 if units.get('temperature') == '°F' else 0.5
    options = screen_options(tile, attrs, state.get('state'), entry, key=tile.get('slot', index))
    return {'v': 1, 'op': 'state', 'i': index, 'entity': tile['entity'],
            'name': words(tile['name'] or attrs.get('friendly_name') or tile['entity'], 80),
            # A sensor's state is only shown; any other can be a word the screen reads or sends back (an option, a text).
            'state': words(rounded_state(state.get('state', 'unavailable'), precision), STATE_BYTES) if tile['entity'].startswith('sensor.')
                     else short(state.get('state', 'unavailable'), TEXT_STATE_BYTES if tile['entity'].startswith(TEXT_DOMAINS) else STATE_BYTES), 'a': bounded,
            **({'o': options} if options is not None else {}), **({'x': extra} if extra else {})}


def drawn_controls(message, features):
    """The controls a screen draws right for this tile (app 0.4.32), in place of ones it would get wrong: what the entity
    can draw and what the screen's hello says it draws (catalogue.drawn_controls). `features`: the list the screen's
    hello said, None where it is not known (the editor's preview, which runs the newest firmware)."""
    return catalogue.drawn_controls(message, features, span_of)


def encode(message):
    """The message as the firmware parses it: compact JSON, at most 4096 bytes."""
    raw = json.dumps(message, ensure_ascii=False, separators=(',', ':'), allow_nan=False)
    if len(raw.encode()) > 4096:
        raise ValueError('The screen message is too large.')
    return raw


def revision(message):
    """Short fingerprint of a layout message; the screen echoes it back on every ping."""
    return hashlib.sha256(json.dumps(message, sort_keys=True, separators=(',', ':')).encode()).hexdigest()[:12]


def packets(message, token=None):
    """The message as base64 chunks for the 255-character text inbox (firmware before 0.2.33)."""
    encoded = base64.b64encode(encode(message).encode()).decode('ascii')
    token = token or secrets.token_hex(8)
    chunks = [encoded[i:i+200] for i in range(0, len(encoded), 200)]
    return [f'{token}|{i}|{int(i == len(chunks)-1)}|{part}' for i, part in enumerate(chunks)]
