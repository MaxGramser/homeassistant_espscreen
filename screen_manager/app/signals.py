"""Signals (docs/SIGNALS.md): what a part of Tessera tells Home Assistant's automations, and what they can ask of it.

A *source* is a plugin, or a part of the app such as Zoom. It declares its events (something happened) and its actions
(do something), each with the fields it carries, in one form: a plugin in its manifest, the app in a dict beside the code
that does it (zoom_calls.SIGNALS). Everything else is one road for all of them:

- `tell()` checks an event against its declaration and fires `esp_screens_event`;
- `do()` checks an `esp_screens_action` of an automation, finds the screens it means that can, and hands it to its source;
- the editor builds its wizard and its texts from the same declaration (Source.view), and automations.py lets it save an
  automation of that source.

So a new event or action is a declaration and the code behind it, never another Home Assistant event, check or wizard.
This file knows no plugin and no Zoom; tests/test_signals.py proves it without either.
"""
import logging
import time
from collections import deque

from core import alert_screen_choice, alert_screen_names
from plugin_manifest import RESERVED, declared, value_of

LOG = logging.getLogger('screen_manager')
EVENT, ACTION = 'esp_screens_event', 'esp_screens_action'
# A plugin that says something in a loop floods every automation of the home: this many a source and screen in a minute.
A_MINUTE = 30


def values(fields, data):
    """(the fields' values, the names that are unusable: missing, not of their kind, or unknown)."""
    out, wrong, data = {}, [], data if isinstance(data, dict) else {}
    for field in fields:
        given = data.get(field['id'])
        value = field.get('default') if given is None or given == '' else value_of(field, given)
        if value is None:
            wrong.append(field['id'])
        else:
            out[field['id']] = value
    return out, wrong + [str(key)[:40] for key in data if key not in RESERVED and key not in {field['id'] for field in fields}]


def built_in(source, name, icon, declaration, translations, **more):
    """A part of the app as a source: its declaration's texts are addon.signals.<source>.<key> of every language."""
    keys = set()

    def text(key, where):
        keys.add(key)
        return key
    events, actions = (declared(declaration.get(kind), kind, kind, text) for kind in ('events', 'actions'))
    text('summary', 'summary')
    texts = {key: {language: flat[path] for language, flat in translations.flat.items() if (path := f'addon.signals.{source}.{key}') in flat} for key in keys}
    return Source(source, name, icon, events, actions, texts, summary=texts['summary'], **more)


class Source:
    """One part that has signals. `texts` {key: {language: text}}; `can(screen, action)` whether a screen can do it now;
    `do(action, values, screens)` does it, a coroutine; `there()` whether this home has it at all."""

    def __init__(self, source, name, icon, events, actions, texts, can=None, do=None, there=None, summary=None):
        self.id, self.name, self.icon, self.events, self.actions, self.texts, self.can, self.do, self.there = source, name, icon, events, actions, texts, can, do, there
        self.summary = summary  # {language: text}: what it is, over its automations

    def words(self, key):
        return dict(self.texts.get(key) or {'en': key}) if key else None

    def view(self, screens):
        """For the editor: the declaration with its words, and per action the screens that can do it."""
        def item(one):
            return {**one, 'label': self.words(one['label']), 'hint': self.words(one['hint']), 'fields': [
                {**field, 'label': self.words(field['label']), **({'hint': self.words(field['hint'])} if 'hint' in field else {}),
                 **({'options': [{**option, 'label': self.words(option['label'])} for option in field['options']]} if 'options' in field else {})}
                for field in one['fields']]}
        return {'id': self.id, 'name': self.name if isinstance(self.name, dict) else {'en': self.name}, 'summary': self.summary, 'icon': self.icon,
                'events': [item(event) for event in self.events],
                'actions': [{**item(action), 'on': [screen['id'] for screen in screens if self.can and self.can(screen, action['id'])]} for action in self.actions]}


class Signals:
    """The one register of a home's sources. `built_in` are the app's own; `plugins()` those of the plugins its screens run,
    asked each time, since they come and go."""

    def __init__(self, fire, screens, plugins=lambda: (), clock=time.monotonic):
        self.fire, self.screens, self.plugins, self.clock = fire, screens, plugins, clock
        self.built_in, self.said = {}, {}

    def add(self, source):
        self.built_in[source.id] = source

    def all(self):
        return list({**{source.id: source for source in self.plugins()}, **{one.id: one for one in self.built_in.values() if not one.there or one.there()}}.values())

    def of(self, source):
        return next((one for one in self.all() if one.id == source), None)

    def view(self):
        screens = self.screens()
        return [source.view(screens) for source in self.all()]

    async def tell(self, source, event, data, screen=None):
        """One event of a source, on `screen` (its node) when it happened on one. Returns whether it went out."""
        found = self.of(source)
        declared_ = next((one for one in found.events if one['id'] == event), None) if found else None
        if declared_ is None:
            LOG.warning('Signals: %s has no event %s', str(source)[:40], str(event)[:40])
            return False
        out, wrong = values(declared_['fields'], data)
        if wrong:
            LOG.warning('Signals: %s %s not sent, unusable %s', source, event, ', '.join(wrong))
            return False
        now, said = self.clock(), self.said.setdefault((source, screen), deque())
        while said and said[0] < now - 60:
            said.popleft()
        if len(said) >= A_MINUTE:
            LOG.warning('Signals: %s %s not sent, over %d in a minute', source, event, A_MINUTE)
            return False
        said.append(now)
        LOG.info('Signals: %s %s%s', source, event, f' on {screen}' if screen else '')
        await self.fire(EVENT, {'source': source, 'event': event, **({'screen': screen} if screen else {}), **out})
        return True

    async def do(self, data):
        """One esp_screens_action of an automation. Returns the screens it went to; what could not be done is in the log."""
        data = data if isinstance(data, dict) else {}
        source, action = self.of(data.get('source')), data.get('action')
        found = next((one for one in source.actions if one['id'] == action), None) if source else None
        if found is None:
            LOG.warning('Signals: no action %s of %s', str(action)[:40], str(data.get('source'))[:40])
            return []
        name = f'{source.id} {action}'
        out, wrong = values(found['fields'], data)
        wanted, usable = alert_screen_names(data)
        if not usable or (found['screens'] == 'one' and not wanted):
            wrong.append('screen')
        if wrong:
            LOG.warning('Signals: %s not done, unusable %s', name, ', '.join(wrong))
            return []
        chosen, unknown = alert_screen_choice(self.screens(), wanted) if wanted else (self.screens(), [])
        able = [screen for screen in chosen if source.can and source.can(screen, action)]
        if not able or (found['screens'] == 'one' and len(able) != 1):
            LOG.warning('Signals: %s not done, %d screens that can%s', name, len(able), f', none called {", ".join(unknown)}' if unknown else '')
            return []
        LOG.info('Signals: %s on %s', name, ', '.join(str(screen.get('node') or screen.get('id')) for screen in able))
        await source.do(action, out, able)
        return able
