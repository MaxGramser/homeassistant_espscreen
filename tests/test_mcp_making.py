"""What an assistant makes in Home Assistant over MCP (screen_manager/app/mcp_server/making.py): told first, made after a yes, only its own;
and a door that hides in a script is still a door (within.py)."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mcp_tools import Case

OFF = [{'action': 'light.turn_off', 'target': ['all']}, {'action': 'media_player.turn_off', 'target': ['media_player.living']}]
UNLOCK = {'action': 'lock.unlock', 'target': ['lock.front_door']}
LAUNDRY = {'name': 'Laundry done', 'when': [{'entity': 'sensor.outside', 'below': '5', 'minutes': 3}], 'alert': {'title': 'The laundry is done', 'icon': 'washing-machine', 'timeout': 0}}


class Scripts(Case):
    def files(self):
        return self.t.ha.files['script']

    def make(self, name='All off', steps=OFF, **more):
        return self.call('make_script', name=name, steps=steps, confirm=True, **more).data

    def button(self, script, **more):
        return self.call('add_tiles', screen='kitchen', tiles=[{'entity': 'screen.button', 'name': 'All off', 'icon': 'power', 'button': {'tap': {'action': 'script.turn_on', 'target': script}, **more}}]).data

    def test_told_first(self):
        answer = self.call('make_script', name='All off', steps=OFF)
        self.assertIn('Nothing is made yet', answer.said)
        self.assertIn('every one there is, now 103', answer.data['does'][0])   # what "all" reaches now
        self.assertEqual(self.files(), {})

    def test_made_and_used(self):
        made = self.make(icon='power')
        self.assertEqual(made['script'], 'script.tessera_all_off')
        config = self.files()['tessera_all_off']
        self.assertEqual((config['alias'], config['icon']), ('Tessera: All off', 'mdi:power'))
        self.assertEqual(config['sequence'], [{'action': 'light.turn_off', 'target': {'entity_id': 'all'}, 'continue_on_error': True},
                                              {'action': 'media_player.turn_off', 'target': {'entity_id': ['media_player.living']}, 'continue_on_error': True}])
        tile = self.button(made['script'])['tiles'][0]
        self.assertNotIn('careful', tile['does'])
        self.assertEqual([one for one in self.t.ha.asked if one[0] == 'call_service'], [])   # nothing was switched
        self.assertEqual(self.make()['script'], 'script.tessera_all_off_2')
        self.assertEqual([one['script'] for one in self.call('list_made').data['scripts']], ['script.tessera_all_off', 'script.tessera_all_off_2'])

    def test_a_device_that_cannot(self):
        self.t.ha.states['media_player.living']['attributes']['supported_features'] = 4
        self.assertIn('not on media_player.living', self.call('make_script', name='X', steps=OFF).data['does'][1])
        self.assertIn('not on media_player.living', self.call('make_script', name='X', steps=[{'action': 'media_player.turn_off', 'target': ['all']}]).data['does'][0])

    def test_every_step_comes_back(self):
        steps = [{'action': 'light.turn_on', 'target': ['light.hall', 'room:Kitchen'], 'data': {'brightness_pct': 30}}, {'wait': 600},
                 {'action': 'light.turn_off', 'target': ['all'], 'only_if': {'entity': 'light.hall', 'state': 'on'}}]
        self.make('Één avond', steps)
        self.assertEqual(self.files()['tessera_een_avond']['sequence'][0]['target'], {'entity_id': ['light.hall'], 'area_id': ['kitchen']})
        shown = self.call('list_made').data['scripts'][0]
        self.assertNotIn('by_hand', shown)
        self.call('make_script', script=shown['script'], steps=shown['steps'], confirm=True)
        self.assertEqual(self.call('list_made').data['scripts'][0]['steps'], shown['steps'])

    def test_what_a_script_does_not_take(self):
        for words, step in (('fridge or a router', {'action': 'homeassistant.toggle', 'target': ['all']}), ('nothing', {'action': 'light.turn_off'}),
                            ('acts on light', {'action': 'light.turn_off', 'target': ['media_player.living']}), ('no action', {'action': 'light.explode', 'target': ['light.hall']}),
                            ('no entity', {'action': 'light.turn_off', 'target': ['light.nowhere']}), ('one of the two', {}), ('no room', {'action': 'light.turn_off', 'target': ['room:Cellar']}),
                            ('no state', {**OFF[0], 'only_if': {'entity': 'light.hall', 'state': 'open'}})):
            self.refused(words, 'make_script', name='X', steps=[step], confirm=True)
        self.t.ha.refuses = 'Message malformed'
        self.refused('Message malformed', 'make_script', name='X', steps=OFF, confirm=True)
        self.assertEqual(self.files(), {})

    def test_a_door_in_a_script_asks_first(self):
        made = self.make('Welcome', [OFF[0], {**UNLOCK, 'only_if': {'entity': 'person.alex', 'state': 'home'}}])
        self.assertIn('opens something', made['careful'])
        for tile in ({'entity': 'screen.button', 'name': 'In', 'button': {'tap': {'action': 'script.turn_on', 'target': made['script']}}},
                     {'entity': 'screen.button', 'name': 'In', 'button': {'tap': {'action': made['script']}}}, {'entity': made['script']}):
            shown = self.call('add_page', screen='kitchen', title='P', tiles=[tile]).data['tiles'][0]
            self.assertTrue(shown['button']['ask'], tile)
            self.assertIn('careful', shown['does'])
        self.refused('only a tap can ask', 'add_tiles', screen='kitchen', tiles=[{'entity': 'light.hall', 'button': {'hold': {'action': 'script.turn_on', 'target': made['script']}}}])
        self.refused('one touch', 'send_alert', title='Door', button='In', on_press={'action': 'script.turn_on', 'target': made['script']})

    def test_a_door_in_a_script_somebody_wrote(self):
        """In a choice, in a script that script starts, in a room, or on all of them: read from Home Assistant."""
        deep = {'choose': [{'conditions': [], 'sequence': [{'parallel': [{'service': 'lock.unlock', 'data': {'entity_id': 'lock.front_door'}}]}]}]}
        for name, step, sharp in (('deep', deep, True), ('nested', {'action': 'script.deep'}, True), ('room', {'action': 'cover.open_cover', 'target': {'area_id': 'hall'}}, True),
                                  ('loop', {'action': 'script.loop'}, False), ('calm', {'action': 'light.turn_on', 'target': {'entity_id': 'light.hall'}}, False),
                                  ('garage', {'action': 'homeassistant.toggle', 'target': {'entity_id': ['light.hall', 'cover.garage']}}, True)):
            self.t.ha.files['script'][name] = {'alias': name, 'sequence': [step]}
            self.t.ha.states[f'script.{name}'] = {'state': 'off', 'attributes': {'friendly_name': name}}
        for name in ('deep', 'nested', 'room', 'loop', 'calm', 'garage'):
            shown = self.call('add_page', screen='kitchen', title=name, tiles=[{'entity': f'script.{name}'}]).data['tiles'][0]
            self.assertEqual('careful' in shown.get('does', {}), name not in ('loop', 'calm'), name)

    def test_only_its_own(self):
        self.t.ha.files['script']['mine'] = {'alias': 'Tessera: mine', 'sequence': []}
        self.t.ha.states['script.mine'] = {'state': 'off', 'attributes': {'friendly_name': 'Tessera: mine'}}
        self.refused('did not make', 'make_script', script='script.mine', steps=OFF, confirm=True)
        self.refused('did not make', 'remove_made', made='script.mine', confirm=True)
        self.assertEqual(self.call('list_made').data['scripts'], [])

    def test_changed_by_hand_is_said(self):
        made = self.make()
        self.files()['tessera_all_off']['sequence'].append({'choose': []})
        self.assertTrue(self.call('list_made').data['scripts'][0]['by_hand'])
        self.assertIn('by_hand', self.call('make_script', script=made['script'], steps=OFF).data)
        self.call('make_script', script=made['script'], name='Night', confirm=True)   # the rest stays
        self.assertEqual((self.files()['tessera_all_off']['alias'], len(self.files()['tessera_all_off']['sequence'])), ('Tessera: Night', 3))

    def test_what_stays_behind(self):
        """undo and a page that goes take the button away, not the script: said, and it goes with a yes."""
        script = self.make()['script']
        self.button(script)
        self.refused('still on page 1 of Kitchen', 'remove_made', made=script, confirm=True)
        self.assertIn('still in Home Assistant', ' '.join(self.call('undo', screen='kitchen').data['notes']))
        self.button(script)
        self.call('add_page', screen='kitchen', title='Two')
        self.assertIn('still in Home Assistant', ' '.join(self.call('remove_page', screen='kitchen', page=1, confirm=True).data['notes']))
        self.refused('for good', 'remove_made', made=script)
        self.call('remove_made', made=script, confirm=True)
        self.assertEqual(self.files(), {})


class Alerts(Case):
    def files(self):
        return self.t.ha.files['automation']

    def test_told_then_made(self):
        answer = self.call('make_alert', **LAUNDRY)
        self.assertIn('Nothing is made yet', answer.said)
        self.assertEqual(answer.data['when'], ['sensor.outside is below 5 for 3 minutes'])
        self.assertEqual(self.files(), {})
        key = self.call('make_alert', **LAUNDRY, confirm=True).data['automation']
        self.assertRegex(key, r'^tessera_alert_[0-9a-f]{8}$')
        made = self.files()[key]
        self.assertEqual(made['alias'], 'Tessera: Laundry done')
        self.assertEqual(made['actions'][0]['event'], 'esp_screens_show_alert')
        self.assertEqual((made['actions'][0]['event_data']['title'], made['actions'][0]['event_data']['timeout']), ('The laundry is done', 0))
        self.assertEqual(made['triggers'], [{'trigger': 'numeric_state', 'entity_id': 'sensor.outside', 'below': 5.0, 'for': {'minutes': 3}}])
        self.assertEqual([one['automation'] for one in self.call('list_made').data['alerts']], [key])
        self.call('make_alert', automation=key, only_if=[{'entity': 'person.alex', 'state': 'home'}], confirm=True)
        self.assertEqual((len(self.files()[key]['conditions']), self.files()[key]['triggers']), (1, made['triggers']))
        self.call('remove_made', made=key, confirm=True)
        self.assertEqual(self.files(), {})

    def test_when(self):
        when = lambda **one: self.call('make_alert', **{**LAUNDRY, 'when': [one]}).data['when'][0]
        self.assertEqual(when(entity='lock.front_door', to='unlocked', minutes=10), 'lock.front_door is unlocked for 10 minutes')
        self.assertEqual(when(time='7:30'), 'at 07:30')
        for words, one in (('no state', {'entity': 'lock.front_door', 'to': 'on'}), ('Give the state', {'entity': 'lock.front_door'}), ('no number', {'entity': 'lock.front_door', 'above': '3'}),
                           ('07:30', {'time': '25:00'}), ('or a time', {'to': 'on'}), ('numbers', {'entity': 'sensor.outside', 'above': 'warm'})):
            self.refused(words, 'make_alert', **{**LAUNDRY, 'when': [one]}, confirm=True)

    def test_a_door_on_it(self):
        self.refused('one touch', 'make_alert', **{**LAUNDRY, 'alert': {'title': 'X', 'button': 'Open', 'on_press': {'action': 'lock.unlock', 'target': 'lock.front_door'}}}, confirm=True)
        self.refused('did not make', 'make_alert', automation='1700000000000', name='X', confirm=True)
        self.assertEqual(self.files(), {})


class HomeAssistantsFiles(unittest.IsolatedAsyncioTestCase):
    """The app's own way to Home Assistant's files, which the stand-in above takes the place of."""

    async def test_the_way_there(self):
        from aiohttp import ClientSession, web
        from aiohttp.test_utils import TestServer
        from home_assistant import HomeAssistant
        files = {}

        async def answer(request):
            kind, key = request.match_info['kind'], request.match_info['key']
            self.assertEqual(request.headers['Authorization'], 'Bearer key')
            if request.method == 'POST':
                body = await request.json()
                if 'sequence' not in body:
                    return web.json_response({'message': 'no sequence'}, status=400)
                files[kind, key] = body
            elif request.method == 'DELETE':
                files.pop((kind, key))
            return web.json_response(files.get((kind, key), {'result': 'ok'}))
        app = web.Application()
        app.router.add_route('*', '/api/config/{kind}/config/{key}', answer)
        async with TestServer(app) as server, ClientSession() as session:
            ha = HomeAssistant(session, str(server.make_url('/api')), 'key')
            self.assertIsNone(await ha.write_config('script', 'tessera_x', {'alias': 'X', 'sequence': []}))
            self.assertEqual(await ha.write_config('script', 'tessera_x', {}), 'no sequence')
            ha.states['script.renamed'] = {}
            ha.registry = [{'entity_id': 'script.renamed', 'platform': 'script', 'unique_id': 'tessera_x'}]
            await ha.learn_scripts(['script.renamed', 'script.gone'])
            self.assertEqual(ha.scripts, {'script.renamed': {'alias': 'X', 'sequence': []}})
            await ha.delete_config('script', 'tessera_x')
            self.assertEqual(files, {})

    def test_no_name_twice(self):
        """Every subject of the link is a class of its own beside the others: a method of one never hides that of another."""
        from home_assistant import HomeAssistant
        seen = {}
        for part in HomeAssistant.__mro__[1:-1]:
            for name in vars(part):
                if not name.startswith('__'):
                    self.assertNotIn(name, seen, f'{part.__name__} and {seen.get(name)} both have {name}')
                    seen[name] = part.__name__


class Dead(Case):
    def test_a_button_that_does_nothing_is_refused(self):
        key = lambda **press: {'screen': 'kitchen', 'tiles': [{'entity': 'screen.button', 'name': 'Off', 'button': {'tap': press}}]}
        self.refused('make_script', 'add_tiles', **key(action='light.turn_off'))
        self.refused('acts on light', 'add_tiles', **key(action='light.turn_off', target='media_player.living'))
        self.refused('make_script', 'add_tiles', **key(action='light.turn_off', target=['light.hall', 'light.kitchen_ceiling']))
        self.refused('would do nothing', 'send_alert', title='X', button='Off', on_press={'action': 'light.turn_off'})
        self.call('add_tiles', **key(action='homeassistant.restart'))   # needs none


if __name__ == '__main__':
    unittest.main()
