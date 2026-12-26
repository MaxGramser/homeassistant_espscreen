"""A Zoom meeting as the other end of a call (zoom_calls.py, docs/ZOOM.md): the whole way from a screen's `dial` to the
bridge and back, over a real websocket, with the bridge played here. No Zoom, no Home Assistant."""
import asyncio
import importlib.util
import json
import pathlib
import re
import sys
import tempfile
import types
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / 'screen_manager' / 'app'), str(ROOT / 'bridges' / 'zoom')]
HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
import calls  # noqa: E402
import screen_source  # noqa: E402
import signals
import zoom_calls  # noqa: E402

if HAS_AIOHTTP:
    import aiohttp
    import bridge
    from aiohttp import web
    import live_stream
    import picture_links
    from manager import Manager

KEY, NOW, MEETING = 'k' * 40, 1_800_000_000, 'zoom:123456789'


class TheList(unittest.TestCase):
    def rows(self, *starts):
        return [{'id': str(100000000 + i), 'name': f'Meeting  {i}', 'start': start} for i, start in enumerate(starts)]

    def test_only_meetings_of_these_hours_soonest_first(self):
        found = zoom_calls.meetings_of(self.rows(NOW + 7200, NOW - 600, NOW + 86400, NOW - 4 * 3600), NOW)
        self.assertEqual(list(found), ['zoom:100000001', 'zoom:100000000'])
        self.assertTrue(found['zoom:100000000'].endswith(' Meeting 0'))

    def test_the_next_meeting_and_what_its_tile_says(self):
        words = lambda key, **p: {'screen.time.in_minutes': 'In {n} min', 'addon.screen.zoom.now': 'Now', 'addon.screen.zoom.none': 'No meeting'}[key].format(**p)
        said = lambda *starts: zoom_calls.next_line(zoom_calls.next_of(self.rows(*starts), NOW), NOW, words, lambda start: f'at {start - NOW}')
        self.assertEqual(said(), 'No meeting')
        self.assertEqual(said(NOW + 7200, NOW + 700), 'In 12 min \u00b7 Meeting 1')
        self.assertEqual(said(NOW + 7200), 'at 7200 \u00b7 Meeting 0')
        self.assertEqual(said(NOW - 600, NOW + 3600), 'Now \u00b7 Meeting 0')       # begun, and still the one to join
        self.assertEqual(said(NOW - 1500, NOW + 240), 'In 4 min \u00b7 Meeting 1')  # the one after it is about to begin
        self.assertEqual(said(NOW - 3600), 'No meeting')
        self.assertIsNone(zoom_calls.next_of([{'id': '../x', 'start': NOW}, {'id': '123456789'}], NOW))
        self.assertLessEqual(len(zoom_calls.next_line(('zoom:1', 'x' * 300, NOW), NOW, words, str)), 80)

    def test_what_automations_hear_of_a_meeting(self):
        moments = zoom_calls.Moments(NOW)
        said = lambda rows, now: [(event, m['title'], m['meeting']) for event, m in moments.look(rows, now)]
        soon = {'id': '123456789', 'name': 'Voice-over  take', 'start': NOW + 60}
        old = {'id': '223456789', 'name': 'Long', 'start': NOW - 90, 'live': True}
        self.assertEqual(said([soon, old], NOW), [], 'what ran before this app did is no news')
        self.assertEqual(said([soon, old], NOW + 61), [('planned', 'Voice-over take', '123456789')])
        self.assertEqual(said([soon, old], NOW + 63), [])
        self.assertEqual(said([{**soon, 'live': True}], NOW + 90), [('started', 'Voice-over take', '123456789'), ('ended', 'Long', '223456789')])
        self.assertEqual(said([{**soon, 'live': True}], NOW + 92), [])
        self.assertEqual(said([soon], NOW + 1800), [('ended', 'Voice-over take', '123456789')])
        self.assertEqual(said([{'id': 'x', 'start': NOW + 1800, 'live': True}, {'id': '123456789'}, 5], NOW + 1801), [])
        moments = zoom_calls.Moments(NOW)
        self.assertEqual(said([soon], NOW + 900), [], 'long past: the bridge was away')
        self.assertEqual(zoom_calls.Moments.data('planned', soon, None)[1]['start'], '2027-01-15T08:01:00+00:00')

    def test_a_running_meeting_is_in_the_list_whenever_it_was_planned(self):
        row = {'id': '123456789', 'name': 'Long', 'start': NOW - 9 * 3600}
        self.assertEqual(zoom_calls.meetings_of([row], NOW), {})
        self.assertIn(MEETING, zoom_calls.meetings_of([{**row, 'live': True}], NOW))
        self.assertEqual(zoom_calls.next_of([{**row, 'live': True}], NOW)[0], MEETING)

    @unittest.skipUnless(HAS_AIOHTTP, 'the bridge needs aiohttp')
    def test_the_bridge_marks_what_runs(self):
        up = [{'id': '1', 'name': 'a', 'start': 5}, {'id': '2', 'name': 'b', 'start': 6}]
        self.assertEqual(bridge.with_running(up, [{'id': '2', 'name': 'b', 'start': 6}, {'id': '3', 'name': 'c', 'start': 1}]),
                         [up[0], {**up[1], 'live': True}, {'id': '3', 'name': 'c', 'start': 1, 'live': True}])

    def test_what_is_no_meeting_is_left_out(self):
        self.assertEqual(zoom_calls.meetings_of([{'id': '../x', 'start': NOW}, {'id': '123456789'}], NOW), {})
        self.assertEqual(zoom_calls.meetings_of(None, NOW), {})

    def test_a_short_or_absent_key_is_no_key(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertIsNone(zoom_calls.key(folder))
            (pathlib.Path(folder) / zoom_calls.KEY_FILE).write_text('short')
            self.assertIsNone(zoom_calls.key(folder))
            (pathlib.Path(folder) / zoom_calls.KEY_FILE).write_text(KEY + '\n')
            self.assertEqual(zoom_calls.key(folder), KEY)


@unittest.skipUnless(HAS_AIOHTTP, 'the app needs aiohttp')
class ACall(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.folder = tempfile.TemporaryDirectory()
        (pathlib.Path(self.folder.name) / zoom_calls.KEY_FILE).write_text(KEY)
        self.live = live_stream.LiveFeed(None, None, lambda entity: False)
        self.cameras = {}
        screen_source.guests['hall'] = self.camera
        app = self.app = types.SimpleNamespace()
        app.live, app.calls = self.live, calls.Calls(new_key=lambda: 'k1')
        app.ha = types.SimpleNamespace(call_events=asyncio.Queue(), fire=self.fire)
        app.zoom = zoom_calls.Zoom(self.live, app.ha.call_events.put_nowait, folder=self.folder.name, clock=lambda: NOW)
        app.call_cameras_off, app.call_relayed, app.call_switches, app.call_without = set(), set(), {}, {}
        app.screens = lambda: [{'id': 'text.hall', 'node': 'hall', 'name': 'Hall', 'area': 'Ground floor'}]
        app.call_direct, app.call_ready, app.sounds = {}, {}, None
        app.told, app.events = [], []
        app.talks = types.SimpleNamespace(link=lambda name, screen, into: setattr(app, 'hall_speaks', into) or 'talktoken')
        app.call_screens = lambda: {'hall': {'screen': {'id': 'text.hall'}, 'name': 'Hall', 'icon': '', 'hears': True, 'speaks': True,
                                             'shows': True, 'films': True, 'online': True, 'quiet': False, 'direct': False, 'ip': ''}}
        app.caps_of_screen = lambda screen: {'echo_cancel': True}
        app.link_base = self.base
        app.picture_turn_of = lambda inbox: 0
        app.transport = app.page_scope = lambda *a: None
        app.page_senders = {'text.hall': types.SimpleNamespace(features=['call', zoom_calls.FEATURE])}
        app.send_auxiliary = self.told
        for name in ('call_ends', 'call_send', 'call_prepare', 'call_switch', 'call_voice_to', 'call_report', 'zoom_room', 'zoom_source', 'zoom_do'):
            setattr(app, name, types.MethodType(getattr(Manager, name), app))
        app.zoom.room = app.zoom_room
        app.signals = signals.Signals(self.fire, app.screens)
        app.signals.add(app.zoom_source())
        self.runner = web.AppRunner(picture_links.web_app(picture_links.Links(), self.live, None, zoom=app.zoom), shutdown_timeout=0.1)
        await self.runner.setup()
        site = web.TCPSite(self.runner, '127.0.0.1', 0)
        await site.start()
        self.url = f'http://127.0.0.1:{site._server.sockets[0].getsockname()[1]}'
        self.session = aiohttp.ClientSession()
        self.got, self.pictures, self.voices = [], [], []

    async def asyncTearDown(self):
        await self.session.close()
        await self.runner.cleanup()
        for source in self.live.sources.values():
            if source.task:
                source.task.cancel()
        del screen_source.guests['hall']
        self.folder.cleanup()

    def camera(self, feed, entity):
        """A screen's camera that never opens a socket; the test publishes its pictures."""
        source = self.cameras[entity] = zoom_calls.MeetingSource(feed, entity)
        return source

    async def base(self, screen):
        return self.url

    async def fire(self, event, data):
        self.app.events.append(event)

    async def told(self, inbox, message, *rest):
        self.app.told.append(message)

    async def bridge(self):
        ws = await self.session.ws_connect(self.url + '/zoom/bridge', headers={zoom_calls.KEY_HEADER: KEY})

        async def read():
            async for message in ws:
                if message.type == aiohttp.WSMsgType.TEXT:
                    self.got.append(json.loads(message.data))
                else:
                    (self.pictures if message.data[0] == 1 else self.voices).append(message.data[1:])
        self.reading = asyncio.create_task(read())
        await ws.send_json({'op': 'meetings', 'list': [{'id': MEETING[5:], 'name': 'Planning', 'start': NOW + 60}]})
        await self.until(lambda: self.app.zoom.ends())
        return ws

    async def until(self, true, seconds=3):
        for _ in range(int(seconds * 100)):
            if true():
                return
            await asyncio.sleep(0.01)
        self.fail('it did not come')

    async def reported(self):
        await self.app.call_report(await asyncio.wait_for(self.app.ha.call_events.get(), 3))

    def finger(self, action, **more):
        return self.app.call_report({'screen': 'hall', 'action': action, **more})

    async def answered(self):
        ws = await self.bridge()
        await self.finger('dial', to=MEETING, video='1')
        await self.until(lambda: self.got)
        await ws.send_json({'op': 'live', 'call': 'k1'})
        await self.reported()
        return ws

    async def test_no_key_no_address_and_a_wrong_key_is_refused(self):
        async with self.session.get(self.url + '/zoom/bridge', headers={zoom_calls.KEY_HEADER: 'x' * 40}) as answer:
            self.assertEqual(answer.status, 403)
        async with self.session.get(self.url + '/zoom/bridge') as answer:
            self.assertEqual(answer.status, 403)
        (pathlib.Path(self.folder.name) / zoom_calls.KEY_FILE).unlink()
        async with self.session.get(self.url + '/zoom/bridge', headers={zoom_calls.KEY_HEADER: ''}) as answer:
            self.assertEqual(answer.status, 404)

    async def test_the_meeting_is_in_the_list_only_while_a_bridge_is_there(self):
        await self.finger('list')
        self.assertEqual(self.app.told[-1]['r'], [])
        ws = await self.bridge()
        await self.finger('list')
        row, = self.app.told[-1]['r']
        self.assertEqual((row['id'], row['a'], row['v']), (MEETING, 1, 1))
        self.assertTrue(row['n'].endswith('Planning'))
        await ws.close()
        await self.until(lambda: not self.app.zoom.ends())

    async def test_a_tile_for_the_next_meeting_dials_it(self):
        await self.bridge()
        await self.finger('dial', to='zoom', video='1')
        self.assertEqual(self.app.calls.of('hall').other('hall'), MEETING)

    async def asks(self, action, **fields):
        """One esp_screens_action, as signal_loop and then call_loop handle it."""
        await self.app.signals.do({'source': 'zoom', 'action': action, **fields})
        while not self.app.ha.call_events.empty():
            await self.app.zoom_do(**self.app.ha.call_events.get_nowait()['zoom'])

    async def test_an_automation_brings_a_screen_in_without_its_microphone_sound_and_camera(self):
        ws = await self.bridge()
        await self.asks('join', **{'meeting': '123 456 789', 'screen': 'Hall'})
        await self.until(lambda: self.got)
        self.assertEqual(self.got[0], {'op': 'join', 'id': MEETING[5:], 'call': 'k1', 'video': False, 'mic': False})
        await ws.send_json({'op': 'live', 'call': 'k1'})
        await self.reported()
        self.assertEqual([(m['s'], m.get('mu')) for m in self.app.told], [('out', 7), ('live', 7)])
        await self.until(lambda: {'op': 'camera', 'on': False} in self.got)
        self.assertNotIn('screen:hall', self.cameras, 'a camera that is off is not read')
        await self.finger('camera', video='1')                 # and a finger turns it on in the call
        await self.until(lambda: self.got[-1] == {'op': 'camera', 'on': True})
        await self.asks('join', **{'screen': 'hall'})           # already in one: it stays
        self.assertEqual(len(self.app.calls.calls), 1)
        await self.asks('leave', **{'screen': 'ground floor'})
        self.assertEqual((self.app.calls.calls, self.app.call_without, self.app.call_cameras_off), ({}, {}, set()))
        # A finger's own call after it starts with everything, as ever.
        self.app.told.clear()
        await self.finger('dial', to=MEETING, video='1')
        self.assertNotIn('mu', self.app.told[0])

    async def test_an_automation_turns_on_what_it_says_and_nothing_by_mistake(self):
        await self.bridge()
        await self.asks('join', **{'meeting': 'next', 'screen': ['hall'], 'speaker': True, 'camera': 'on'})
        self.assertEqual(self.app.told[0]['mu'], zoom_calls.MIC_OFF)
        await self.asks('leave')
        self.app.told.clear()
        for wrong in ({'meeting': '123456789'}, {'screen': 'attic'}, {'screen': 'hall', 'meeting': '987654321'},
                      {'screen': 'hall', 'meeting': 'voice-over'}, {'screen': 'hall', 'microphone': 'maybe'}):
            await self.asks('join', **wrong)
        self.app.page_senders['text.hall'].features = ['call']  # an older firmware would open its microphone
        await self.asks('join', **{'screen': 'hall'})
        self.assertEqual((self.app.told, self.app.calls.calls), ([], {}))

    async def test_who_is_there_and_what_a_finger_asks(self):
        ws = await self.answered()
        self.assertEqual(self.app.told[-1].get('zm'), 1)
        self.app.told.clear()
        people = [{'id': n, 'f': 3, 'n': f'Person\n{n} ' + 'x' * 60} for n in range(1, 71)] + [{'id': 'no', 'f': 1, 'n': 'odd'}]
        await ws.send_json({'op': 'people', 'call': 'k1', 'host': True, 'view': 'speaker', 'list': people})
        await self.until(lambda: len(self.app.told) == 3)
        parts = self.app.told
        self.assertEqual([(m['op'], m['k'], m['h'], m['w'], m['t'], len(m['r']), m['p'], m['more']) for m in parts],
                         [('room', 'k1', 1, 'speaker', 70, 20, 0, 1), ('room', 'k1', 1, 'speaker', 70, 20, 1, 1), ('room', 'k1', 1, 'speaker', 70, 20, 2, 0)])
        self.assertTrue(all(len(json.dumps(m).encode()) < 4096 for m in parts))
        self.assertTrue(parts[0]['r'][0]['n'].startswith('Person 1 x'))
        # People of a call that is over, and a screen without the panel, get nothing.
        self.app.told.clear()
        await ws.send_json({'op': 'people', 'call': 'old', 'host': True, 'view': 'all', 'list': people[:1]})
        self.app.page_senders['text.hall'].features = ['call']
        await ws.send_json({'op': 'people', 'call': 'k1', 'host': True, 'view': 'all', 'list': people[:1]})
        await asyncio.sleep(0.1)
        self.assertEqual(self.app.told, [])

        self.got.clear()
        await self.finger('zoom', key='k1', to='mute 7')
        await self.finger('zoom', key='k1', to='mute_all')
        await self.finger('zoom', key='k1', to='expel 7')
        await self.finger('zoom', key='k1', to='mute seven')
        await self.finger('mic', key='k1', video='0')
        await self.until(lambda: len(self.got) == 3)
        self.assertEqual([(m['op'], m['what'], m['who']) for m in self.got], [('do', 'mute', 7), ('do', 'mute_all', 0), ('do', 'mic', 0)])

    def test_the_bridge_the_app_the_engine_and_the_screen_speak_of_the_same(self):
        engine = (ROOT / 'bridges/zoom/engine.cpp').read_text()
        screen = (ROOT / 'components/smart_display/zoom_people.h').read_text()
        self.assertEqual(re.search(r'enum Flag (\{.*?\})', engine)[1], re.search(r'enum Flag : uint8_t (\{.*?\})', screen)[1])
        self.assertEqual(zoom_calls.DEEDS, bridge.DEEDS)
        for what in zoom_calls.DEEDS:
            self.assertIn(f'what == "{what}"', engine)
        self.assertEqual(bridge.people_of('1 all\n5 3 Eva van den Berg\n6 32 \nodd\n'),
                         (True, 'all', [{'id': 5, 'f': 3, 'n': 'Eva van den Berg'}, {'id': 6, 'f': 32, 'n': ''}]))
        self.assertEqual(bridge.people_of(''), (False, '', []))

    async def test_a_call_from_the_dial_to_the_end(self):
        ws = await self.answered()
        self.assertEqual(self.got[0], {'op': 'join', 'id': MEETING[5:], 'call': 'k1', 'video': True, 'mic': True})
        self.assertEqual([m['s'] for m in self.app.told], ['out', 'live'])
        live = self.app.told[-1]
        self.assertEqual((live['vd'], live['vs'], live['ec']), (1, 0, 1), 'both ends cancel echo: no voice switching')
        await self.until(lambda: {'op': 'camera', 'on': True} in self.got)

        # What Zoom shows and says reaches the stream the screen was given.
        stream = await self.session.get(live['l'] + '?room=800x450')
        await self.until(lambda: self.live.sources['screen:' + MEETING].listeners)
        await ws.send_bytes(b'\x02' + b'\x11\x01' * 320)
        await ws.send_bytes(b'\x01' + zoom_calls.card('Someone'))
        data = b''
        while b'image/jpeg' not in data or b'\x11\x01' * 320 not in data:
            data += await asyncio.wait_for(stream.content.readany(), 3)

        # The screen's voice and camera reach the bridge.
        self.app.hall_speaks(b'\x22\x02' * 320)
        await self.cameras['screen:hall'].picture(zoom_calls.card('Hall'))
        await self.until(lambda: self.pictures and b'\x22\x02' * 320 in self.voices)

        # The camera key: its picture no longer goes up, the voice does.
        await self.finger('camera', video='0')
        await self.until(lambda: self.got[-1] == {'op': 'camera', 'on': False})
        self.voices.clear()
        self.app.hall_speaks(b'\x33\x03' * 320)
        self.live.source('voice:hall').voice(b'\x33\x03' * 320)
        await self.until(lambda: b'\x33\x03' * 320 in self.voices)

        await self.finger('end', key='k1')
        await self.until(lambda: self.got[-1] == {'op': 'leave', 'call': 'k1'})
        self.assertEqual(self.app.told[-1]['s'], 'end')
        self.assertIsNone(self.app.zoom.up)
        self.assertEqual(self.app.events, [calls.STARTED, calls.ANSWERED, calls.ENDED])
        stream.close()

    async def test_a_finger_on_the_picture_reaches_the_bridge_as_a_place_in_it(self):
        await self.answered()
        await self.finger('tap', to='605,400,1210,800', key='k1')
        await self.until(lambda: self.got[-1]['op'] == 'tap')
        self.assertEqual(self.got[-1], {'op': 'tap', 'call': 'k1', 'x': 500, 'y': 500})
        count = len(self.got)
        for beside in ('5,5,1210,800', '605,400', 'a,b,c,d', '1,1,0,0', ''):  # the dark above it, and what is no place
            await self.finger('tap', to=beside, key='k1')
        await asyncio.sleep(0.05)
        self.assertEqual(len(self.got), count)

    def test_a_place_in_the_room_is_one_in_the_picture(self):
        self.assertEqual(zoom_calls.tapped('0,60,1280,840'), (0, 0))
        self.assertEqual(zoom_calls.tapped('1279,779,1280,840'), (999, 998))
        self.assertIsNone(zoom_calls.tapped('640,59,1280,840'))
        self.assertEqual(zoom_calls.tapped('100,0,840,360'), (0, 0))      # dark beside it
        self.assertIsNone(zoom_calls.tapped('99,0,840,360'))

    async def test_a_doorbell_stops_what_goes_to_the_meeting(self):
        await self.answered()
        await self.app.call_send(self.app.calls.door('hall', True))
        await self.until(lambda: self.got[-1] == {'op': 'camera', 'on': False})
        self.assertIsNone(self.app.zoom.up)
        await self.app.call_send(self.app.calls.door('hall', False))
        await self.until(lambda: self.got[-1] == {'op': 'camera', 'on': True})

    async def test_the_meeting_ends_or_the_bridge_goes_and_so_does_the_call(self):
        ws = await self.answered()
        await ws.send_json({'op': 'ended', 'call': 'old', 'why': 'another call'})
        await ws.send_json({'op': 'ended', 'call': 'k1', 'why': 'ended'})
        await self.reported()
        self.assertEqual((self.app.told[-1]['s'], self.app.calls.calls), ('end', {}))
        await self.finger('dial', to=MEETING, video='1')
        await ws.close()
        await self.reported()
        self.assertEqual((self.app.told[-1]['s'], self.app.calls.calls), ('end', {}))
        self.assertIsNone(self.app.zoom.call)

    async def test_a_shared_screen_comes_at_the_size_of_the_glass(self):
        import io
        import live_pictures
        from PIL import Image
        ws = await self.answered()
        stream = await self.session.get(self.app.told[-1]['l'] + '?room=1280x800')
        source = self.live.sources['screen:' + MEETING]

        async def shown(size):
            out = io.BytesIO()
            Image.new('RGB', size, (90, 90, 90)).save(out, 'JPEG')
            data = b''
            for _ in range(20):
                await ws.send_bytes(b'\x01' + out.getvalue())
                data += await asyncio.wait_for(stream.content.readany(), 3)
                at = data.rfind(b'\xff\xd8')
                if at >= 0 and live_pictures.jpeg_size(data[at:]) == size:
                    return True
                await asyncio.sleep(0.1)
        self.assertTrue(await shown((1280, 720)))
        self.assertTrue(source.sharp)
        self.assertTrue(await shown((640, 360)))
        self.assertFalse(source.sharp)
        stream.close()

    async def test_nobody_films_the_name_shows(self):
        ws = await self.answered()
        await ws.send_json({'op': 'speaker', 'call': 'k1', 'name': 'Someone'})
        source = self.live.sources['screen:' + MEETING]
        source.start()
        await self.until(lambda: source.frame is not None and source.frame.jpeg, 4)
        import live_pictures
        self.assertEqual(live_pictures.jpeg_size(source.frame.jpeg), zoom_calls.ROOM, 'the screen takes it as it is')


if __name__ == '__main__':
    unittest.main()
