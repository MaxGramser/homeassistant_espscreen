"""Several alerts on one screen (screen_manager/app/alert_pile.py; the screen's side is tests/test_alert_life.cpp).

Run through the app's own broadcast, with two screens that keep several alerts, one of them without live pictures, and
one with firmware from before: which alert each hears is meant, and whose button does what."""
import asyncio
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import alert_pile  # noqa: E402
from core import ALERT_EVENT, BROADCAST_DISMISS, BROADCAST_SHOW  # noqa: E402

try:
    from manager import Manager
    from test_alert_broadcast import fake_ha
    HAS_AIOHTTP = True
except ImportError:
    HAS_AIOHTTP = False
LIFE = (Path(__file__).resolve().parents[1] / 'components/smart_display/alert_life.h').read_text()


class Pile(unittest.TestCase):
    def test_the_screen_keeps_as_many(self):
        self.assertIn(f'constexpr size_t MOST = {alert_pile.MOST};', LIFE)

    def test_a_title_as_the_card_cut_it(self):
        same = alert_pile.same_title
        self.assertTrue(same('Washing done', 'Washing done') and same(' Washing done\n', 'Washing done'))
        self.assertTrue(same('The washing machine in the cellar is done', 'The washing mach...'))
        self.assertTrue(same('', 'Notification'), 'an alert without a title shows the screen\'s own word')
        self.assertFalse(same('Dryer done', 'Washing done') or same('The washing', 'The washing mach...'))

    def test_a_press_says_which_alert_the_automation_is_about(self):
        # Home Assistant gives what an automation fires the press that started it as its context's parent.
        presses = alert_pile.Presses()
        press = {'event_type': ALERT_EVENT, 'data': {'action': 'ok', 'title': 'Washing done', 'screen': 'hall'}, 'context': {'id': 'A'}}
        presses.heard(press)
        presses.heard({**press, 'data': {'action': 'timeout', 'title': 'Oven', 'screen': 'hall'}, 'context': {'id': 'B'}})
        dismiss = lambda parent, **data: presses.meant({'data': data, 'context': {'id': 'C', 'parent_id': parent}})  # noqa: E731
        self.assertEqual(dismiss('A'), {'title': 'Washing done'})
        self.assertEqual(dismiss('A', screen='hall'), {'screen': 'hall', 'title': 'Washing done'})
        self.assertEqual(dismiss('A', title='Dryer done'), {'title': 'Dryer done'}, 'a title of its own goes first')
        self.assertEqual(dismiss('B'), {}, 'nobody pressed that one')
        self.assertEqual(dismiss(None), {}, 'an automation of its own: every alert')
        for n in range(alert_pile.ENDS):
            presses.heard({**press, 'context': {'id': f'n{n}'}})
        self.assertEqual(dismiss('A'), {})


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class Manager_(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.m = Manager(fake_ha(), Path(self.tmp.name) / 'screens.json')
        self.said = []
        # The kitchen keeps several alerts; the hall runs firmware from before.
        self.m.page_senders['text.d1_tiles'] = SimpleNamespace(features={alert_pile.FEATURE}, protocol=2, session='s', confirmed='r')
        self.m.transport = lambda inbox, screen=None: 'esphome.x_screen_message'

        async def auxiliary(inbox, message, action, request):
            self.said.append((inbox, message['s'], message['t']))
            return True
        self.m.send_auxiliary = auxiliary

    def called(self):
        out, self.m.ha.calls = [(a.removeprefix('esphome.'), d.get('title')) for a, d in self.m.ha.calls], []
        said, self.said = self.said, []
        return out, said

    async def test_one_title_ends_where_it_waits(self):
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Washing done'})
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Dryer done'})
        self.called()
        # Pressed away on one screen, the automation sends it away everywhere: that alert, not the dryer's.
        result = await self.m.broadcast(BROADCAST_DISMISS, {'title': 'Washing done'})
        self.assertEqual(self.called(), ([('hall_dismiss_alert', None)], [('text.d1_tiles', 'end', 'Washing done')]))
        self.assertEqual(result['sent'], 2)
        # Without a title the action says it: every alert.
        await self.m.broadcast(BROADCAST_DISMISS, {})
        self.assertEqual(self.called(), ([('kitchen_screen_dismiss_alert', None), ('hall_dismiss_alert', None)], []))

    async def test_a_screen_that_did_not_take_it_gets_the_action(self):
        async def deaf(*_):
            return False
        self.m.send_auxiliary = deaf
        await self.m.broadcast(BROADCAST_DISMISS, {'title': 'Washing done'})
        self.assertEqual(self.called()[0], [('kitchen_screen_dismiss_alert', None), ('hall_dismiss_alert', None)])

    async def test_a_ring_is_said_before_its_alert(self):
        order = []
        say, call = self.m.send_auxiliary, self.m.ha.call

        async def auxiliary(*args):
            order.append('said')
            return await say(*args)

        async def action(*args):
            order.append('alert')
            return await call(*args)
        self.m.send_auxiliary, self.m.ha.call = auxiliary, action
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Front door'}, ring=True)
        self.assertEqual(order, ['said', 'alert', 'alert'])
        self.assertEqual(self.called(), ([('kitchen_screen_show_alert', 'Front door'), ('hall_show_alert', 'Front door')],
                                         [('text.d1_tiles', 'ring', 'Front door')]))
        # An ordinary alert says nothing beforehand.
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Washing done'})
        self.assertEqual(self.called()[1], [])
        # Answered elsewhere: the ring's alert ends, and nothing else does.
        await self.m.doorbell_close('key', [], ['kitchen-screen', 'hall'])
        self.assertEqual(self.called(), ([('hall_dismiss_alert', None)], [('text.d1_tiles', 'unring', '')]))

    async def test_each_alert_keeps_the_action_of_its_button(self):
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Gate', 'action': 'script.open_gate'})
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Lamp', 'action': 'script.lamp_off'})
        self.called()
        # The kitchen shows the lamp's over the gate's; the hall has the lamp's alone.
        self.assertEqual({node: [row[0] for row in rows] for node, rows in self.m.alert_actions.items()},
                         {'kitchen-screen': ['Gate', 'Lamp'], 'hall': ['Lamp']})
        await self.m.alert_ended({'action': 'ok', 'title': 'Lamp', 'screen': 'kitchen-screen'})
        self.assertEqual(self.called()[0], [('script.lamp_off', None)])
        self.assertEqual(list(self.m.alert_actions), ['kitchen-screen'], 'once, however many screens show it')
        await self.m.alert_ended({'action': 'ok', 'title': 'Gate', 'screen': 'kitchen-screen'})
        self.assertEqual(self.called()[0], [('script.open_gate', None)])
        self.assertEqual(self.m.alert_actions, {})
        # One that runs out on a screen does nothing there, and keeps its button on the other.
        await self.m.broadcast(BROADCAST_SHOW, {'title': 'Gate', 'action': 'script.open_gate'})
        await self.m.alert_ended({'action': 'timeout', 'title': 'Gate', 'screen': 'hall'})
        self.called()
        await self.m.alert_ended({'action': 'ok', 'title': 'Gate', 'screen': 'kitchen-screen'})
        self.assertEqual(self.called()[0], [('script.open_gate', None)])


if __name__ == '__main__':
    unittest.main()
