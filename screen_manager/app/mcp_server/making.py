"""What an assistant makes in Home Assistant so that a screen can do it (docs/MCP.md, "Made in Home Assistant"): a script for a button that
does more than one thing, and an automation that shows an alert by itself. They are ordinary scripts and automations, under
Home Assistant's own Settings, called "Tessera: <name>". The way in is that of Home Assistant's editor (home_assistant/actions.py).

Two rules. Nothing is saved before the person has heard what goes in: without `confirm` a tool only tells it. And only what
Tessera made is changed or removed: a script says so in its description, an automation by its id (automations.py)."""
import asyncio
import re
import unicodedata

import automations
import core
import ha_catalogue
from aiohttp import ClientError
from mcp_server.alerts import SEND
from button import TARGET_KEYS
from mcp_server.presses import OPENING, check_action, opening, opens as opens_at_once, sharp
from mcp_server.tool import Answer, Refused, Tool, checked_object, flag, line, number, several, text, thing, unknown
import tile_icons
from mcp_server.within import scripts_in, step_of

MARK = 'Made with Tessera for a button on a screen. Take this line away and Tessera leaves the script alone.'
MOST_STEPS = 30
SOON = 10   # seconds Home Assistant may take to have a new script among its entities
# On these hangs the fridge as well as the lamp: each is named, never "all" of them or a room of them.
BROAD = ('switch', 'homeassistant', 'input_boolean', 'group')
ROOM = 'room:'
CONFIRM = flag('true: the person heard what goes in, and said yes.')
STEP = thing('A step: an action, or a wait.', (), action=text('An action of Home Assistant, such as light.turn_off.'),
             target=several('What it acts on: entity ids, "all" (every light for light.turn_off), or "room:<room>".', text('One.')), data=thing('Its other fields.'),
             wait=number('Instead of an action: seconds to wait.', 1, 86400), only_if=thing('Only when an entity has this state.', ('entity', 'state'), entity=text('It.'), state=text('Such as on.')))
WHEN = thing('One thing that sets it off: an entity, or a time.', (), entity=text('The entity.'), to=text('The state it goes to, such as on, off, home.'), above=text('A number it rises above.'),
             below=text('A number it drops below.'), minutes=number('How long it must stay so.', 1, 1440), time=text('A time of the day, 07:30.'))


class Making:
    def __init__(self, home, alerts):
        self.home, self.ha, self.alerts = home, home.ha, alerts

    def tools(self):
        return [
            Tool('list_made', 'What Tessera made', 'The scripts and the alert automations Tessera made in Home Assistant, with their steps and where they are on the screens.', self.listed, reads=True),
            Tool('make_script', 'Make a script for a button', 'For a button that does something special, more than one action or on several things ("everything off", "film evening"): make the script in Home Assistant first, '
                 'then put a screen.button in front of it (add_tiles). First look for a group, a scene or a script that does it already (find_entities). Without `confirm` nothing is made and '
                 'you get what it would do: tell that to the person in plain words, and call again with confirm: true after a yes. "Everything off" is lights, televisions and music; a socket only when the person named it.',
                 self.script, {'name': text('What it is called, such as "All off".'), 'steps': several('What it does, in order.', STEP), 'icon': text('An icon (find_icons).'),
                               'script': text('To change one Tessera made: its entity id. What you leave out stays.'), 'confirm': CONFIRM}),
            Tool('make_alert', 'Make an alert that comes by itself', 'An automation in Home Assistant that shows an alert on the screens when something happens: the laundry is done, the garage is open for ten minutes. '
                 'Without `confirm` nothing is made and you get what it would do: tell the person, and call again with confirm: true after a yes. Any other automation belongs to Home Assistant itself.',
                 self.alert, {'name': text('What it is called, such as "Laundry done".'), 'when': several('What sets it off; any one of them does.', WHEN),
                              'only_if': several('Only when these are so.', thing('', ('entity', 'state'), entity=text('It.'), state=text('Its state.'))),
                              'alert': thing('The alert, with the arguments of send_alert.', ('title',), title=text('The title.')), 'automation': text('To change one Tessera made: its id (list_made). What you leave out stays.'),
                              'confirm': CONFIRM}),
            Tool('remove_made', 'Remove what Tessera made', 'Remove a script or an alert automation Tessera made from Home Assistant. This cannot be undone, and something else in Home Assistant may use it too: ask the person first.',
                 self.remove, {'made': text('The entity id of the script, or the id of the automation (list_made).'), 'confirm': CONFIRM}, ('made',), destroys=True),
        ]

    # ----- What there is

    async def listed(self):
        mine = [entity for entity, state in self.ha.states.items() if entity.startswith('script.')
                and str(((state or {}).get('attributes') or {}).get('friendly_name') or '').startswith(automations.TITLE)]
        configs = await self.ha.script_configs(mine)
        scripts = [{'script': entity, 'name': bare(config.get('alias')), **shown(config), 'on': self.home.places_of(entity)}
                   for entity in mine if is_ours(config := configs[entity])]
        found = automations.listed(self.ha.states, 'alert', {})
        configs = await asyncio.gather(*(self.ha.automation_config(one['id']) for one in found))
        alerts = [{'automation': one['id'], 'entity': one['entity'], 'name': bare(one['name']), 'enabled': one['on'],
                   **({'when': config.get('triggers'), 'only_if': config.get('conditions'), 'alert': event_data(config)} if config else {})}
                  for one, config in zip(found, configs) if one['kind'] == 'alert']
        return Answer(f'{len(scripts)} script{"" if len(scripts) == 1 else "s"} and {len(alerts)} alert automation{"" if len(alerts) == 1 else "s"}.', {'scripts': scripts, 'alerts': alerts})

    # ----- A script

    async def script(self, name=None, steps=None, icon=None, script=None, confirm=False):
        async with self.home.turn:   # one at a time, or two new ones could take the same id
            return await self.scripted(name, steps, icon, script, confirm)

    async def scripted(self, name, steps, icon, script, confirm):
        key, old = await self.ours(script) if script else (None, {})
        if not script and not (name and steps):
            raise Refused('A new script needs a name and steps.')
        named = bare(name) if name else bare(old.get('alias'))
        if not named:
            raise Refused('Give the script a name.')
        if steps is not None and not 0 < len(steps) <= MOST_STEPS:
            raise Refused(f'A script has from 1 to {MOST_STEPS} steps here.')
        made = [self.step(step, f'Step {n + 1}') for n, step in enumerate(steps)] if steps is not None else None
        config = {**old, 'alias': automations.TITLE + named[:80], 'description': old.get('description') or MARK, 'mode': old.get('mode', 'restart'), 'sequence': [one for one, _ in made] if made else old.get('sequence')}
        if icon:
            config['icon'] = 'mdi:' + self.icon(icon)
        key = key or await self.free(named)
        entity = script or 'script.' + key
        opens = await self.home.knowing(lambda known: sharp(entity, known, set()), {entity: config})
        if opens and (there := await self.unasked(entity, config, old or {'sequence': []})):
            raise Refused(f'With these steps the script would open something, and the button on {" and ".join(there)} runs it at one touch, without a question. Take that button away first, '
                          'change the script, and put the button back: it then asks "are you sure".')
        data = {'name': named, 'does': [said for _, said in made] if made else shown(config)['steps'], **({'careful': OPENING + ' Its button asks "are you sure" first.'} if opens else {}),
                **({'replaces': shown(old), 'say': 'These steps take the place of the ones in `replaces`, which somebody may have changed in Home Assistant since: say what goes.'}
                   if made and old and shown(old)['steps'] != shown(config)['steps'] else {})}
        if not confirm:
            return Answer('Nothing is made yet. Tell the person in plain words what it does, and after a yes call again with confirm: true.', data)
        if reason := await self.sent(self.ha.write_config('script', key, config)):
            raise Refused(f'Home Assistant refused this script: {line(reason, 200)}')
        there = await self.arrives(entity)
        return Answer(f'{"Changed" if script else "Made"} the script in Home Assistant, under Settings, Automations & scenes, Scripts.' + ('' if there else ' It is not among the entities yet; wait a moment before you use it.')
                      + ('' if script else ' Now put a screen.button in front of it, with a clear name and icon.'),
                      {'script': entity, **data, 'button': {'tap': {'action': 'script.turn_on', 'target': entity}}, 'undo': 'undo takes back a layout, not this script: remove_made does that.'})

    async def alerts_made(self):
        """The alerts Tessera made: [(what to call it, its config, or None for one that cannot be read)]."""
        found = [one for one in automations.listed(self.ha.states, 'alert', {}) if one['kind'] == 'alert']
        return [(f'the alert "{bare(one["name"])}"', config) for one, config in zip(found, await asyncio.gather(*(self.ha.automation_config(one['id']) for one in found)))]

    async def unasked(self, script, config, old):
        """Where a button opens something at one touch once this script has this config, and did not with the `old` one, also through another
        script."""
        alerts = [(name, event) for name, saved in await self.alerts_made() if isinstance(event := event_data(saved), dict)]

        def sharp_ones(known):
            out = {}
            for screen in self.home.screens():
                layout = (self.home.manager.store.get(self.home.inbox(screen)) or {}).get('layout') or {}
                for n, page in enumerate(layout.get('pages') or ()):
                    for tile in (one for tile in page['tiles'] for one in (tile, *(tile.get('children') or ()))):
                        if opens_at_once(tile, tile['content'].get('entityId', ''), known):
                            out[tile['id'], screen['id']] = f'page {n + 1} of {self.home.name(screen)}'
            for name, event in alerts:
                for one in ('', 'button2_'):
                    step = step_of({key: event[one + key] for key in ('action', 'data') if event.get(one + key)})
                    if step and opening(*step, known, set()):
                        out[name, one] = name
            return out
        now, then = await self.home.knowing(sharp_ones, {script: old}), await self.home.knowing(sharp_ones, {script: config})
        return list(dict.fromkeys(where for tile, where in then.items() if tile not in now))

    async def sent(self, saving):
        """What Home Assistant answers to a save. Without an answer it may have been saved all the same, so another try could make a second one."""
        try:
            return await saving
        except (ClientError, ConnectionError, TimeoutError):
            raise Refused('Home Assistant did not answer, so it may have been saved or not. Look with list_made before you try again.') from None

    def step(self, step, where):
        """(a step as Home Assistant writes it, what it does in words)."""
        if extra := set(step) - {'action', 'target', 'data', 'wait', 'only_if'}:
            raise unknown('part of a step', sorted(extra)[0], ('action', 'target', 'data', 'wait', 'only_if'))
        if ('action' in step) == ('wait' in step):
            raise Refused(f'{where} needs an action or a wait, one of the two.')
        if 'wait' in step:
            made, said = {'delay': {'seconds': step['wait']}}, f'waits {step["wait"]} seconds'
        else:
            made, said = self.action(step, where)
        if given := step.get('only_if'):
            entity = self.home.entity(given['entity'])
            made = {'if': [{'condition': 'state', 'entity_id': entity, 'state': self.state(entity, given['state'])}], 'then': [made]}
            said = f'only when {entity} is {given["state"]}: {said}'
        return made, said

    def action(self, step, where):
        action, data = step['action'], dict(step.get('data') or {})
        targets = [one.strip() for one in step.get('target') or ()]
        if 'entity_id' in data and not targets:
            given = data.pop('entity_id')
            targets = [given] if isinstance(given, str) else list(given)
        if wrong := sorted(TARGET_KEYS & set(data)):
            raise Refused(f'{where}: what it acts on goes in `target`, not in `data` ({wrong[0]}): entity ids, "all", or "room:<room>".')
        for one in targets or [None]:
            wide = one == 'all' or (one or '').startswith(ROOM)
            check_action(self.ha, action, {**data, **({'entity_id': one} if wide else {})}, None if wide else one, where)
        domain = action.split('.')[0]
        wide = [one for one in targets if one == 'all' or one.startswith(ROOM)]
        if wide and domain in BROAD:
            raise Refused(f'{where}: {action} on {wide[0]} may turn off a fridge or a router as well. Name the entities one by one, the ones the person means.')
        if 'all' in targets and len(targets) > 1:
            raise Refused(f'{where}: "all" is every one there is; leave the others out.')
        rooms = [self.room(one[len(ROOM):]) for one in targets if one.startswith(ROOM)]
        named = [one for one in targets if not one.startswith(ROOM)]
        target = {**({'entity_id': 'all' if named == ['all'] else named} if named else {}), **({'area_id': [room['id'] for room in rooms]} if rooms else {})}
        said = action + (f' on {", ".join(named)}' if named and named != ['all'] else '')
        if wide:
            reached = [one['id'] for one in self.home.facts()['entities'] if one['id'].split('.')[0] == domain and (named == ['all'] or one['area'] in target.get('area_id', ()))]
            cannot = self.cannot(action, reached)
            reached = [one for one in reached if one not in cannot]
            said += (' on every one there is' if named == ['all'] else f'{" and" if named else " on"} what is in {", ".join(room["name"] for room in rooms)}') + f', now {len(reached)}: {", ".join(reached[:25])}{", ..." if len(reached) > 25 else ""}'
        else:
            cannot = self.cannot(action, named)
        if cannot:
            said += f' (not on {", ".join(cannot[:10])}{", ..." if len(cannot) > 10 else ""}: as it is now, Home Assistant cannot do this with it)'
        # One device that is away or does not know the action holds up nothing: the steps after it are done as well.
        return {'action': action, **({'target': target} if target else {}), **({'data': data} if data else {}), 'continue_on_error': True}, said + (f' with {line(data, 160)}' if data else '')

    def cannot(self, action, entities):
        """The entities an action does nothing with as they are now: a player that cannot be turned off."""
        domain, name = action.split('.', 1)
        described = ((getattr(self.ha, 'services', None) or {}).get(domain) or {}).get(name) or {}
        if 'target' not in described:
            return []
        platforms = {one['entity_id']: one.get('platform') for one in self.ha.registry}
        return [one for one in entities if one in self.ha.states and not one.startswith('group.')
                and not ha_catalogue.target_matches(described['target'], one, self.ha.states[one].get('attributes') or {}, platforms.get(one))]

    def room(self, name):
        areas = self.home.facts()['areas']
        found = next((area for area in areas if core.loose(name) in (core.loose(area['name']), core.loose(area['id']))), None)
        if not found:
            raise unknown('room', name, [area['name'] for area in areas])
        return found

    async def free(self, name):
        """An id of its own for a new script: tessera_all_off."""
        base = f'tessera_{slug(name) or "script"}'[:50].rstrip('_')
        taken = {one.get('unique_id') for one in self.ha.registry if one.get('platform') == 'script'} | {entity.split('.', 1)[1] for entity in self.ha.states if entity.startswith('script.')}
        # A button of a script that is gone would run the new one: an id a screen or an alert still names is not free either.
        named = scripts_in([record.get('layout') for screen in self.home.screens() if (record := self.home.manager.store.get(self.home.inbox(screen)))])
        taken |= {script.split('.', 1)[1] for script in named | scripts_in([config for _, config in await self.alerts_made() if config])}
        for n in range(1, 1000):
            key = base if n == 1 else f'{base}_{n}'
            # Its file is asked too: one that was just saved is no entity yet.
            if key not in taken and await self.ha.saved_config('script', key) is None:
                return key
        raise Refused('There are too many scripts of this name. Give it another.')

    async def ours(self, script):
        """(the key, the config) of a script Tessera made, or Refused."""
        script = self.home.entity(script)
        if not script.startswith('script.'):
            raise Refused(f'{script} is no script.')
        config = (await self.ha.script_configs([script]))[script]
        if not is_ours(config):
            raise Refused(f'Tessera did not make {script}, so it leaves it alone. Change it in Home Assistant itself, or make one beside it.')
        key = next((one.get('unique_id') for one in self.ha.registry if one['entity_id'] == script), None) or script.split('.', 1)[1]
        return key, config

    async def arrives(self, entity):
        """Whether Home Assistant has the new script among its entities, which takes it a moment."""
        for _ in range(SOON * 5):
            if entity in self.ha.states:
                return True
            await asyncio.sleep(.2)
        return False

    # ----- An alert that comes by itself

    async def alert(self, name=None, when=None, only_if=None, alert=None, automation=None, confirm=False):
        old = {}
        if automation:
            if automations.kind_of(automation) != 'alert':
                raise Refused('Tessera did not make that automation, so it leaves it alone (list_made shows those it made).')
            old = await self.ha.automation_config(automation)
            if old is None:
                raise Refused('That automation is not in Home Assistant any more (list_made shows what is).')
            self.plain(old)
        elif not (name and when and alert):
            raise Refused('A new one needs a name, when it comes and the alert.')
        does = {}
        config = {'alias': name or old.get('alias'), 'description': old.get('description') or 'Made with Tessera: an alert on the screens.', 'triggers': old.get('triggers'),
                  'conditions': old.get('conditions') or [], 'actions': old.get('actions')}
        if when is not None:
            config['triggers'] = [self.trigger(one) for one in when]
        if only_if is not None:
            config['conditions'] = [{'condition': 'state', 'entity_id': (entity := self.home.entity(one['entity'])), 'state': self.state(entity, one['state'])} for one in only_if]
        if alert is not None:
            data, does = await self.alerts.card(**checked_object(alert, SEND, ('title',), 'alert'))
            config['actions'] = [{'event': 'esp_screens_show_alert', 'event_data': {key: value for key, value in data.items() if value not in ('', None)}}]
        try:
            config = automations.checked('alert', config)
        except ValueError as error:
            raise Refused(f'This automation cannot be saved: something is wrong with its {error}.') from None
        data = {'name': bare(config['alias']), 'when': [words(one) for one in config['triggers']], **({'only_if': [words(one) for one in config['conditions']]} if config['conditions'] else {}),
                'alert': event_data(config), **({'does': does} if does else {}),
                **({'replaces': {name: old.get(key) for name, key, given in (('when', 'triggers', when), ('only_if', 'conditions', only_if), ('alert', 'actions', alert)) if given is not None}} if old else {})}
        if not confirm:
            return Answer('Nothing is made yet. Tell the person in plain words when it comes and what it shows, and after a yes call again with confirm: true. send_alert shows them once how it looks.', data)
        key = automation or automations.new_id('alert')
        try:
            await self.sent(self.ha.save_automation(key, config))
        except ValueError as error:
            raise Refused(line(error, 240)) from None
        return Answer(f'{"Changed" if automation else "Made"} the automation in Home Assistant, under Settings, Automations & scenes. Events in Tessera shows it too.', {'automation': key, **data})

    def plain(self, old):
        """Refused for an automation somebody made more of in Home Assistant: this server would lose what they added."""
        more = sorted(set(old) - {'id', 'alias', 'description', 'triggers', 'conditions', 'actions', 'mode'})
        actions = old.get('actions')
        if more or old.get('mode', 'single') != 'single' or not isinstance(actions, list) or len(actions) != 1 or not automations.fires('alert', actions[0]):
            raise Refused('Somebody added to this automation in Home Assistant, and that would be lost here. Tell the person to change it there, under Settings, Automations & scenes.')

    def trigger(self, given):
        if extra := set(given) - set(WHEN['properties']):
            raise unknown('part of when', sorted(extra)[0], WHEN['properties'])
        if 'time' in given:
            if set(given) != {'time'} or not re.fullmatch(r'([01]?\d|2[0-3]):[0-5]\d', given['time']):
                raise Refused('A time is written as 07:30, and stands alone.')
            return {'trigger': 'time', 'at': given['time'].zfill(5) + ':00'}
        if not given.get('entity'):
            raise Refused('Give the entity that sets it off, or a time.')
        entity = self.home.entity(given['entity'])
        stays = {'for': {'minutes': given['minutes']}} if 'minutes' in given else {}
        if 'above' in given or 'below' in given:
            if 'to' in given:
                raise Refused('Give a state in `to` or a number in `above` or `below`, not both.')
            try:
                ends = {key: float(given[key]) for key in ('above', 'below') if key in given}
            except ValueError:
                raise Refused('`above` and `below` are numbers.') from None
            if number_of(self.ha.states[entity]) is None:
                raise Refused(f'{entity} has no number as its state now, so above and below do not work. Give a state in `to`.')
            return {'trigger': 'numeric_state', 'entity_id': entity, **ends, **stays}
        if entity.split('.')[0] in ('event', 'button', 'input_button', 'scene'):
            if 'to' in given or stays:
                raise Refused(f'{entity} is something that happens, not something that stays: name only the entity.')
            # From unknown is the very first press.
            return {'trigger': 'state', 'entity_id': entity, 'not_from': ['unavailable'], 'not_to': ['unavailable', 'unknown']}
        if 'to' not in given:
            raise Refused(f'Give the state {entity} goes to in `to` (it is {line(self.ha.states[entity].get("state"), 40)} now), or `above` or `below`.')
        # From nowhere is no news: a device that comes back says its state again.
        return {'trigger': 'state', 'entity_id': entity, 'not_from': ['unavailable', 'unknown'], 'to': self.state(entity, given['to']), **stays}

    def state(self, entity, state):
        """A state this entity can have, as far as Home Assistant says which: an automation on "open" of a door sensor that says "on" would never come."""
        domain, now = entity.split('.')[0], self.ha.states.get(entity) or {}
        can = ('on', 'off') if domain in ('binary_sensor', 'switch', 'light', 'input_boolean', 'fan', 'script', 'automation', 'siren', 'remote') else (now.get('attributes') or {}).get('options')
        can = ('open', 'closed', 'opening', 'closing') if domain == 'cover' else ('locked', 'unlocked', 'locking', 'unlocking', 'jammed', 'open') if domain == 'lock' else can
        if can and state not in can:
            raise unknown('state', state, can, f' of {entity}')
        return state

    # ----- Away with it

    async def remove(self, made, confirm=False):
        async with self.home.turn:   # no screen gets a button for it in the meantime
            return await (self.no_alert if automations.kind_of(made) == 'alert' else self.no_script)(made, confirm)

    async def no_alert(self, made, confirm):
        if made not in {one['id'] for one in automations.listed(self.ha.states, 'alert', {})} and await self.ha.automation_config(made) is None:
            raise Refused('That automation is not in Home Assistant (list_made shows what is).')
        if not confirm:
            raise Refused('This takes the automation out of Home Assistant for good. Ask the person, then call again with confirm: true.')
        await self.ha.delete_automation(made)
        return Answer('Removed the automation from Home Assistant.', {'automation': made})

    async def no_script(self, made, confirm):
        key, config = await self.ours(made)
        entity = self.home.entity(made)
        if there := [*self.home.places_of(entity), *await self.alerts_with({entity, 'script.' + key})]:
            raise Refused(f'It is still on {" and ".join(there)}: take its button away first, or that does nothing any more.')
        if not confirm:
            raise Refused('This takes the script out of Home Assistant for good. Ask the person, then call again with confirm: true.')
        await self.ha.delete_config('script', key)
        return Answer('Removed the script from Home Assistant.', {'script': made, 'name': bare(config.get('alias'))})

    async def alerts_with(self, scripts):
        """The alerts Tessera made with a button for one of these scripts."""
        return [name for name, config in await self.alerts_made() if scripts & scripts_in(config or {})]

    def icon(self, icon):
        name = icon.removeprefix('mdi:')
        if name not in tile_icons.GLYPHS:
            raise unknown('icon', name, tile_icons.ICONS)
        return name


def bare(name):
    """A name without "Tessera: " in front."""
    name = str(name or '').strip()
    return name[len(automations.TITLE):].strip() if name.lower().startswith(automations.TITLE.lower()) else name


def slug(name):
    """A name in the letters of an id: Één knop -> een_knop."""
    plain = unicodedata.normalize('NFKD', name).encode('ascii', 'ignore').decode().lower()
    return re.sub(r'[^a-z0-9]+', '_', plain).strip('_')


def is_ours(config):
    return isinstance(config, dict) and MARK in str(config.get('description') or '')


def number_of(state):
    try:
        return float((state or {}).get('state'))
    except (TypeError, ValueError):
        return None


def event_data(config):
    return next((one.get('event_data') for one in (config or {}).get('actions') or () if isinstance(one, dict)), {}) or {}


def back(step):
    """A step as make_script takes it, or None for one somebody wrote in Home Assistant that this server has no words for."""
    if not isinstance(step, dict):
        return None
    if set(step) == {'delay'} and isinstance(step['delay'], dict) and set(step['delay']) == {'seconds'}:
        return {'wait': step['delay']['seconds']}
    if set(step) == {'if', 'then'} and len(step['if']) == len(step['then']) == 1:
        asks, inner = step['if'][0], back(step['then'][0])
        if inner and 'only_if' not in inner and isinstance(asks, dict) and set(asks) == {'condition', 'entity_id', 'state'} and asks['condition'] == 'state':
            return {'only_if': {'entity': asks['entity_id'], 'state': asks['state']}, **inner}
        return None
    if 'action' not in step or set(step) - {'action', 'target', 'data', 'continue_on_error'} or set(step.get('target') or ()) - {'entity_id', 'area_id'}:
        return None
    target = step.get('target') or {}
    listing = lambda value: [value] if isinstance(value, str) else list(value or ())
    targets = [*listing(target.get('entity_id')), *(ROOM + room for room in listing(target.get('area_id')))]
    return {'action': step['action'], **({'target': targets} if targets else {}), **({'data': step['data']} if step.get('data') else {})}


def readable(config):
    return all(back(step) for step in config.get('sequence') or ())


def shown(config):
    """The steps of a script for an answer; one written by hand as Home Assistant has it."""
    steps = [back(step) or {'home_assistant': step} for step in config.get('sequence') or ()]
    return {'steps': steps, **({'by_hand': True} if not readable(config) else {})}


def words(part):
    """A trigger or a condition in a few words."""
    if part.get('trigger') == 'time':
        return f'at {str(part.get("at"))[:5]}'
    entity = part.get('entity_id')
    if not isinstance(entity, str):
        return line(part, 200)
    stays = (part.get('for') or {}).get('minutes') if isinstance(part.get('for'), dict) else None
    ends = [f'{key} {part[key]:g}' for key in ('above', 'below') if isinstance(part.get(key), (int, float))]
    state = part.get('to', part.get('state'))
    return entity + (f' is {" and ".join(ends)}' if ends else f' is {state}' if state is not None else ' happens') + (f' for {stays} minutes' if stays else '')
