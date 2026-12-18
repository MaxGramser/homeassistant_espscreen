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

    def test_no_other_tile_takes_a_button(self):
        with self.assertRaises(ValueError):
            core.validate_layout({'title': 'x', 'tiles': [{'entity': 'light.desk', 'name': '', 'slot': 0, 'options': {'button': {'tap': {'page': 1}}}}]})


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
        import server
        calls = []

        class HA:
            async def call_service(self, domain, service, data):
                calls.append((domain, service, data))

        class Sender:
            session = 's1'

        kept = {'text.inbox': core.validate_layout(layout({'icon': 'movie-open', 'button': MOVIE}))}
        Manager = type('Manager', (server.Manager,), {'layouts': kept})
        manager = Manager.__new__(Manager)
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
