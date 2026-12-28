"""What a plugin reads by itself on a screen, for its code in the editor's preview (docs/EMULATOR_ARCHITECTURE.md, "What a
plugin is wired to"): the values its ESPHome entities have, and the questions it may ask.

On a screen a plugin gets more than its tiles' messages: its plugin.yaml makes sensors that follow Home Assistant and
switches a person sets, and its code asks this app for its fetches and for commands of Home Assistant. Its module in
the preview names the same entities in its description (`reads`, web/wasm/plugin_wiring.py), and this fills them, with the
values of the screen the editor shows. Nothing here changes anything: a value is read, a question is answered, and a
command that could do something is refused (READS).
"""
import json
import re

import entity_settings

# The name a module takes these values under (web/wasm/build_plugin.py VALUES), beside the plugin's own.
ADDRESS = '{}:in'
TEXT = 1024                 # characters of one value: a warning's whole description
MESSAGE = 3000              # bytes of one message's values: a screen's message is 4 KB with everything around it
ENTITY = re.compile(r'[a-z0-9_]+\.[a-z0-9_]+')
VARIABLE = re.compile(r'\$\{?(\w+)\}?')
# An ESPHome text sensor is a sensor in Home Assistant; every other kind keeps its name.
DOMAINS = {'text_sensor': ('sensor',)}
# The commands of Home Assistant that only read: what a plugin asks in a preview, where nobody touched a screen, is never
# more than this, whatever its manifest lets it do on one. Home Assistant names an action that reads `get_...`, but a
# person names their own (a script "get_up" opens the curtains), so the domains of those are never asked.
READS = re.compile(r'call_service:(?!(?:script|python_script|pyscript|shell_command|rest_command|automation)\.)[a-z0-9_]+\.get_[a-z0-9_]+|history/history_during_period|logbook/get_events|'
                   r'recorder/(statistics_during_period|statistic_during_period|list_statistic_ids)|energy/(get_prefs|info)')


def entity_of(read, variables):
    """Home Assistant's entity a stand-in follows on this screen: its plugin.yaml's, with the person's inputs filled in as
    the screen's build does (Plugins.variables)."""
    wanted = VARIABLE.sub(lambda m: str(variables[m[1]]) if m[1] in variables else m[0], read.get('entity') or '')
    wanted = read.get('default') or '' if '$' in wanted else wanted
    return wanted if ENTITY.fullmatch(wanted) else None


def said(state, attribute=None):
    """What Home Assistant's ESPHome integration tells a screen of a state or an attribute: its text, a yes or no as on
    or off, and nothing for an entity or an attribute that is not there."""
    if not state:
        return None
    if attribute:
        value = (state.get('attributes') or {}).get(attribute)
        if value is None:
            return None
        return ('on' if value else 'off') if isinstance(value, bool) else str(value)[:TEXT]
    return None if state.get('state') is None else str(state['state'])[:TEXT]


def values(manager, screen, reads, variables, example=None):
    """(the values of a module's entities in their order, the entities of Home Assistant they follow). `example`: the
    states of the plugin's own example ({entity: state}), for a tile the editor shows with it: they stand for an entity
    this home has not, under the name the plugin's defaults give it, as its maker wrote them."""
    states = getattr(manager.ha, 'states', None) or {}
    own = entity_settings.found(manager, screen, {read['own']: DOMAINS.get(read['kind'], (read['kind'],)) for read in reads if read.get('own')})
    out, follows = [], set()
    for read in reads:
        entity = own.get(read['own']) if read.get('own') else entity_of(read, variables)
        state = states.get(entity) if entity else None
        if state is None and example and not read.get('own'):
            state = example.get(entity) or example.get(read.get('default'))
        value = said(state, read.get('attribute'))
        # A screen that is away has no word on its own entities: they keep what they start with.
        out.append(None if read.get('own') and value in ('unavailable', 'unknown') else value)
        if entity:
            follows.add(entity)
    return out, follows


def messages(plugin, values):
    """The values as the module takes them (op "plugin"), in as many messages as their texts need."""
    out, size = [], 0
    for index, value in enumerate(values):
        more = len(json.dumps(value, ensure_ascii=False).encode()) + 1
        if not out or size + more > MESSAGE:
            out.append({'op': 'plugin', 'p': ADDRESS.format(plugin), 'm': {'at': index, 'v': []}})
            size = 0
        out[-1]['m']['v'].append(value)
        size += more
    return out
