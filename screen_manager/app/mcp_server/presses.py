"""What a key on the glass does, in words (docs/MCP.md, "What a button does"): an action an AI puts on a screen is one somebody
presses later, a lock or a garage door included. So every answer that places one names the action and the entity it acts on,
and an action or an entity Home Assistant does not have is refused before it is on the glass."""
import button as button_tile
import ha_catalogue
from core import short
from mcp_server.tool import Refused, unknown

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


def careful(press, states, entity=None):
    """Whether a press opens something, takes a guard away or stops something. `entity`: the tile's own, which an action
    without a target acts on."""
    action = press.get('action')
    if press.get('local') == 'toggle' and entity:   # the tile's own On / off
        return careful({'action': f'{entity.split(".")[0]}.toggle'}, states, entity)
    if not isinstance(action, str):
        return False
    if action in COVERS or action in GENERIC:
        target = press.get('target') or entity
        return target is None or target.startswith(GUARDS) or ((states.get(target) or {}).get('attributes') or {}).get('device_class') in GATES
    return action in OPENS or action.split('.')[0] in RUNS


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
    if name not in (services.get(domain) or {}):
        raise unknown('action', action, [f'{domain}.{one}' for one in services.get(domain) or {}] or [f'{one}.*' for one in services])
    described = services[domain][name]
    if ha_catalogue.answers_only(described):
        raise Refused(f'{action} only answers a question; a key has nowhere to show the answer.')
    fields = fields_of(described)
    wrong = [key for key in data or {} if fields and key not in fields and key not in button_tile.TARGET_KEYS]
    if wrong:
        raise unknown('field', wrong[0], fields, f' in {action}')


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
        raise Refused('A press acts on one entity. For more at once, use a group, a scene or a script of Home Assistant.')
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


def opens(tile, entity, states):
    """The presses of a tile or key that open something at one touch: names of {tap, hold}."""
    asks = ((tile.get('interaction') or {}).get('button') or {}).get('ask')
    return [name for name, press in presses_of(tile, entity).items() if careful(press, states, entity) and not (asks and name == 'tap')]


def tile_does(tile, entity, pages, states):
    """What a tap and a hold of a document's tile do, for the ones somebody chose: {tap, hold, asks_first, careful, keys}."""
    chosen = presses_of(tile, entity)
    out = {name: press_words(press, pages) for name, press in chosen.items()}
    if out and tile['interaction'].get('button', {}).get('ask'):
        out['asks_first'] = True
    keys = {}
    for key in tile.get('children') or ():
        mine = key['content'].get('entityId', '')
        if does := presses_of(key, mine):
            keys[mine] = press_words(does['tap'], pages) + ('. ' + OPENING if opens(key, mine, states) else '')
    if keys:
        out['keys'] = keys
    if any(careful(press, states, entity) for press in chosen.values()):
        out['careful'] = OPENING
    return out
