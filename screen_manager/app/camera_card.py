"""What a camera can be steered and switched with, for a screen with the camera's controls (its hello says camera_controls).

Home Assistant's camera entity knows nothing of turning or of a privacy mode (CameraEntityFeature has ON_OFF and STREAM
alone). The integrations put those on the camera's device, each as an entity of its own, and they name them with the
same translation keys: the four directions (Reolink, EZVIZ, Imou: ptz_up ...; TP-Link: pan_left, tilt_up ...), a stop
(Reolink's buttons turn until it), the guard point, the zoom as a number or as two buttons, saved positions, the day
and night mode, and the switches a camera is known by (privacy, tracking, infrared, a floodlight, sleep, a siren). This
module recognises those on the device; the editor may hide each role, or name another entity for it where a camera
is not recognised. A tile keeps those choices as one option, `camera` (validate), never with a default in it:

    {"tile": "move" | "move_privacy",   keys on the tile itself; none when missing
     "panel": false,                    no panel beside the picture of its full view; a panel when missing
     "hide": [role, ...],               roles it leaves out
     "pick": {slot: entity or ""}}      a slot named by hand, or "" for none

docs/CAMERA.md, "Controls".

The `cc` block of a camera's state message, everything ready for the screen:

    mv   [up, down, left, right]   the entities of the four directions, "" where one is missing
    st   the stop: with it a direction is held (pressed it starts, let go it stops), without it a press is one step
    hm   the guard point (the pad's middle)
    z    [entity, min, max, step, value]   a zoom number;  zk  [in, out]   zoom buttons
    pr   [entity, chosen, [names], name]          saved positions (a select), and its name
    md   [entity, chosen, [[option, word]], name] the day and night mode (a select), and its name
    sw   [[entity, role, name, on, kind]]   the switches; kind 0 a switch, 1 a siren (held), 2 privacy, 3 a light
    pv   1 while the privacy mode is on: the camera shows nothing then
    pn   0 where the tile turned the panel off (its tile may still have keys)
    tk   the tile's keys: 1 the directions, 2 the directions and privacy; missing none

Everything is short and capped: a state message is at most 4096 bytes.
"""
from drawn_text import words
from light_effects import entity_name, strip_device_name

# The hello flag of a screen that draws the panel and the tile's keys (module camera_controls).
FEATURE = 'camera_controls'
# The slots a role fills, and the translation keys that fill them, in the order a camera is searched.
SLOTS = {
    'up': ('button', ('ptz_up', 'tilt_up')),
    'down': ('button', ('ptz_down', 'tilt_down')),
    'left': ('button', ('ptz_left', 'pan_left')),
    'right': ('button', ('ptz_right', 'pan_right')),
    'stop': ('button', ('ptz_stop',)),
    'home': ('button', ('guard_go_to', 'ptz_home')),
    'zoom': ('number', ('zoom', 'zoom_level')),
    'zoom_in': ('button', ('ptz_zoom_in',)),
    'zoom_out': ('button', ('ptz_zoom_out',)),
    'presets': ('select', ('ptz_preset',)),
    'mode': ('select', ('day_night_mode',)),
    'privacy': ('switch', ('privacy_mode', 'privacy', 'camera_privacy')),
    'tracking': ('switch', ('auto_tracking', 'motion_tracking')),
    'ir': ('switch', ('ir_lights', 'infrared_light', 'infrared')),
    'light': ('light', ('floodlight', 'spotlight')),
    'sleep': ('switch', ('sleep',)),
    'siren': ('siren', ('siren',)),
}
# The roles the editor shows and hides, each with the slots it holds, in the panel's order.
ROLES = {
    'move': ('up', 'down', 'left', 'right', 'stop'),
    'home': ('home',),
    'zoom': ('zoom', 'zoom_in', 'zoom_out'),
    'presets': ('presets',),
    'mode': ('mode',),
    'privacy': ('privacy',),
    'tracking': ('tracking',),
    'ir': ('ir',),
    'light': ('light',),
    'sleep': ('sleep',),
    'siren': ('siren',),
}
SWITCHES = ('privacy', 'tracking', 'ir', 'light', 'sleep', 'siren')
KIND = {'privacy': 2, 'siren': 1, 'light': 3}
# Where a slot may be named by hand: the domains Home Assistant's entity of that kind may be.
PICKABLE = {slot: ({'switch', 'input_boolean'} if domain == 'switch' else {domain}) for slot, (domain, _) in SLOTS.items()}
# A hand-picked switch may be any switch-like entity: a privacy mode an integration offers as a light or a select is rare.
PICKABLE['siren'] = {'siren', 'switch'}
PICKABLE['light'] = {'light', 'switch'}
TILE_KEYS = ('none', 'move', 'move_privacy')
OPTION = 'camera'
ENTITY_BYTES = 255
MAX_CHOICES = 8
NAME_BYTES = 32


def _usable(item):
    return isinstance(item, dict) and not item.get('disabled_by') and not item.get('hidden_by')


def _key_of(item, keys):
    key = item.get('translation_key') or ''
    eid = str(item.get('entity_id') or '')
    return key in keys or eid.endswith(tuple('_' + k for k in keys))


def found(entity, device):
    """{slot: entity} as the camera's device has them, recognised by their translation keys (or the end of their id)."""
    out = {}
    for slot, (domain, keys) in SLOTS.items():
        for key in keys:  # in the order of the keys: Reolink's privacy_mode before a looser match
            hit = next((item['entity_id'] for item in device or () if _usable(item) and item.get('entity_id') != entity
                        and str(item.get('entity_id', '')).split('.')[0] == domain and _key_of(item, (key,))), None)
            if hit:
                out[slot] = hit
                break
    return out


def validate(value):
    """A tile's `camera` option as it is stored: its choices without their defaults, or None for all of them.
    Raises ValueError (naming the part) for anything else."""
    if value is None:
        return None
    if not isinstance(value, dict) or set(value) - {'tile', 'panel', 'hide', 'pick'}:
        raise ValueError('camera')
    out = {}
    if 'tile' in value:
        if value['tile'] not in TILE_KEYS:
            raise ValueError('camera.tile')
        if value['tile'] != TILE_KEYS[0]:
            out['tile'] = value['tile']
    if 'panel' in value:
        if value['panel'] is not True and value['panel'] is not False:
            raise ValueError('camera.panel')
        if value['panel'] is False:
            out['panel'] = False
    if 'hide' in value:
        hide = value['hide']
        if not isinstance(hide, list) or any(role not in ROLES for role in hide):
            raise ValueError('camera.hide')
        if hide:
            out['hide'] = [role for role in ROLES if role in hide]
    if 'pick' in value:
        pick = value['pick']
        if not isinstance(pick, dict) or any(slot not in SLOTS for slot in pick):
            raise ValueError('camera.pick')
        for slot, eid in pick.items():
            if not isinstance(eid, str) or len(eid.encode()) > ENTITY_BYTES or (eid and (eid.count('.') != 1 or eid.split('.')[0] not in PICKABLE[slot])):
                raise ValueError('camera.pick')
        if pick:
            out['pick'] = dict(pick)
    return out or None


def _own(options):
    own = (options or {}).get(OPTION)
    return own if isinstance(own, dict) else {}


def chosen(entity, device, options):
    """{slot: entity} for this tile: what is recognised, what was named by hand (`pick`, "" leaves a slot empty),
    without the roles the tile hides (`hide`)."""
    own = _own(options)
    slots = found(entity, device)
    for slot, value in (own.get('pick') or {}).items():
        if slot not in SLOTS:
            continue
        if value:
            slots[slot] = value
        else:
            slots.pop(slot, None)
    for role in own.get('hide') or ():
        for slot in ROLES.get(role, ()):
            slots.pop(slot, None)
    return slots


def has_controls(entity, device, options=None):
    """Whether the camera has anything to steer or switch (the editor offers the tile's keys and the panel)."""
    return bool(chosen(entity, device, options))


def _state(states, eid):
    return states.get(eid) or {}


def _available(states, eid):
    return _state(states, eid).get('state') not in (None, 'unavailable')


def _number(value):
    try:
        number = float(value)
    except (TypeError, ValueError):
        return None
    return number if number == number and abs(number) < 1e9 else None


def _short(number):
    return int(number) if number is not None and float(number).is_integer() else number


def payload(entity, states, device, options=None, registry=None, ha_words=None, device_name=None):
    """The `cc` block of a camera's state message; None when there is nothing to steer or switch, or when the tile has
    neither keys nor a panel."""
    import core  # core validates the option with this module
    own = _own(options)
    panel = own.get('panel', True) is not False
    keys = TILE_KEYS.index(own['tile']) if own.get('tile') in TILE_KEYS else 0
    if not panel and not keys:
        return None
    slots = chosen(entity, device, options)
    registry = {**{item.get('entity_id'): item for item in device or () if isinstance(item, dict)}, **(registry or {})}
    result = {}
    # With the privacy mode on, a camera (a Reolink) makes every other part of itself unavailable until it ends: they
    # stay in the block, so the panel keeps its shape under the finger that turns privacy off again (the screen locks
    # them meanwhile). Otherwise a part that is unavailable is left out.
    private = bool(slots.get('privacy')) and _state(states, slots['privacy']).get('state') == 'on'
    def _ready(states, eid):
        return bool(eid) and (_available(states, eid) or (private and eid in states))
    move = [slots.get(s, '') if _ready(states, slots.get(s, '')) else '' for s in ('up', 'down', 'left', 'right')]
    if any(move):
        result['mv'] = move
        if slots.get('stop') and _ready(states, slots['stop']):
            result['st'] = slots['stop']
    if slots.get('home') and _ready(states, slots['home']):
        result['hm'] = slots['home']
    zoom = slots.get('zoom')
    if zoom and _ready(states, zoom):
        attrs = _state(states, zoom).get('attributes') or {}
        low, high, step, value = (_number(attrs.get('min')), _number(attrs.get('max')), _number(attrs.get('step')),
                                  _number(_state(states, zoom).get('state')))
        if low is not None and high is not None and high > low:
            result['z'] = [zoom, _short(low), _short(high), _short(step or 1), _short(value if value is not None else low)]
    if 'z' not in result and slots.get('zoom_in') and slots.get('zoom_out'):
        result['zk'] = [slots['zoom_in'], slots['zoom_out']]
    for slot, key in (('presets', 'pr'), ('mode', 'md')):
        eid = slots.get(slot)
        if not eid or not _ready(states, eid):
            continue
        state = _state(states, eid)
        attrs = state.get('attributes') or {}
        found_options = [o for o in attrs.get('options') or () if isinstance(o, str)][:MAX_CHOICES]
        if not found_options:
            continue
        entry = registry.get(eid) or {}
        current = found_options.index(state.get('state')) if state.get('state') in found_options else -1
        name = words(strip_device_name(entity_name(eid, entry, states, ha_words), device_name), NAME_BYTES)
        if slot == 'presets':
            result[key] = [eid, current, [words(o, 20) for o in found_options], name]
        else:
            result[key] = [eid, current, [[o, words(core.state_word(eid, o, attrs, entry, ha_words) or o.replace('_', ' ').capitalize(), 20)]
                                          for o in found_options], name]
    switches = []
    for role in SWITCHES:
        eid = slots.get(role)
        if not eid or not _ready(states, eid):
            continue
        entry = registry.get(eid) or {}
        name = strip_device_name(entity_name(eid, entry, states, ha_words), device_name)
        on = 1 if _state(states, eid).get('state') == 'on' else 0
        switches.append([eid, role, words(name, NAME_BYTES), on, KIND.get(role, 0)])
    if switches:
        result['sw'] = switches
    if not result:
        return None
    if private:
        result['pv'] = 1
    if not panel:
        result['pn'] = 0
    if keys and 'mv' in result:
        result['tk'] = keys
    return result


def related(entity, device, options=None):
    """The entities whose change changes the block: every slot the tile uses."""
    return list(dict.fromkeys(chosen(entity, device, options).values()))


def offer(entity, device, states, registry=None, ha_words=None, device_name=None):
    """What the editor shows for a camera tile: each slot as recognised, and the entities of the device it may name
    instead, per slot (any entity of Home Assistant may be named by hand as well; these come first)."""
    registry = registry or {}
    recognised = found(entity, device)
    candidates = {}
    for slot, domains in PICKABLE.items():
        rows = []
        for item in device or ():
            eid = str(item.get('entity_id', ''))
            if eid == entity or not _usable(item) or eid.split('.')[0] not in domains:
                continue
            name = strip_device_name(entity_name(eid, registry.get(eid) or item, states, ha_words), device_name)
            rows.append([eid, name])
        candidates[slot] = rows
    return {'found': recognised, 'device': candidates, 'roles': {role: list(slots) for role, slots in ROLES.items()},
            'names': {eid: name for rows in candidates.values() for eid, name in rows}}
