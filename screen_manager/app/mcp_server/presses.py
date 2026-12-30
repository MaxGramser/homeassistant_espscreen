"""What a key on the glass does, in words (docs/MCP.md, "What a button does"): an action an AI puts on a screen is one somebody
presses later, a lock or a garage door included. So every answer that places one names the action and the entity it acts on,
and an action or an entity Home Assistant does not have is refused before it is on the glass."""
import button as button_tile
import ha_catalogue
from core import short
from mcp_server.tool import Refused, unknown
from mcp_server.within import STARTS, steps_of

# What lets somebody into the home, leaves it unguarded or stops Home Assistant: such a tap asks first unless the assistant was told
# otherwise (Draft.ask_first).
OPENS = {'lock.unlock', 'lock.open', 'alarm_control_panel.alarm_disarm', 'valve.open_valve', 'valve.toggle', 'valve.set_valve_position', 'homeassistant.restart',
         'homeassistant.stop'}
RUNS = {'shell_command', 'hassio'}
GATES = {'garage', 'gate', 'door'}
COVERS = {'cover.open_cover', 'cover.toggle', 'cover.set_cover_position'}
# Home Assistant hands these on to the entity's own domain when that has an action of the name: valve.toggle and cover.toggle exist, a lock
# has none today. An integration may add one, so the kind of the entity counts and not what exists now.
GENERIC = {'homeassistant.toggle', 'homeassistant.turn_on', 'homeassistant.turn_off'}
GUARDS = ('lock.', 'valve.', 'alarm_control_panel.')
WORDS = {'back': 'goes back to the page before', 'home': 'goes to the first page', 'standby': 'puts the screen in standby',
         'settings': 'opens the settings of the screen', 'card': 'opens the card of the tile', 'toggle': 'switches the entity of the tile',
         'none': 'does nothing'}


def careful(press, known, entity=None):
    """Whether a press opens something, takes a guard away or stops something, by itself or in the script it runs. `known`: the home
    (within.Inside). `entity`: the tile's own, which an action without a target acts on."""
    action, target = press.get('action'), press.get('target') or entity
    if press.get('local') == 'toggle' and entity:   # the tile's own On / off
        action, target = f'{entity.split(".")[0]}.toggle', entity
    named = (press.get('data') or {}).get('entities') if action == 'scene.apply' else None
    return isinstance(action, str) and opening(action, [*([target] if target else ()), *(named if isinstance(named, dict) else ())], known, set())


def opening(action, targets, known, seen):
    """The same for an action and what it acts on, None for what nobody can say. `seen`: the scripts looked into already."""
    if action is None or action in OPENS or action.split('.')[0] in RUNS:
        return True
    if script := known.started(action):
        return sharp(script, known, seen)
    reached = known.reached(targets)
    if action in STARTS and any(one and one.startswith('script.') and sharp(one, known, seen) for one in reached):
        return True
    if action in ('script.turn_on', 'script.toggle'):
        return not targets or None in reached
    guarded = any(one and (one.startswith(GUARDS) or ((known.states.get(one) or {}).get('attributes') or {}).get('device_class') in GATES) for one in reached
                  if action not in COVERS or one is None or one.startswith(('cover.', *GUARDS)))
    if action in ('scene.turn_on', 'scene.apply'):
        return guarded   # only what the scene itself says is in it
    return (action in COVERS or action in GENERIC) and (guarded or not targets or None in reached)


def sharp(script, known, seen):
    """Whether a script, or one it starts, opens something, or may."""
    if script in seen:
        return False   # said already, or being looked into right now
    seen.add(script)
    steps = steps_of(known.script(script))
    return steps is None or any(opening(action, targets, known, seen) for action, targets in steps)


def check_action(ha, action, data=None, target=None, where='The action'):
    """Refused for an action Home Assistant does not have, one that only answers a question, a field it does not know, or
    an entity that is not there. Passes while Home Assistant has not said what it has."""
    if not isinstance(action, str) or not button_tile.ACTION_NAME.fullmatch(action):
        raise Refused(f'{where} must be written as domain.action, such as light.turn_on.')
    services = getattr(ha, 'services', None) or {}
    if target is not None and target not in ha.states:
        raise unknown('entity', target, [e for e in ha.states if e.split('.')[0] == str(target).split('.')[0]])
    if not services:
        return
    domain, name = action.split('.', 1)
    if domain == 'script' and (keys := {one['entity_id']: one.get('unique_id') for one in ha.registry if one.get('platform') == 'script'}):
        # A new script is an entity a moment before its action is known; one whose entity has another name is called by its key.
        if name in keys.values() or action in ha.states and action not in keys:
            return
    elif domain == 'script' and action in ha.states:
        return
    if name not in (services.get(domain) or {}):
        raise unknown('action', action, [f'{domain}.{one}' for one in services.get(domain) or {}] or [f'{one}.*' for one in services])
    described = services[domain][name]
    reaches(action, described, data or {}, target, where)
    if ha_catalogue.answers_only(described):
        raise Refused(f'{action} only answers a question; a key has nowhere to show the answer.')
    fields = fields_of(described)
    wrong = [key for key in data or {} if fields and key not in fields and key not in button_tile.TARGET_KEYS]
    if wrong:
        raise unknown('field', wrong[0], fields, f' in {action}')


def reaches(action, described, data, target, where):
    """Refused for an action that would find nothing to act on: a button that does nothing when it is pressed."""
    if 'target' not in described:
        return
    if target is None and not button_tile.TARGET_KEYS & set(data):
        raise Refused(f'{where} says {action} but not on what, so a press would do nothing. Give the entity in `target`. For more at once ("everything off"), use a group or a scene '
                      'that is there, or make a script for it first (make_script) and let the button run that.')
    takes = {domain for one in (described['target'] or {}).get('entity') or () for domain in one.get('domain') or ()}
    if target is not None and takes and target.split('.')[0] not in (*takes, 'group'):
        raise Refused(f'{action} does nothing with {target}: it acts on {" or ".join(sorted(takes))}. homeassistant.turn_on, turn_off and toggle take every kind.')


def with_target(press):
    """A press with its entity in `target`, where the app keeps it, also when it was given as Home Assistant writes an action:
    {"data": {"entity_id": ...}} or {"target": {"entity_id": ...}}."""
    if not isinstance(press, dict) or 'action' not in press:
        return press
    out, data = dict(press), press.get('data')
    if isinstance(out.get('target'), dict) and set(out['target']) == {'entity_id'}:
        out['target'] = out['target']['entity_id']
    if isinstance(data, dict) and 'entity_id' in data and 'target' not in out:
        out['target'] = data['entity_id']
        out['data'] = {key: value for key, value in data.items() if key != 'entity_id'}
    if isinstance(out.get('target'), list) and len(out['target']) == 1:
        out['target'] = out['target'][0]
    if isinstance(out.get('target'), list):
        raise Refused('A press acts on one entity. For more at once, use a group or a scene that is there, or make a script for it (make_script) and let the press run that.')
    return out


def fields_of(described):
    """The names of an action's fields, those in its sections included."""
    found = {}
    for key, field in ((described or {}).get('fields') or {}).items():
        if isinstance(field, dict) and isinstance(field.get('fields'), dict) and 'selector' not in field:
            found |= field['fields']
        else:
            found[key] = field
    return found


def press_words(press, pages):
    """One press in words. `pages`: {page id: its title or number}."""
    said = []
    if 'action' in press:
        data = press.get('data')
        said.append(f'runs {press["action"]}' + (f' on {press["target"]}' if press.get('target') else '')
                    + (f' with {short(", ".join(f"{key} {value}" for key, value in data.items()), 160)}' if data else ''))
    if 'local' in press:
        said.append(WORDS.get(press['local'], press['local']))
    if 'page' in press:
        said.append(f'goes to page {pages.get(press["page"], press["page"])}')
    return ', then '.join(said) or WORDS['none']


OPENING = 'This opens something, takes a guard away or stops something.'


def presses_of(tile, entity):
    """{tap, hold}: the presses somebody chose for a document's tile or key, however they are written: as a button's, as an
    action on the tile's own entity, or as its On / off."""
    interaction = tile.get('interaction') or {}
    out = {name: press for name, press in (interaction.get('button') or {}).items() if name in button_tile.PRESSES and isinstance(press, dict)}
    if 'tap' not in out and interaction.get('tap') == 'action' and isinstance(interaction.get('action'), dict):
        out['tap'] = {**interaction['action'], 'target': entity}
    if 'tap' not in out and interaction.get('tap') == 'toggle':
        out['tap'] = {'local': 'toggle'}
    return out


def with_default(tile, entity, known):
    """presses_of, and the tap a script's or a scene's tile has when nobody chose one, where that opens something: it runs it."""
    out = presses_of(tile, entity)
    if entity.startswith(('script.', 'scene.')) and 'tap' not in out and not (tile.get('interaction') or {}).get('tap'):
        run = {'action': f'{entity.split(".")[0]}.turn_on', 'target': entity}
        return {'tap': run, **out} if careful(run, known) else out
    return out


def opens(tile, entity, known):
    """The presses of a tile or key that open something at one touch: names of {tap, hold}."""
    asks = ((tile.get('interaction') or {}).get('button') or {}).get('ask')
    return [name for name, press in with_default(tile, entity, known).items() if careful(press, known, entity) and not (asks and name == 'tap')]


def tile_does(tile, entity, pages, known):
    """What a tap and a hold of a document's tile do, for the ones somebody chose: {tap, hold, asks_first, careful, keys}."""
    chosen = with_default(tile, entity, known)
    out = {name: press_words(press, pages) for name, press in chosen.items()}
    if out and tile['interaction'].get('button', {}).get('ask'):
        out['asks_first'] = True
    keys = {}
    for key in tile.get('children') or ():
        mine = key['content'].get('entityId', '')
        if does := presses_of(key, mine):
            keys[mine] = press_words(does['tap'], pages) + ('. ' + OPENING if opens(key, mine, known) else '')
    if keys:
        out['keys'] = keys
    if any(careful(press, known, entity) for press in chosen.values()):
        out['careful'] = OPENING
    return out
