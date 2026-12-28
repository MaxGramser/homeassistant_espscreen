"""The button tile (screen.button, docs/BUTTON.md): what the app keeps of it (button.validate), what a screen is sent
(button.wire, core.state_message), what a screen without buttons gets instead (button.for_screen), its pages by id in the
page document and by number flat, and the action a press runs (Manager.answer_button)."""
import asyncio
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import button  # noqa: E402
import core  # noqa: E402
from layout_migrations import migrate_legacy  # noqa: E402
from page_layout import compile_tiles  # noqa: E402

MOVIE = {'tap': {'action': 'scene.turn_on', 'target': 'scene.movie', 'page': 2}, 'hold': {'local': 'standby'},
         'ask': True, 'color': 'deep-orange', 'align': 'left', 'size': 'xl', 'icon_size': 'l'}


def layout(options, name='Movie'):
    return {'title': 'x', 'tiles': [{'entity': 'screen.button', 'name': name, 'slot': 0, 'options': options},
                                    {'entity': 'light.desk', 'name': '', 'slot': 7}]}


class Kept(unittest.TestCase):
    def test_a_button_keeps_its_presses_colour_and_place(self):
        tile = core.validate_layout(layout({'icon': 'movie-open', 'button': MOVIE}))['tiles'][0]
        self.assertEqual(tile['options']['button'], MOVIE)

    def test_what_a_button_cannot_be(self):
        for wrong in ({}, {'tap': {}}, {'tap': {'page': 99}}, {'tap': {'local': 'reboot'}}, {'tap': {'page': 1, 'local': 'back'}},
                      {'tap': {'action': 'Not an action'}}, {'tap': {'action': 'light.turn_on', 'data': {'entity_id': 'light.x'}}},
                      {'tap': {'target': 'light.x'}}, {'tap': {'page': 1}, 'color': 'chartreuse'}, {'tap': {'page': 1}, 'align': 'up'}, {'tap': {'page': 1}, 'size': 'huge'},
                      {'tap': {'page': 1}, 'size': 3}, {'tap': {'page': 1}, 'icon_size': 'xl'},
                      {'tap': {'page': 1}, 'ask': 'yes'}):
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                core.validate_layout(layout({'icon': 'power', 'button': wrong}))

    def test_a_button_shows_something(self):
        with self.assertRaises(ValueError):
            core.validate_layout(layout({'button': {'tap': {'page': 1}}}, name=''))
        core.validate_layout(layout({'button': {'tap': {'page': 1}}, 'sub': 'text:Hall'}, name=''))
        core.validate_layout(layout({'button': {'tap': {'page': 1}}, 'icon': 'power'}, name=''))


def one(entity, options, slot=0, stored=False):
    """One tile of any kind, as the app keeps it."""
    return core.validate_layout({'title': 'x', 'tiles': [{'entity': entity, 'name': '', 'slot': slot, 'options': options}]}, stored=stored)['tiles'][0]


class OnAnyTile(unittest.TestCase):
    """The same presses in the same option on a tile that is no button (docs/BUTTON.md, "On any other tile")."""
    PRESSES = {'tap': {'page': 2}, 'hold': {'action': 'scene.turn_on', 'target': 'scene.movie'}, 'ask': True}

    def test_every_kind_of_tile_takes_a_tap_and_a_hold(self):
        for entity in ('light.desk', 'sensor.outside', 'climate.living', 'media_player.tv', 'camera.door', 'lock.front', 'cover.blind',
                       'weather.home', 'calendar.home', 'todo.shopping', 'vacuum.robot', 'automation.night', 'screen.clock',
                       'screen.settings', 'screen.map', 'screen.energy', 'screen.energy_today', 'screen.call', 'plugin:washer.tile'):
            with self.subTest(entity=entity):
                self.assertEqual(one(entity, {'button': self.PRESSES})['options']['button'], self.PRESSES)
                self.assertEqual(one(entity, {'button': {'hold': {'local': 'home'}}})['options']['button'], {'hold': {'local': 'home'}})

    def test_the_tiles_own_is_a_choice_where_it_has_one(self):
        for local in button.TILE_LOCALS:
            self.assertEqual(one('light.desk', {'button': {'hold': {'local': local}}})['options']['button'], {'hold': {'local': local}})
        for entity in ('screen.clock', 'plugin:washer.tile'):
            one(entity, {'button': {'tap': {'local': 'none'}}})
            for local in ('card', 'toggle'):
                with self.subTest(entity=entity, local=local), self.assertRaises(ValueError):
                    one(entity, {'button': {'tap': {'local': local}}})
        # A button has no card and no switch of its own.
        for local in button.TILE_LOCALS:
            with self.subTest(local=local), self.assertRaises(ValueError):
                core.validate_layout(layout({'icon': 'power', 'button': {'tap': {'local': local}}}))

    def test_what_it_cannot_be(self):
        for wrong in ({}, None, {'ask': True}, {'tap': {}}, {'tap': {'page': 99}}, {'tap': {'page': 1}, 'color': 'red'}, {'tap': {'page': 1}, 'size': 'l'},
                      {'tap': {'local': 'card', 'page': 1}}, {'tap': {'local': 'toggle', 'action': 'light.turn_on'}}, {'hold': {'local': 'reboot'}}):
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                one('light.desk', {'button': wrong})
        for entity in ('screen.page_2', 'screen.nightstand'):
            with self.subTest(entity=entity), self.assertRaises(ValueError):
                one(entity, {'button': {'tap': {'local': 'home'}}})

    def test_a_tap_takes_the_place_of_the_tiles_own_and_a_hold_does_not(self):
        action = {'action': 'light.turn_on', 'data': {'brightness_pct': 30}}
        self.assertEqual(one('light.desk', {'tap': 'action', 'action': action, 'button': {'tap': {'page': 2}}})['options'], {'button': {'tap': {'page': 2}}})
        self.assertEqual(one('light.desk', {'tap': 'action', 'action': action, 'button': {'hold': {'page': 2}}})['options'],
                         {'tap': 'action', 'action': action, 'button': {'hold': {'page': 2}}})
        # Asking first is the tap's.
        self.assertEqual(one('light.desk', {'button': {'hold': {'page': 2}, 'ask': True}})['options']['button'], {'hold': {'page': 2}})
        self.assertEqual(one('light.desk', {'button': {'tap': {'local': 'none'}, 'ask': True}})['options']['button'], {'tap': {'local': 'none'}})

    def test_the_screen_gets_them_in_the_buttons_words(self):
        for entity in ('light.desk', 'sensor.outside', 'screen.clock', 'screen.map'):
            with self.subTest(entity=entity):
                options = core.state_message(0, one(entity, {'button': self.PRESSES}, slot=7), {'state': 'on', 'attributes': {}})['o']
                self.assertEqual((options['bt'], options['bh'], options['bk'], options['ask']), ('p2', 'e', '7', True))
                self.assertFalse({'button', 'kc', 'al', 'ts', 'act'} & set(options))
        held = core.state_message(0, one('light.desk', {'button': {'hold': {'local': 'none'}}}), {'state': 'on', 'attributes': {}})['o']
        self.assertEqual((held.get('bt'), held['bh']), (None, 'none'))

    def test_a_tile_without_one_is_sent_as_before(self):
        for entity in ('light.desk', 'screen.clock'):
            for options in ({}, {'tap': 'none'}):
                sent = core.state_message(0, one(entity, options), {'state': 'on', 'attributes': {}}).get('o') or {}
                self.assertFalse({'bt', 'bh', 'bk', 'ask', 'button'} & set(sent), entity)

    def test_an_older_screen_gets_the_nearest_it_can_do(self):
        def tap(press, ask=False, entity='light.desk', **options):
            tile = {'entity': entity, 'name': '', 'slot': 0, 'options': {**options, 'button': {'tap': press, **({'ask': True} if ask else {})}}}
            old = button.for_screen(tile, frozenset({'button'}))
            self.assertIn('button', tile['options'])   # the stored tile is left alone
            self.assertNotIn('button', old['options'])
            self.assertIs(button.for_screen(tile, frozenset({'button', 'tile_press'})), tile)
            self.assertIs(button.for_screen(tile, None), tile)
            return {k: v for k, v in old['options'].items() if k in ('tap', 'action')}
        self.assertEqual(tap({'action': 'light.turn_on', 'target': 'light.desk', 'data': {'brightness_pct': 30}}),
                         {'tap': 'action', 'action': {'action': 'light.turn_on', 'data': {'brightness_pct': 30}}})
        self.assertEqual(tap({'local': 'toggle'}), {'tap': 'toggle'})
        self.assertEqual(tap({'local': 'none'}), {'tap': 'none'})
        # Never the tile's usual tap, which could switch what nobody meant to: its card.
        for press, ask in (({'page': 2}, False), ({'local': 'home'}, False), ({'local': 'card'}, False), ({'local': 'toggle'}, True),
                           ({'action': 'scene.turn_on', 'target': 'scene.movie'}, False), ({'action': 'light.turn_on', 'target': 'light.desk'}, True),
                           ({'action': 'light.turn_on', 'target': 'light.desk', 'page': 2}, False),
                           ({'action': 'light.turn_on', 'target': 'light.desk', 'data': {f'f{n}': 1 for n in range(12)}}, False)):
            with self.subTest(press=press, ask=ask):
                self.assertEqual(tap(press, ask), {'tap': 'detail'})
        self.assertEqual(tap({'page': 2}, entity='screen.clock'), {})
        held = {'entity': 'light.desk', 'name': '', 'slot': 0, 'options': {'tap': 'toggle', 'button': {'hold': {'page': 2}}}}
        self.assertEqual(button.for_screen(held, frozenset())['options'], {'tap': 'toggle'})
        plain = {'entity': 'light.desk', 'name': '', 'slot': 0, 'options': {'tap': 'toggle'}}
        self.assertIs(button.for_screen(plain, frozenset()), plain)

    def test_its_pages_go_by_id_in_the_document(self):
        grid = core.Grid(2, 3)
        flat = {'title': 'x', 'page_titles': ['Home', 'Heating'], 'tiles': [
            {'entity': 'sensor.outside', 'name': '', 'slot': 0, 'options': {'button': {'tap': {'page': 2}, 'hold': {'page': 1}}}},
            {'entity': 'light.desk', 'name': '', 'slot': 6}]}
        record = migrate_legacy(flat, grid)
        ids = [page['id'] for page in record['layout']['pages']]
        stored = record['layout']['pages'][0]['tiles'][0]['interaction']['button']
        self.assertEqual((stored['tap']['page'], stored['hold']['page']), (ids[1], ids[0]))
        self.assertEqual(compile_tiles(record['layout'], grid)[0]['options']['button'], {'tap': {'page': 2}, 'hold': {'page': 1}})

    def test_its_own_switch_needs_one_in_home_assistant(self):
        import ha_catalogue
        tile = one('sensor.outside', {'button': {'hold': {'local': 'toggle'}}})
        self.assertTrue(button.toggles(tile))
        caps = {'toggle': False, 'inline': False, 'controls': [], 'displays': ['standard']}
        self.assertEqual(ha_catalogue.unsupported(tile, None, caps)[0], 'button')
        self.assertFalse(ha_catalogue.unsupported(tile, None, {**caps, 'toggle': True}))
        self.assertFalse(ha_catalogue.unsupported(one('sensor.outside', {'button': {'hold': {'page': 1}}}), None, caps))

    def test_a_tap_named_in_an_event_takes_its_place(self):
        from core.tile_events import tile_options
        had = {'button': {'tap': {'page': 2}, 'hold': {'local': 'home'}}}
        self.assertEqual(tile_options({'tap': 'toggle'}, had, 'light.desk'), {'tap': 'toggle', 'button': {'hold': {'local': 'home'}}})
        self.assertEqual(tile_options({'tap': 'toggle'}, {'button': {'tap': {'page': 2}}}, 'light.desk'), {'tap': 'toggle'})
        self.assertEqual(tile_options({'color': 'blue'}, had, 'light.desk')['button'], had['button'])
        self.assertEqual(tile_options({'button': '{"tap": {"page": 1}}'}, None, 'light.desk'), {'button': {'tap': {'page': 1}}})


class Sent(unittest.TestCase):
    def test_the_screen_gets_its_presses_in_words(self):
        tile = core.validate_layout(layout({'icon': 'movie-open', 'button': MOVIE}))['tiles'][0]
        message = core.state_message(0, tile, {})
        self.assertEqual(message['o']['bt'], 'e+p2')
        self.assertEqual(message['o']['bh'], 'standby')
        self.assertEqual(message['o']['bk'], '0')
        self.assertTrue(message['o']['ask'])
        self.assertEqual(message['o']['kc'], 0xFF6F22)
        self.assertEqual(message['o']['al'], 'left')
        self.assertEqual(message['o']['ts'], 'xl')
        self.assertEqual(message['o']['is'], 'l')
        self.assertNotIn('button', message['o'])
        self.assertEqual(message['name'], 'Movie')

    def test_a_screen_without_buttons_gets_the_go_to_page_tile(self):
        only_page = {'entity': 'screen.button', 'name': 'Hall', 'slot': 0, 'options': {'button': {'tap': {'page': 3}}, 'icon': 'door-open'}}
        self.assertEqual(button.for_screen(only_page, frozenset())['entity'], 'screen.page_3')
        self.assertIs(button.for_screen(only_page, frozenset({'button'})), only_page)
        self.assertIs(button.for_screen(only_page, None), only_page)
        scene = {'entity': 'screen.button', 'name': 'Movie', 'slot': 0, 'options': {'button': MOVIE}}
        old = button.for_screen(scene, frozenset())
        self.assertEqual((old['entity'], old['options']['tap']), ('screen.page_1', 'none'))
        self.assertNotIn('button', old['options'])


class Pages(unittest.TestCase):
    def test_a_button_names_its_pages_by_id_in_the_document(self):
        grid = core.Grid(2, 3)
        flat = layout({'icon': 'movie-open', 'button': MOVIE})
        flat['page_titles'] = ['Home', 'Cinema']
        flat['tiles'].append({'entity': 'light.desk', 'name': '', 'slot': 6})
        record = migrate_legacy(flat, grid)
        page_ids = [page['id'] for page in record['layout']['pages']]
        stored = next(t for p in record['layout']['pages'] for t in p['tiles'] if t['content'] == {'kind': 'builtin', 'name': 'button'})
        self.assertEqual(stored['interaction']['button']['tap']['page'], page_ids[1])
        compiled = compile_tiles(record['layout'], grid)
        self.assertEqual(compiled[0]['options']['button']['tap']['page'], 2)


class Pressed(unittest.TestCase):
    def test_a_press_runs_its_action_on_its_entity(self):
        from manager import Manager
        calls = []

        class HA:
            async def call_service(self, domain, service, data):
                calls.append((domain, service, data))

        class Sender:
            session = 's1'

        kept = {'text.inbox': core.validate_layout(layout({'icon': 'movie-open', 'button': MOVIE}))}
        Kept = type('Kept', (Manager,), {'layouts': kept})
        manager = Kept.__new__(Kept)
        manager.ha = HA()
        manager.aliases = {}
        manager.page_senders = {'text.inbox': Sender()}
        manager.screen = lambda inbox: {'name': 'Kitchen'} if inbox == 'text.inbox' else None
        run = lambda request: asyncio.run(manager.answer_button(request))
        run({'inbox': 'text.inbox', 'session': 's1', 'key': '0', 'press': 'tap'})
        self.assertEqual(calls, [('scene', 'turn_on', {'entity_id': 'scene.movie'})])
        # The hold is the screen's own; a stale session, another tile or a made-up press runs nothing.
        for request in ({'press': 'hold', 'key': '0', 'session': 's1'}, {'press': 'tap', 'key': '0', 'session': 'old'},
                        {'press': 'tap', 'key': '7', 'session': 's1'}, {'press': 'twice', 'key': '0', 'session': 's1'}):
            run({'inbox': 'text.inbox', **request})
        self.assertEqual(len(calls), 1)
        # Any other tile with a press of its own runs it the same way, by its own slot.
        kept['text.inbox'] = core.validate_layout({'title': 'x', 'tiles': [
            {'entity': 'sensor.outside', 'name': '', 'slot': 3, 'options': {'button': {'hold': {'action': 'light.toggle', 'target': 'light.desk'}}}}]})
        run({'inbox': 'text.inbox', 'session': 's1', 'key': '3', 'press': 'tap'})
        self.assertEqual(len(calls), 1)
        run({'inbox': 'text.inbox', 'session': 's1', 'key': '3', 'press': 'hold'})
        self.assertEqual(calls[1:], [('light', 'toggle', {'entity_id': 'light.desk'})])


if __name__ == '__main__':
    unittest.main()


class Photo(unittest.TestCase):
    """A button's own photo (button_images.py): kept once, drawn for a key's face with its words' place darkened until
    white words read there at 4.5:1, asked for as a tile's picture, and nothing for a screen without its image."""

    def photo(self, colour=(250, 250, 245), size=(800, 500)):
        import io
        from PIL import Image
        out = io.BytesIO()
        Image.new('RGB', size, colour).save(out, 'PNG')
        return out.getvalue()

    def test_a_photo_is_kept_once_and_its_words_read_on_it(self):
        import tempfile
        import button_images
        with tempfile.TemporaryDirectory() as tmp:
            store = button_images.ButtonImages(tmp)
            first = store.add(self.photo())
            self.assertEqual(store.add(self.photo()), first)
            self.assertEqual([m['id'] for m in store.list()], [first])
            for align in ('center', 'left', 'right'):
                placed = store.for_place(first, 240, 120, align)
                self.assertEqual(placed.size, (240, 120))
                box = (120, 60) if align == 'center' else (40, 60) if align == 'left' else (200, 60)
                r, g, b = placed.getpixel(box)
                lum = sum(w * button_images._linear(c) for w, c in zip((0.2126, 0.7152, 0.0722), (r, g, b)))
                self.assertGreaterEqual(1.05 / (lum + 0.05), 4.5, f'white words on {align}')
            # A dark photo is left as it is.
            dark = store.add(self.photo((20, 30, 40)))
            self.assertEqual(store.for_place(dark, 100, 60).getpixel((50, 30)), (20, 30, 40))
            store.remove(first)
            self.assertIsNone(store.raw(first))
            with self.assertRaises(ValueError):
                store.add(b'no picture')

    def test_a_button_with_a_photo_is_a_pictured_tile(self):
        import picture_sources
        tile = {'entity': 'screen.button', 'options': {'button': {'tap': {'page': 1}, 'image': '0123456789abcdef'}}}
        self.assertTrue(picture_sources.Sources(None, None).pictured(tile))
        self.assertFalse(picture_sources.Sources(None, None).pictured({'entity': 'screen.button', 'options': {'button': {'tap': {'page': 1}}}}))
        message = core.state_message(0, core.validate_layout(layout({'icon': 'power', 'button': {'tap': {'page': 1}, 'image': '0123456789abcdef'}}))['tiles'][0], {})
        self.assertEqual(message['o']['bi'], '0123456789abcdef')
        with self.assertRaises(ValueError):
            core.validate_layout(layout({'icon': 'power', 'button': {'tap': {'page': 1}, 'image': '../../etc'}}))
