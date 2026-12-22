"""Signals (screen_manager/app/signals.py, docs/SIGNALS.md): one road for what a plugin or a part of the app tells
automations and does for them. Proven here with a source of the test's own: neither Zoom nor a plugin is needed."""
import sys
import types
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))

import i18n  # noqa: E402
import plugin_manifest as pm  # noqa: E402
import plugins  # noqa: E402
import signals  # noqa: E402
import zoom_calls  # noqa: E402
from tests.test_plugins import ENGLISH, manifest  # noqa: E402

TELLS = [{'id': 'done', 'label': 'done', 'fields': [{'id': 'name', 'kind': 'text', 'label': 'name', 'filter': True}, {'id': 'minutes', 'kind': 'number', 'label': 'minutes'}]}]
DOES = [{'id': 'start', 'label': 'start', 'screens': 'one', 'fields': [
            {'id': 'minutes', 'kind': 'number', 'label': 'minutes'}, {'id': 'loud', 'kind': 'toggle', 'label': 'loud'},
            {'id': 'mode', 'kind': 'choice', 'label': 'mode', 'default': 'soft', 'options': [{'value': 'soft', 'label': 'soft'}, {'value': 'hard', 'label': 'hard'}]}]},
        {'id': 'stop', 'label': 'stop'}]


def declared(raw, kind='actions'):
    return pm.declared(raw, kind, kind, lambda key, where: key)


class Declared(unittest.TestCase):
    def test_what_is_wrong_is_named(self):
        field = {'id': 'x', 'kind': 'text', 'label': 'x'}
        for kind, raw, where in (
                ('events', {}, 'events'), ('events', TELLS * 2, 'events'), ('events', [{'id': 'Done', 'label': 'x'}], 'events[0].id'),
                ('events', [{'id': 'done'}], 'events[0].label'), ('events', [{'id': 'done', 'label': 'x', 'screens': 'one'}], 'events[0].screens'),
                ('events', [{'id': 'a', 'label': 'x', 'fields': [{**field, 'id': 'screen'}]}], 'events[0].fields[0].id'),
                ('events', [{'id': 'a', 'label': 'x', 'fields': [{**field, 'kind': 'number', 'filter': True}]}], 'events[0].fields[0].filter'),
                ('actions', [{'id': 'a', 'label': 'x', 'screens': 'two'}], 'actions[0].screens'),
                ('actions', [{'id': 'a', 'label': 'x', 'fields': [{**field, 'kind': 'choice'}]}], 'actions[0].fields[0].options'),
                ('actions', [{'id': 'a', 'label': 'x', 'fields': [{**field, 'kind': 'number', 'default': 'many'}]}], 'actions[0].fields[0].default'),
                ('actions', [{'id': 'a', 'label': 'x', 'fields': [field, field]}], 'actions[0].fields')):
            with self.assertRaises(pm.ManifestError) as caught:
                declared(raw, kind)
            self.assertIn(where, str(caught.exception))
        self.assertIs(declared(DOES)[0]['fields'][1]['default'], False, 'a toggle nobody mentions is off')

    def test_a_plugin_declares_in_its_manifest(self):
        texts = {**ENGLISH, 'app': {**ENGLISH.get('app', {}), 'done': 'Done', 'minutes': 'Minutes', 'start': 'Start', 'loud': 'Loud', 'mode': 'Mode', 'soft': 'Soft', 'hard': 'Hard', 'stop': 'Stop', 'name': 'Name'}} if 'app' in ENGLISH else ENGLISH
        checked = pm.check(manifest(api='0.35', events=TELLS, actions=DOES), texts)
        self.assertEqual([one['id'] for one in checked['actions']], ['start', 'stop'])
        self.assertIn('hard', checked['text_keys'])
        self.assertEqual(pm.check(manifest(), texts)['events'], [])
        for wrong in ({'api': '0.34'}, {'api': '0.35', 'id': 'doorbell'}, {'api': '0.35', 'id': 'zoom'}):
            with self.assertRaises(pm.ManifestError):
                pm.check(manifest(**{'events': TELLS, **wrong}), texts)

    def test_zoom_has_every_word_in_every_language(self):
        source = signals.built_in('zoom', 'Zoom', 'z', zoom_calls.SIGNALS, i18n.TRANSLATIONS)
        for key, words in source.texts.items():
            for language in ('en', 'nl', 'de', 'ru'):
                self.assertTrue(words.get(language), f'{key} in {language}')


class Carried(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        self.now, self.fired, self.done, self.able = 0, [], [], {'text.a', 'text.b'}
        self.screens = [{'id': f'text.{name}', 'node': f'{name}-screen', 'name': name.upper(), 'area': 'Ground floor'} for name in 'abc']

        async def fire(event, data):
            self.fired.append((event, data))

        async def do(action, values, screens):
            self.done.append((action, values, [screen['id'] for screen in screens]))
        self.signals = signals.Signals(fire, lambda: self.screens, clock=lambda: self.now)
        self.signals.add(signals.Source('kitchen', 'Kitchen', 'k', declared(TELLS, 'events'), declared(DOES), {'done': {'en': 'Done', 'nl': 'Klaar'}},
                                        can=lambda screen, action: screen['id'] in self.able, do=do))

    async def test_an_event_goes_out_as_declared_and_only_so(self):
        self.assertTrue(await self.signals.tell('kitchen', 'done', {'name': ' Soft  eggs', 'minutes': '7'}, 'a-screen'))
        self.assertEqual(self.fired, [('esp_screens_event', {'source': 'kitchen', 'event': 'done', 'screen': 'a-screen', 'name': 'Soft eggs', 'minutes': 7})])
        for source, event, data in (('attic', 'done', {}), ('kitchen', 'burnt', {}), ('kitchen', 'done', {'name': 'x'}), ('kitchen', 'done', None),
                                    ('kitchen', 'done', {'name': 'x', 'minutes': 1, 'token': 'y'}), ('kitchen', 'done', {'name': 'x', 'minutes': 'nan'})):
            self.assertFalse(await self.signals.tell(source, event, data))
        self.assertEqual(len(self.fired), 1)

    async def test_a_loop_does_not_flood_the_home(self):
        for _ in range(signals.A_MINUTE + 5):
            await self.signals.tell('kitchen', 'done', {'name': 'x', 'minutes': 1}, 'a-screen')
        self.assertEqual(len(self.fired), signals.A_MINUTE)
        self.assertTrue(await self.signals.tell('kitchen', 'done', {'name': 'x', 'minutes': 1}, 'b-screen'), 'another screen has its own')
        self.now = 61
        self.assertTrue(await self.signals.tell('kitchen', 'done', {'name': 'x', 'minutes': 1}, 'a-screen'))

    async def test_an_action_reaches_its_source_with_every_field(self):
        await self.signals.do({'source': 'kitchen', 'action': 'start', 'screen': 'A', 'minutes': 5, 'loud': 'on'})
        self.assertEqual(self.done, [('start', {'minutes': 5, 'loud': True, 'mode': 'soft'}, ['text.a'])])
        await self.signals.do({'source': 'kitchen', 'action': 'stop'})
        self.assertEqual(self.done[1], ('stop', {}, ['text.a', 'text.b']), 'without a screen: every one that can')

    async def test_what_is_not_right_does_nothing(self):
        start = {'source': 'kitchen', 'action': 'start', 'screen': 'a', 'minutes': 5}
        for wrong in (None, {}, {**start, 'source': 'attic'}, {**start, 'action': 'burn'}, {**start, 'minutes': ''}, {**start, 'minutes': 'five'}, {**start, 'mode': 'raw'},
                      {**start, 'loud': 'maybe'}, {**start, 'extra': 1}, {**start, 'screen': None}, {**start, 'screen': 'c'}, {**start, 'screen': 'Ground floor'},
                      {**start, 'screen': 'nowhere'}, {**start, 'screen': {'x': 1}}):
            self.assertEqual(await self.signals.do(wrong), [], wrong)
        self.assertEqual(self.done, [])

    async def test_the_editor_gets_the_words_and_the_screens_that_can(self):
        (view,) = self.signals.view()
        self.assertEqual((view['id'], view['name'], view['events'][0]['label']), ('kitchen', {'en': 'Kitchen'}, {'en': 'Done', 'nl': 'Klaar'}))
        self.assertEqual(view['actions'][0]['on'], ['text.a', 'text.b'])
        self.assertEqual(view['actions'][0]['fields'][2]['options'][0], {'value': 'soft', 'label': {'en': 'soft'}})
        self.signals.add(signals.Source('away', 'Away', 'a', [], [], {}, there=lambda: False))
        self.assertEqual([one['id'] for one in self.signals.view()], ['kitchen'])


class APlugin(unittest.IsolatedAsyncioTestCase):
    async def test_a_plugin_on_a_screen_is_a_source(self):
        told, sent = [], []
        entry = types.SimpleNamespace(id='timer', version='1.2.0', manifest={'icon': 'clock-outline', 'events': declared(TELLS, 'events'), 'actions': declared(DOES)}, texts={'name': {'en': 'Timer'}})
        old = types.SimpleNamespace(id='timer', version='1.0.0', manifest={'icon': 'clock-outline', 'events': [], 'actions': declared(DOES[1:])}, texts={})
        records = {'text.a': [{'id': 'timer', 'v': entry}], 'text.b': [{'id': 'timer', 'v': old}], 'text.c': [{'id': 'timer', 'v': entry, 'state': 'failed'}]}
        service = plugins.Plugins.__new__(plugins.Plugins)
        service.store = types.SimpleNamespace(everywhere=lambda: records, get=lambda inbox, plugin: next((r for r in records.get(inbox, ()) if r['id'] == plugin), None))
        service.entry_for, service.blocked_record = lambda record: record['v'], lambda record: False
        service.running = lambda: {'text.a': [{'id': 'timer'}], 'text.b': [{'id': 'timer'}]}
        service.known = lambda plugin, inbox=None: records[inbox][0]['v']
        screens = [{'id': f'text.{name}', 'node': name} for name in 'abc']

        async def send(inbox, message, action, request):
            sent.append((inbox, message, action, request))
            return True

        async def fire(event, data):
            told.append((event, data))
        service.manager = types.SimpleNamespace(transport=lambda inbox, screen: 'way', page_scope=lambda inbox: {'session': 's'}, send_auxiliary=send, screen=lambda inbox: next(s for s in screens if s['id'] == inbox))
        service.manager.signals = signals.Signals(fire, lambda: screens, service.signal_sources)
        (view,) = service.manager.signals.view()
        self.assertEqual([one['on'] for one in view['actions']], [['text.a'], ['text.a', 'text.b']], 'the older version has no start, and a failed build nothing')
        await service.manager.signals.do({'source': 'timer', 'action': 'start', 'screen': 'a', 'minutes': 5})
        self.assertEqual(sent, [('text.a', {'v': 2, 'op': 'plugin', 'p': 'timer', 'm': {'action': 'start', 'data': {'minutes': 5, 'loud': False, 'mode': 'soft'}}}, 'way', {'session': 's'})])
        await service.answer({'inbox': 'text.a', 'plugin': 'timer', 'body': '{"re": 4, "event": "done", "data": {"name": "Eggs", "minutes": 5}}'})
        self.assertEqual(told, [('esp_screens_event', {'source': 'timer', 'event': 'done', 'screen': 'a', 'name': 'Eggs', 'minutes': 5})])
        self.assertEqual(len(sent), 1, 'an event has no answer')


if __name__ == '__main__':
    unittest.main()
