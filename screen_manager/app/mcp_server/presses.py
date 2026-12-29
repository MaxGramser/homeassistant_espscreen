"""What a key on the glass does, in words (docs/MCP.md, "What a button does"): an action an AI puts on a screen is one somebody
presses later, a lock or a garage door included. So every answer that places one names the action and the entity it acts on,
and an action or an entity Home Assistant does not have is refused before it is on the glass."""
import button as button_tile
import ha_catalogue
from core import short
from mcp_server.tool import Refused, unknown

# What lets somebody into the home or leaves it unguarded: said apart, with the advice to ask a second tap.
OPENS = {'lock.unlock', 'lock.open', 'alarm_control_panel.alarm_disarm', 'valve.open_valve'}
GATES = {'garage', 'gate', 'door'}
COVERS = {'cover.open_cover', 'cover.toggle', 'cover.set_cover_position'}
WORDS = {'back': 'goes back to the page before', 'home': 'goes to the first page', 'standby': 'puts the screen in standby',
         'settings': 'opens the settings of the screen', 'card': 'opens the card of the tile', 'toggle': 'switches the entity of the tile',
         'none': 'does nothing'}


def careful(action, target, states):
    """Whether this action on this entity opens something or takes a guard away."""
    kind = ((states.get(target) or {}).get('attributes') or {}).get('device_class')
    if action in COVERS or action == 'homeassistant.toggle':
        return kind in GATES or str(target).startswith('lock.')
    return action in OPENS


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


def tile_does(tile, entity, pages, states):
    """What a tap and a hold of a document's tile do, for the ones somebody chose: {tap, hold, asks_first, careful}."""
    out, sharp = {}, False
    interaction = tile.get('interaction') or {}
    chosen = interaction.get('button') or {}
    for name in button_tile.PRESSES:
        if isinstance(chosen.get(name), dict):
            out[name] = press_words(chosen[name], pages)
            sharp = sharp or careful(chosen[name].get('action'), chosen[name].get('target'), states)
    if 'tap' not in out and interaction.get('tap') == 'action' and isinstance(interaction.get('action'), dict):
        action = interaction['action']
        out['tap'] = press_words({**action, 'target': entity}, pages)
        sharp = sharp or careful(action.get('action'), entity, states)
    if out and chosen.get('ask'):
        out['asks_first'] = True
    if sharp:
        out['careful'] = 'This opens something or takes a guard away.' + ('' if chosen.get('ask') else
                                                                          ' Set "ask": true in `button` for a second tap first.')
    return out
