"""What is inside a script of Home Assistant (docs/MCP.md, "A script is looked into"): a button that runs one does what its steps do, so a
script that unlocks the door asks "are you sure" as the lock itself would. Its steps are read from Home Assistant before a change is
made (Home.learn) and kept beside its states."""
import re

SCRIPT = re.compile(r'\bscript\.[a-z0-9_]+')
# Actions of the domain itself; every other script.<name> runs the script of that name.
OWN = ('turn_on', 'turn_off', 'toggle', 'reload')
DEEP = 5   # scripts in scripts


def scripts_in(value):
    """Every script a text, a press or a layout names."""
    if isinstance(value, str):
        return {name for name in SCRIPT.findall(value) if name.split('.')[1] not in OWN}
    return set().union(*(scripts_in(one) for one in (value.values() if isinstance(value, dict) else value if isinstance(value, (list, tuple)) else ())))


def run_by(action, target=None):
    """The script an action starts, or None."""
    domain, _, name = action.partition('.')
    if domain == 'script' and name not in OWN:
        return action
    return target if isinstance(target, str) and target.startswith('script.') and action in ('script.turn_on', 'script.toggle', 'homeassistant.turn_on', 'homeassistant.toggle') else None


def steps_of(config):
    """Every action of a script, wherever it stands (in a choice, a repeat or beside others): [(action, its targets, the rooms it names)]. The
    targets are entity ids or "all"."""
    found = []

    def walk(part):
        if isinstance(part, list):
            for one in part:
                walk(one)
        elif isinstance(part, dict):
            action = part.get('action', part.get('service'))
            if isinstance(action, str):
                target, data = ({**part[key]} if isinstance(part.get(key), dict) else {} for key in ('target', 'data'))
                named = [part.get('entity_id'), target.get('entity_id'), data.get('entity_id')]
                wide = any(where.get(key) for where in (target, data) for key in ('area_id', 'floor_id', 'device_id', 'label_id'))
                found.append((action, [one.strip() for name in named for one in (name.split(',') if isinstance(name, str) else name if isinstance(name, list) else ()) if isinstance(one, str)], wide))
            if isinstance(part.get('scene'), str):
                found.append(('scene.turn_on', [part['scene']], False))
            for key, value in part.items():
                if key not in ('data', 'target', 'variables', 'fields'):
                    walk(value)
    walk((config or {}).get('sequence'))
    return found


def sharp(script, ha, judge, seen=()):
    """Whether a script, or one it starts, does what `judge(action, target)` calls opening. A step on a room, a device or "all" of a kind
    is judged as one without a target: what it reaches may change."""
    if script in seen or len(seen) >= DEEP:
        return False
    for action, targets, wide in steps_of((getattr(ha, 'scripts', None) or {}).get(script)):
        for target in [None if one == 'all' else one for one in targets] or [None]:
            inner = run_by(action, target)
            if sharp(inner, ha, judge, (*seen, script)) if inner else judge(action, target):
                return True
        if wide and judge(action, None):
            return True
    return False
