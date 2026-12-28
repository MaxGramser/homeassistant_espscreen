"""What the editor's Preview asks while somebody walks through it (screen_manager/app/preview_questions.py): a card's window is
answered by the code that answers a screen, and nothing at home is touched without the person's word.
"""
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager/app'), str(ROOT / 'tests')]
import i18n  # noqa: E402  the app's, before another test puts tools/ with its own i18n.py in front

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None

SHAPE = {'width': 480, 'height': 480, 'columns': 2, 'rows': 3, 'board': 'guition'}


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class Walk(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        import test_scaling
        from aiohttp.test_utils import TestClient, TestServer
        from manager import Manager
        from server import create_app
        self.ha = ha = test_scaling.fake_ha(firmware='99.0.0')
        ha.states['calendar.house'] = {'state': 'off', 'attributes': {'friendly_name': 'House'}}
        ha.states['media_player.hall'] = {'state': 'idle', 'attributes': {'friendly_name': 'Hall', 'supported_features': 131072 | 512}}
        ha.states['light.far'] = {'state': 'on', 'attributes': {}}
        self.calls, self.asked = [], []

        async def call(action, data):
            self.calls.append((action, data))

        async def entity_actions(entity):
            return ['light.turn_on', 'light.turn_off'] if entity.startswith('light.') else []

        async def state_changes(entity, hours):
            self.asked.append((entity, hours))
            self.spoken = i18n.SCREEN.get()
            return [(1_790_000_000 + n * 600, str(20 + n % 4)) for n in range(40)]

        async def statistic_rows(entity, hours):
            return []
        ha.call, ha.entity_actions, ha.state_changes, ha.statistic_rows = call, entity_actions, state_changes, statistic_rows
        ha.call_answer = ha.call_service = call
        self.tmp = tempfile.TemporaryDirectory()
        self.manager = Manager(ha, Path(self.tmp.name) / 'screens.json')
        self.client = TestClient(TestServer(create_app(self.manager, True)))
        await self.client.start_server()
        self.headers = {'X-Screen-CSRF': (await (await self.client.get('/api/inventory')).json())['csrf']}

    async def asyncTearDown(self):
        await self.client.close()
        self.tmp.cleanup()

    async def preview(self, *tiles, bar=None):
        """The revision of a layout nobody saved, as the Preview asks for it."""
        from core import Grid
        from layout_migrations import migrate_legacy
        raw = {'title': 'Hall', 'tiles': [{'entity': entity, 'name': '', 'slot': slot} for slot, entity in enumerate(tiles)]}
        if bar:
            raw['header'] = {'items': [{'type': 'clock'}, {'type': 'entity', 'entity': bar, 'content': 'state', 'icon': 'auto', 'show': 'always'}]}
        answer = await self.client.post('/api/firmware-preview', headers=self.headers, json={'shape': SHAPE, 'layout': migrate_legacy(raw, Grid(2, 3))['layout']})
        body = await answer.json()
        self.assertEqual(answer.status, 200, body)
        return body['revision']

    async def tap(self, revision, service, data, *, event=False, control=False, status=200):
        answer = await self.client.post('/api/firmware-preview/tap', headers=self.headers, json={
            'shape': SHAPE, 'revision': revision, 'control': control, 'request': {'service': service, 'data': data, 'call_id': 1, **({'event': True} if event else {})}})
        self.assertEqual(answer.status, status, await answer.text())
        return await answer.json() if status == 200 else None

    async def test_a_card_gets_the_history_a_screen_gets(self):
        revision = await self.preview('sensor.t', 'light.a')
        told = await self.tap(revision, 'esphome.screen_history', {'entity': 'sensor.t', 'hours': '24', 'view': '5'}, event=True)
        self.assertTrue(told['done'])
        message, = told['messages']
        self.assertEqual((message['op'], message['entity'], message['hours'], message['view'], message['kind']), ('history', 'sensor.t', 24, 5, 'line'))
        self.assertEqual(self.asked, [('sensor.t', 24)])
        self.assertEqual((self.calls, self.ha.messages), ([], []), 'no screen and nothing at home heard of it')

    async def test_a_card_speaks_the_screens_language(self):
        # It said Off and On among Dutch words: the app took the preview for a firmware from before the languages.
        before = dict(i18n.SCREENS)
        try:
            i18n.SCREENS['language'] = 'nl'
            await self.tap(await self.preview('sensor.t'), 'esphome.screen_history', {'entity': 'sensor.t', 'hours': '24', 'view': '5'}, event=True)
        finally:
            i18n.SCREENS.clear()
            i18n.SCREENS.update(before)
        self.assertEqual(self.spoken, {'language': 'nl', 'legacy': False})

    async def test_russian_names_are_shown_as_a_russian_screen_has_them_and_no_other(self):
        # The preview's fonts have the letters of every script (GitHub #465): what a screen of the screens' language
        # cannot draw is left out of a name here as it is there, and in a title it is the box it is on the glass.
        from core import Grid
        from layout_migrations import migrate_legacy
        self.ha.states['light.a']['attributes']['friendly_name'] = 'Свет 2'
        layout = migrate_legacy({'title': 'Кухня 1', 'tiles': [{'entity': 'light.a', 'name': '', 'slot': 0}]}, Grid(2, 3))['layout']
        before = dict(i18n.SCREENS)
        try:
            for language, title, name in (('ru', 'Кухня 1', 'Свет 2'), ('nl', '\u07ff' * 5 + ' 1', '2')):
                i18n.SCREENS['language'] = language
                answer = await self.client.post('/api/firmware-preview', headers=self.headers, json={'shape': SHAPE, 'layout': layout})
                body = await answer.json()
                told = str(body['configuration'] + body['values'])
                self.assertIn(repr(title), told, language)
                self.assertIn(repr(name), told, language)
                self.assertEqual(any(letter in told for letter in 'СветКухня'), language == 'ru', told)
        finally:
            i18n.SCREENS.clear()
            i18n.SCREENS.update(before)

    async def test_only_what_its_own_layout_shows_is_answered(self):
        revision = await self.preview('light.a')
        ask = {'entity': 'sensor.t', 'hours': '24', 'view': '1'}
        self.assertEqual((await self.tap(revision, 'esphome.screen_history', ask, event=True))['messages'], [])
        # An entity of a page's top bar opens its card as its tile does, from the draft's own bar.
        barred = await self.preview('light.a', bar='sensor.t')
        self.assertEqual(len((await self.tap(barred, 'esphome.screen_history', ask, event=True))['messages']), 1)

    async def test_two_previews_at_once_keep_their_answers_apart(self):
        import asyncio
        one, two = await self.preview('sensor.t'), await self.preview('sensor.co2')
        told = await asyncio.gather(self.tap(one, 'esphome.screen_history', {'entity': 'sensor.t', 'hours': '1', 'view': '1'}, event=True),
                                    self.tap(two, 'esphome.screen_history', {'entity': 'sensor.co2', 'hours': '1', 'view': '2'}, event=True))
        self.assertEqual([[message['entity'] for message in each['messages']] for each in told], [['sensor.t'], ['sensor.co2']])
        import preview_questions
        self.assertIsNone(preview_questions.asking('firmware-preview:' + one), 'nobody asks any more')

    async def test_an_action_needs_the_persons_word_and_stays_with_the_entity(self):
        revision = await self.preview('light.a')
        self.assertEqual(await self.tap(revision, 'light.turn_off', {'entity_id': 'light.a'}), {'done': False, 'messages': []})
        self.assertEqual(self.calls, [])
        self.assertTrue((await self.tap(revision, 'light.turn_off', {'entity_id': 'light.a'}, control=True))['done'])
        self.assertEqual(self.calls, [('light.turn_off', {'entity_id': 'light.a'})])
        for service, data in (('homeassistant.restart', {}), ('light.turn_off', {'entity_id': 'light.gone'}), ('switch.turn_off', {'entity_id': 'light.a'}),
                              ('shell_command.run', {'entity_id': 'light.a'}), ('light.turn_off', {'entity_id': 'light.a', 'Bad Key': 'x'})):
            await self.tap(revision, service, data, control=True, status=400)
        self.assertEqual(len(self.calls), 1)

    async def test_a_library_opens_and_plays_only_with_the_persons_word(self):
        import media_library
        from unittest.mock import AsyncMock, patch
        revision = await self.preview('media_player.hall')
        self.ha.call_answer = AsyncMock(return_value={'media_player.hall': {'title': 'Library', 'children': [
            {'title': 'Radio', 'media_class': 'music', 'media_content_type': 'music', 'media_content_id': 'radio:1', 'can_play': True, 'can_expand': False, 'thumbnail': None}]}})
        told = await self.tap(revision, 'esphome.screen_browse', {'entity': 'media_player.hall', 'folder': '0', 'page': '0', 'view': '2'}, event=True)
        message, = told['messages']
        self.assertEqual((message['op'], message['e'], message['t'], message['c'], message['view']), ('browse', 'media_player.hall', 'Library', 1, 2))
        play = {'entity': 'media_player.hall', 'item': '1', 'source': ''}
        with patch.object(media_library, 'start', AsyncMock(return_value='playing')) as start:
            self.assertFalse((await self.tap(revision, 'esphome.screen_play', play, event=True))['done'])
            start.assert_not_awaited()
            self.assertTrue((await self.tap(revision, 'esphome.screen_play', play, event=True, control=True))['done'])
            start.assert_awaited_once()

    async def test_every_question_of_the_firmware_is_one_it_knows(self):
        # A new event of a card belongs in one of the two lists, or among those a preview has no answer for.
        import re
        import preview_questions
        sources = [*(ROOT / 'components/smart_display').glob('*.h'), *(ROOT / 'components/smart_display').glob('*.cpp')]
        asked = {name for path in sources for name in re.findall(r'"(esphome\.screen_[a-z_]+)"', path.read_text())}
        elsewhere = {'esphome.screen_camera',   # its pictures (preview_images.py)
                     'esphome.screen_plugin',   # a plugin's own questions (firmware_preview_ask)
                     # What a screen reports of itself: a preview has no doorbell, call, alert, screensaver, card or setting to report.
                     'esphome.screen_doorbell', 'esphome.screen_call', 'esphome.screen_alert', 'esphome.screen_saver_choice',
                     'esphome.screen_storage', 'esphome.screen_setting', 'esphome.screen_alarm_code_refused', 'esphome.screen_lock_code_refused',
                     # Somebody looks at a robot's map (vacuum_live.py): a preview asks no robot, its maker counts every question.
                     'esphome.screen_robot'}
        self.assertEqual(sorted(asked - set(preview_questions.READS) - set(preview_questions.DOES) - elsewhere), [])
        self.assertGreaterEqual(len(asked & set(preview_questions.READS)), 5)

    async def test_a_request_that_is_not_the_firmwares_is_refused(self):
        revision = await self.preview('light.a')
        for body in ({}, {'request': {}, 'shape': SHAPE}, {'request': {'service': 'x'}, 'shape': SHAPE}, {'request': {'service': 'light.turn_on', 'data': {}}, 'shape': {'width': 1}}):
            self.assertEqual((await self.client.post('/api/firmware-preview/tap', headers=self.headers, json={'revision': revision, **body})).status, 400, body)


if __name__ == '__main__':
    unittest.main()
