"""What is inside a script of Home Assistant (docs/MCP.md, "A script is looked into"): a button that runs one does what its steps do, so a
script that unlocks the door asks "are you sure" as the lock itself would. What cannot be read or understood counts as opening: a
question too many is a tap, one too few is an open door.

`Inside` is the home as one change sees it. Whoever judges a press asks it for a script; one not read yet is noted in `missing`, and
Home.knowing reads those and does the work once more. So nothing has to know beforehand which scripts matter, and nothing is kept."""
import re

from button import ACTION_NAME

SCRIPT = re.compile(r'\bscript\.[a-z0-9_]+')
# Actions of the domain itself; every other script.<name> runs the script of that name.
OWN = ('turn_on', 'turn_off', 'toggle', 'reload')
STARTS = ('script.turn_on', 'script.toggle', 'homeassistant.turn_on', 'homeassistant.toggle')
WIDE = ('floor_id', 'device_id', 'label_id')
ROOM = 'room:'   # a target that is a whole room, by its id
ENTITY = re.compile(r'[a-z0-9_]+\.[a-z0-9_]+')
# An entity that is not there is judged by its kind: of these it takes more to know what they do.
UNSURE = ('cover', 'lock', 'valve', 'alarm_control_panel', 'group', 'script', 'scene')
# An action half in a template, "light.turn_{{ ... }}", is calm when it can only be one of these.
CALM = re.compile(r'(light|climate|fan|media_player|vacuum|switch|input_boolean|input_number|input_select|number|select|notify|tts)\.')
# A step the editor made on a device ({device_id, domain, type}) in the words of an action, where these differ.
DEVICE = {'cover.open': 'cover.open_cover', 'cover.open_tilt': 'cover.open_cover', 'cover.set_position': 'cover.set_cover_position', 'cover.set_tilt_position': 'cover.set_cover_position',
          'alarm_control_panel.disarm': 'alarm_control_panel.alarm_disarm', 'valve.open': 'valve.open_valve', 'valve.set_position': 'valve.set_valve_position'}


class Inside:
    def __init__(self, ha, scripts=()):
        self.ha, self.states = ha, ha.states
        self.scripts = dict(scripts)   # {entity: its config, or None for one that cannot be read}
        self.missing = set()
        # Home Assistant names the action of a script after its key, and its entity may have another name since.
        self.named = {f'script.{one["unique_id"]}': one['entity_id'] for one in ha.registry if one.get('platform') == 'script' and one.get('unique_id')}
        self.ids = {one['id']: one['entity_id'] for one in ha.registry if one.get('id')}   # the editor writes a device's entity by this id

    def script(self, entity):
        """The config of a script, None when it cannot be read; one without steps for now when it still has to be."""
        if entity in self.scripts:
            return self.scripts[entity]
        if entity not in self.states:
            return None
        self.missing.add(entity)
        return {'sequence': []}

    async def read(self):
        missing, self.missing = self.missing, set()
        self.scripts.update(await self.ha.script_configs(missing))

    def started(self, action):
        """The script an action is named after, or None."""
        domain, _, name = action.partition('.')
        return self.named.get(action, action) if domain == 'script' and name not in OWN else None

    def reached(self, targets):
        """Every entity these targets come to, those in a group and those in a room now included; None for what cannot be said."""
        found, left = set(), list(targets)
        while left:
            one = left.pop()
            one = self.ids.get(one, one) if isinstance(one, str) else None
            if one and one.startswith(ROOM):
                left += self.in_room(one[len(ROOM):])
                continue
            if one not in self.states and (not one or not ENTITY.fullmatch(one) or one.split('.')[0] in UNSURE):
                one = None
            if one not in found:
                found.add(one)
                members = ((self.states.get(one) or {}).get('attributes') or {}).get('entity_id')
                left += members if isinstance(members, (list, tuple)) else ()
        return found


    def in_room(self, area):
        """The entities of a room, as Home Assistant finds them: their own room, else that of their device."""
        if area not in {one.get('area_id') for one in self.ha.areas}:
            return [None]
        devices = {one.get('id'): one.get('area_id') for one in self.ha.devices}
        return [one['entity_id'] for one in self.ha.registry if (one.get('area_id') or devices.get(one.get('device_id'))) == area and one['entity_id'] in self.states]


def scripts_in(value):
    """Every script a text, a press or a layout names."""
    if isinstance(value, str):
        return {name for name in SCRIPT.findall(value) if name.split('.')[1] not in OWN}
    return set().union(*(scripts_in(one) for one in (value.values() if isinstance(value, dict) else value if isinstance(value, (list, tuple)) else ())))


def steps_of(config):
    """Every action of a script, wherever it stands (in a choice, a repeat or beside others): [(action, its targets)]. None for an action
    or a target that cannot be said beforehand: a template, a device, "all". None instead of the list for a script without
    steps of its own, such as one from a blueprint."""
    if not isinstance((config or {}).get('sequence'), (list, dict)):
        return None
    found = []

    def walk(part):
        if isinstance(part, list):
            for one in part:
                walk(one)
        elif isinstance(part, dict):
            if step := step_of(part):
                found.append(step)
            for key, value in part.items():
                if key not in ('data', 'data_template', 'target', 'variables', 'fields', 'event_data'):
                    walk(value)
    walk(config['sequence'])
    return found


def step_of(part):
    """(the action of a step, its targets), or None for a step that is something else."""
    action = next((part[key] for key in ('action', 'service', 'service_template') if key in part), None)
    if action is None:
        if not {'device_id', 'domain', 'type'} <= set(part) or {'condition', 'trigger', 'platform'} & set(part):
            return None
        action = f'{part["domain"]}.{part["type"]}'
        return DEVICE.get(action, action), [part.get('entity_id')]
    action = action.strip().lower() if isinstance(action, str) else ''
    if calm := not ACTION_NAME.fullmatch(action) and CALM.match(action):
        action = calm[0] + 'unknown'
    where = [part, *(part[key] for key in ('target', 'data', 'data_template') if key in part)]
    if not all(isinstance(one, dict) for one in where):
        return (action if ACTION_NAME.fullmatch(action) else None), [None]   # a template in place of the whole target
    targets = []
    for one in (one.get('entity_id') for one in where):
        names = one.split(',') if isinstance(one, str) else one if isinstance(one, list) else () if one is None else [None]
        targets += [name.strip().lower() if isinstance(name, str) else None for name in names]
    for one in where[1:]:
        rooms = one.get('area_id') or []
        targets += [ROOM + room if isinstance(room, str) else None for room in ([rooms] if isinstance(rooms, str) else rooms if isinstance(rooms, list) else [None])]
        targets += [None] if any(one.get(key) for key in WIDE) else ()
        if action == 'scene.apply':
            targets += list(one['entities']) if isinstance(one.get('entities'), dict) else ()
    return (action if ACTION_NAME.fullmatch(action) else None), targets
