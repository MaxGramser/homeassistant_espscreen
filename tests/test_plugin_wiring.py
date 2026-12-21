"""What a plugin's code in the editor's preview is wired to (docs/EMULATOR_ARCHITECTURE.md, "What a plugin is wired to"):
its plugin.yaml and its to_code read without running them (web/wasm/plugin_wiring.py), the values of a screen for the
entities they name (screen_manager/app/plugin_reads.py), and the questions its code may ask from there."""
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager' / 'app'), str(ROOT / 'web' / 'wasm'), str(ROOT / 'tests')]

import entity_settings  # noqa: E402
import plugin_examples  # noqa: E402
import plugin_reads  # noqa: E402
import plugin_wiring  # noqa: E402
from plugin_wiring import Ref, Unread  # noqa: E402
from test_plugin_module import ABI, Finding, module  # noqa: E402

PROBE = ROOT / 'tests' / 'fixtures' / 'plugins' / 'preview_probe'
HEAD = '''
import esphome.codegen as cg
from esphome.components import smart_display
from esphome.const import CONF_ID
CONF_MESSAGE = "message"
async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await smart_display.register_plugin(var, __file__)
'''
SENSOR = '''
text_sensor:
  - {platform: homeassistant, id: waste_message, entity_id: "${CALENDAR}", attribute: message}
'''


def wiring(package, body, name='waste'):
    return plugin_wiring.read(package, name, HEAD.replace('__file__', '"here"') + ''.join(f'    {line}\n' for line in body.splitlines()))


class ReadingTheWiring(unittest.TestCase):
    def test_every_kind_a_plugin_is_handed(self):
        read = plugin_wiring.read((PROBE / 'plugin.yaml').read_text(), 'preview_probe',
                                  (PROBE / 'components' / 'preview_probe' / '__init__.py').read_text())
        self.assertEqual([entity.kind for entity in read.entities],
                         ['text_sensor', 'sensor', 'binary_sensor', 'text_sensor', 'switch', 'number', 'select'])
        self.assertEqual(read.calls[0], ('set_calendar', ['calendar.not_chosen']))
        self.assertEqual(read.calls[1], ('set_message', [0, Ref('preview_probe_message')]))
        self.assertEqual([call[0] for call in read.calls[2:]], ['set_days', 'set_open', 'set_said', 'set_bar', 'set_ahead', 'set_color'])
        self.assertEqual([entity.start for entity in read.entities[4:]], [True, 2.0, 'Green'])
        # What the plugin fills itself (a template sensor without a lambda) follows nothing.
        self.assertIsNone(read.entities[3].source)

    def test_a_plugin_without_entities_has_none(self):
        for package in ('', 'waste:\n', 'waste: {}\n'):
            read = wiring(package, '')
            self.assertEqual((read.entities, read.calls), ([], []))

    def test_an_option_that_is_not_there_is_not_wired(self):
        self.assertEqual(wiring('waste:\n', 'if CONF_MESSAGE in config:\n    cg.add(var.set_message(await cg.get_variable(config[CONF_MESSAGE])))').calls, [])
        self.assertEqual(wiring('waste:\n', 'for key in ("a", "b"):\n    if key not in config:\n        continue\n    cg.add_library(key)').calls, [])

    def test_what_it_does_not_know_is_said_never_guessed(self):
        for package, body, why in (
                ('lvgl:\n  pages: []\nwaste:\n', '', 'plugin.yaml: lvgl has no stand-in'),
                ('waste:\n', 'cg.add_library("a", "1")', 'codegen.add_library has no stand-in'),
                ('waste:\n', 'cg.add(cg.RawStatement("x();"))', 'codegen.RawStatement has no stand-in'),
                ('waste:\n', 'cg.add(var.set_message(await cg.get_variable(config[CONF_MESSAGE])))', 'plugin.yaml gives no message'),
                ('waste:\n  message: other\n', 'cg.add(var.set_message(await cg.get_variable(config[CONF_MESSAGE])))', "no entity 'other'"),
                ('sensor:\n  - {platform: dht, id: t}\nwaste:\n  message: t\n',
                 'cg.add(var.set_message(await cg.get_variable(config[CONF_MESSAGE])))', 'of the platform dht'),
                ('waste:\n', 'while True:\n    pass', 'does not read While'),
                ('waste:\n', 'for a in range(200):\n    for b in range(200):\n        c = a', 'more steps')):
            with self.subTest(why):
                with self.assertRaises(Unread) as refused:
                    wiring(package, body)
                self.assertIn(why, str(refused.exception))

    def test_an_entity_nobody_is_handed_is_no_reason(self):
        self.assertEqual(wiring('sensor:\n  - {platform: dht, id: t}\nwaste:\n', '').entities, [])

    def test_nothing_of_the_plugins_python_is_run(self):
        """A module is built where keys may be: the file is read, whatever it would do."""
        for line in ('__import__("os").system("touch /tmp/never")', 'open("/etc/passwd").read()', 'print(config.__class__)',
                     '"".__class__.__mro__', 'eval("1")', 'getattr(config, "__class__")'):
            with self.subTest(line), self.assertRaises(Unread):
                wiring('waste:\n', line)
        # What stands outside to_code is not even looked at.
        self.assertEqual(plugin_wiring.read('waste:\n', 'waste', 'raise SystemExit\n' + HEAD.replace('__file__', '""')).calls, [])

    def test_the_start_of_a_module_in_cpp(self):
        made, handed, names = plugin_wiring.cpp(wiring(SENSOR + '''
number:
  - {platform: template, id: ahead, name: Days, initial_value: 2, max_value: 7}
waste: {message: waste_message, ahead: ahead, word: 'a "b"'}
''', 'cg.add(var.set_message(await cg.get_variable(config[CONF_MESSAGE])))\n'
             'cg.add(var.set_ahead(await cg.get_variable(config["ahead"])))\ncg.add(var.set_word(config["word"]))'))
        self.assertEqual(names, ['entity_0', 'entity_1'])
        # One only the plugin fills keeps its place and is never filled by the app.
        own = 'text_sensor:\n  - {platform: template, id: said, name: Said}\nwaste: {message: said}\n'
        self.assertEqual(plugin_wiring.cpp(wiring(own, 'cg.add(var.set_message(await cg.get_variable(config[CONF_MESSAGE])))'))[2], ['nullptr'])
        self.assertEqual(handed, ['  plugin->set_message(entity_0);', '  plugin->set_ahead(entity_1);', '  plugin->set_word("a \\"b\\"");'])
        self.assertIn('  entity_1->host_limits(0.0f, 7.0f, 1.0f);', made)
        self.assertIn('  entity_1->host_start(2.0f);', made)

    def test_a_name_makes_the_id_the_app_finds_it_by(self):
        for name in ('Waste in top bar', 'Café: 2 days', 'A-b_c'):
            self.assertEqual(plugin_wiring.object_id(name), entity_settings.object_id(name))


class Home:
    time_zone = None

    def __init__(self):
        self.asked = []
        self.states = {'calendar.waste': {'state': 'off', 'attributes': {'message': 'Paper', 'all_day': True}},
                       'switch.hall_waste_in_top_bar': {'state': 'off'}, 'number.hall_days': {'state': 'unavailable'}}
        self.registry = {entity: {'entity_id': entity, 'platform': 'esphome', 'device_id': 'hall', 'original_name': name}
                         for entity, name in (('switch.hall_waste_in_top_bar', 'Waste in top bar'), ('number.hall_days', 'Days'))}

    async def request(self, command, **data):
        self.asked.append(command)
        return {'response': {'calendar.waste': {'events': []}}}


READS = [{'kind': 'text_sensor', 'entity': '${CALENDAR}', 'default': 'calendar.not_chosen', 'attribute': 'message'},
         {'kind': 'binary_sensor', 'entity': '${CALENDAR}', 'default': 'calendar.not_chosen', 'attribute': 'all_day'},
         {'kind': 'switch', 'own': 'waste_in_top_bar'}, {'kind': 'number', 'own': 'days'}, {'kind': 'text_sensor'}]


class Values(unittest.TestCase):
    def setUp(self):
        self.manager = type('Manager', (), {'ha': Home()})()
        self.found = entity_settings.found
        entity_settings.found = lambda manager, screen, wanted: {
            key: entity for key, entity in {'waste_in_top_bar': 'switch.hall_waste_in_top_bar', 'days': 'number.hall_days'}.items() if key in wanted}
        self.addCleanup(setattr, entity_settings, 'found', self.found)

    def test_the_screen_s_own_values(self):
        values, follows = plugin_reads.values(self.manager, {}, READS, {'CALENDAR': 'calendar.waste'})
        # Its attribute as text, a yes or no as Home Assistant writes one to a screen, its own switch, and nothing for a
        # setting of a screen that is away or an entity nobody but the plugin fills.
        self.assertEqual(values, ['Paper', 'on', 'off', None, None])
        self.assertEqual(follows, {'calendar.waste', 'switch.hall_waste_in_top_bar', 'number.hall_days'})

    def test_an_input_nobody_filled_in_reads_the_plugin_s_default(self):
        values, follows = plugin_reads.values(self.manager, {}, READS[:1], {})
        self.assertEqual((values, follows), ([None], {'calendar.not_chosen'}))

    def test_an_example_stands_only_for_what_this_home_has_not(self):
        example = {'calendar.not_chosen': {'state': 'off', 'attributes': {'message': 'Glass'}}}
        self.assertEqual(plugin_reads.values(self.manager, {}, READS[:1], {}, example)[0], ['Glass'])
        self.assertEqual(plugin_reads.values(self.manager, {}, READS[:1], {'CALENDAR': 'calendar.waste'}, example)[0], ['Paper'])

    def test_long_texts_take_more_messages_each_naming_its_place(self):
        values = ['a' * 1024, None, 'é' * 1024, 'b' * 1024, 'c']
        made = plugin_reads.messages('waste', values)
        self.assertEqual([(message['p'], message['m']['at'], len(message['m']['v'])) for message in made], [('waste:in', 0, 2), ('waste:in', 2, 1), ('waste:in', 3, 2)])
        self.assertEqual([value for message in made for value in message['m']['v']], values)
        self.assertTrue(all(len(json.dumps(message, ensure_ascii=False).encode()) < 4000 for message in made))

    def test_a_question_is_only_one_that_reads(self):
        for ask in ('call_service:calendar.get_events', 'call_service:waze_travel_time.get_travel_times',
                    'history/history_during_period', 'recorder/statistics_during_period'):
            self.assertTrue(plugin_reads.READS.fullmatch(ask), ask)
        for ask in ('call_service:light.turn_on', 'call_service:lock.unlock', 'call_service:script.get_up', 'call_service:shell_command.get_mail', 'call_service:pyscript.get_it', 'config/entity_registry/update',
                    'call_service:calendar.create_event', 'history/history_during_period/x'):
            self.assertFalse(plugin_reads.READS.fullmatch(ask), ask)

    def test_an_example_answers_only_for_an_entity_of_its_own(self):
        spec = {'states': {'calendar.demo': {'state': 'off'}}, 'commands': {'call_service:calendar.get_events': {'at': '{epoch+1h}'}}}
        ask, demo = 'call_service:calendar.get_events', {'entity_id': 'calendar.demo'}
        self.assertEqual(plugin_examples.command(spec, ask, demo, {}, 1000), {'at': 4600})
        self.assertIsNone(plugin_examples.command(spec, ask, demo, {'calendar.demo': {}}, 1000))
        self.assertIsNone(plugin_examples.command(spec, ask, {'entity_id': 'calendar.waste'}, {}, 1000))
        self.assertIsNone(plugin_examples.command(spec, 'history/history_during_period', demo, {}, 1000))


class AScreensPreview(Finding):
    """The app's two answers to a preview that runs a plugin's code, on the service of test_plugin_module."""

    def wired(self, commands=()):
        service, root = self.service()
        service.manager.ha, service.manager.screen = Home(), lambda inbox: {'name': 'Hall'} if inbox == 'hall' else None
        service.index['bus'].manifest['permissions']['ha_commands'] = list(commands)
        kept = root / 'data' / 'plugins' / 'modules' / f'bus-1.0.0-{ABI}.wasm'
        kept.parent.mkdir(parents=True)
        kept.write_bytes(module(about={'id': 'bus', 'version': '1.0.0', 'api': '0.28', 'abi': ABI,
                                       'reads': [{'kind': 'text_sensor', 'entity': 'calendar.waste', 'attribute': 'message'}]}))
        return service

    async def test_its_entities_have_the_values_of_the_screen(self):
        service = self.wired()
        messages, follows = await service.preview_values('hall', ['bus', 'tram', 7], ABI)
        self.assertEqual(messages, [{'op': 'plugin', 'p': 'bus:in', 'm': {'at': 0, 'v': ['Paper']}}])
        self.assertEqual(follows, {'calendar.waste'})
        for screen, abi in (('kitchen', ABI), ('hall', 'f' * 16), ('hall', None)):
            self.assertEqual(await service.preview_values(screen, ['bus'], abi), ([], set()))

    async def test_its_question_is_answered_when_it_reads_and_its_manifest_names_it(self):
        read, act = 'call_service:calendar.get_events', 'call_service:calendar.create_event'
        service = self.wired([read, act])
        body = {'ask': read, 're': 3, 'data': {'entity_id': 'calendar.waste'}}
        self.assertEqual(await service.preview_reply('hall', 'bus', body), {'re': 3, 'ok': True, 'result': {'calendar.waste': {'events': []}}})
        self.assertEqual(await service.preview_reply('hall', 'bus', {**body, 'ask': act}), {'re': 3, 'ok': False, 'error': 'not_allowed'})
        self.assertEqual(await service.preview_reply('hall', 'bus', {**body, 'ask': 'history/history_during_period'}),
                         {'re': 3, 'ok': False, 'error': 'not_allowed'})
        self.assertEqual(service.manager.ha.asked, ['call_service'])
        for screen, plugin in (('kitchen', 'bus'), ('hall', 'tram')):
            self.assertIsNone(await service.preview_reply(screen, plugin, body))

    async def test_the_screen_itself_may_still_do_what_its_manifest_names(self):
        act = 'call_service:calendar.create_event'
        service = self.wired([act])
        reply = await service.reply('hall', {'name': 'Hall'}, 'bus', {'ask': act, 're': 1, 'data': {}})
        self.assertTrue(reply['ok'])


# Only this file's own tests run here: Finding's are test_plugin_module's.
for _name in [name for name in dir(Finding) if name.startswith('test_')]:
    setattr(AScreensPreview, _name, None)
del Finding


class WhatAModuleSays(unittest.TestCase):
    def test_only_reads_of_the_known_shape_are_kept(self):
        import plugin_module
        about = {'id': 'bus', 'version': '1.0.0', 'api': '0.28', 'abi': ABI}
        self.assertEqual(plugin_module.read(module(about={**about, 'reads': READS}))['reads'], READS)
        for reads in ('all', [{'kind': 'camera'}], [7], [{'kind': 'sensor'}] * 200):
            self.assertNotIn('reads', plugin_module.read(module(about={**about, 'reads': reads})), json.dumps(reads)[:40])


if __name__ == '__main__':
    unittest.main()
