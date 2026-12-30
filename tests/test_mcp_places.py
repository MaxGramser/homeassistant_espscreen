"""The console and the sidebar over MCP (screen_manager/app/mcp_server/seats.py, seated.py, ideas.py): as large as the firmware and the
editor make them, side by side, and still whole after tiles come, go and change places."""
import json
from pathlib import Path
import re
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mcp_tools import Case
from mcp_server.seats import COLUMN_MM, CONSOLE_MM, SLOT_MM, SLOTS, WIDE_MM, Glass
import core

ROOT = Path(__file__).resolve().parents[1]
BOTH = [{'place': 'console', 'tiles': ['climate.living', 'media_player.living', 'light.kitchen_ceiling']},
        {'place': 'sidebar', 'tiles': ['screen.clock', 'weather.home', 'calendar.family']}]


class TheRule(unittest.TestCase):
    def test_the_same_numbers_as_the_firmware_and_the_editor(self):
        glass = (ROOT / 'components/smart_display/spot_rule.h').read_text()
        editor = (ROOT / 'web/src/model/places.ts').read_text()
        for number in (SLOT_MM, CONSOLE_MM, SLOTS, WIDE_MM, COLUMN_MM):
            for text in (glass, editor):
                self.assertRegex(text, rf'\b{number}\b')

    def test_every_board(self):
        """(rows of the console, columns of the sidebar, instruments alone, instruments beside the sidebar); two pages, so a page bar."""
        expected = {'jc8012p4a1': (2, 2, 4, 3), 'reterminald1001': (2, 2, 4, 3), 'waveshare7': (2, 2, 4, 2), 'guition': (2, 0, 2, 2), 'tab5': (2, 0, 3, 3),
                    'waveshare43': (0, 0, 3, 3), 'wt32sc01': (0, 0, 2, 2), 'waveshare5': (2, 0, 3, 3)}
        for board, wanted in expected.items():
            shape = core.SHAPES[board]
            glass, grid = Glass(shape, draws=True), core.Grid(shape['columns'], shape['rows'])
            side = glass.columns(grid)
            self.assertEqual((glass.rows(grid, True), side, glass.slots(grid, grid.columns), glass.slots(grid, grid.columns - side)), wanted, board)
        shape = core.SHAPES['waveshare43']
        self.assertEqual(Glass(shape, draws=True).rows(core.Grid(3, 3), False), 2)       # one page: no bar
        self.assertEqual(Glass(shape, foot=None, draws=True).rows(core.Grid(3, 3), True), 2)   # the bar is off
        self.assertEqual(Glass(shape).rows(core.Grid(3, 3), False), 0)                   # a board without them


class Places(Case):
    def blocks(self, page=1):
        return {one['place']: tuple(one[key] for key in ('row', 'column', 'columns', 'rows')) for one in self.t.page('kitchen', page)['sections'] if 'place' in one}

    def seats(self, place, page=1):
        return [tile['entity'] for tile in self.t.page('kitchen', page)['tiles'] if tile.get('section') == place]

    def map(self, page=1):
        return self.t.page('kitchen', page)['map']['rows']

    def test_both_on_one_page(self):
        self.call('add_page', screen='kitchen', title='Home', tiles=['light.hall', 'scene.movie'], sections=BOTH)
        self.assertEqual(self.blocks(), {'console': (1, 3, 3, 2), 'sidebar': (1, 1, 2, 5)})
        self.assertEqual(self.map()[:2], ['A A B C D', 'E E - - -'])
        tiles = self.tiles('kitchen')
        self.assertEqual([tiles[one]['size'] for one in ('climate.living', 'screen.clock', 'weather.home', 'calendar.family')], ['single', 'wide', 'square', 'square'])
        self.assertNotIn('controls', tiles['climate.living'])   # the instrument is its own control
        self.assertGreater(tiles['light.hall']['row'], 2)

    def test_one_after_the_other(self):
        self.call('add_page', screen='kitchen', title='Home', tiles=['climate.living', 'media_player.living', 'light.hall', 'weather.home', 'calendar.family'])
        self.call('set_section', screen='kitchen', page=1, place='console')
        self.assertEqual(self.blocks(), {'console': (1, 1, 5, 2)})
        answer = self.call('set_section', screen='kitchen', page=1, place='sidebar')
        self.assertEqual(self.blocks(), {'console': (1, 3, 3, 2), 'sidebar': (1, 1, 2, 5)})
        self.assertEqual(self.seats('sidebar'), ['screen.clock', 'weather.home', 'calendar.family'])
        self.assertIn('starts with the clock', ' '.join(answer.data['notes']))
        self.call('remove_section', screen='kitchen', page=1, section='sidebar')
        self.assertEqual(self.blocks(), {'console': (1, 1, 5, 2)})
        self.assertEqual(len(self.t.page('kitchen')['tiles']) + sum(len(self.t.page('kitchen', n + 2)['tiles']) for n in range(len(self.call('read_screen', screen='kitchen').data['pages']) - 1)), 6)

    def test_every_word_for_it(self):
        for word in ('sidebar', 'widgets', 'widget column', 'Side bar'):
            self.call('add_page', screen='kitchen', title=word, sections=[{'place': word, 'tiles': ['screen.clock']}])
            self.call('add_tiles', screen='kitchen', page=word, section='widgets', tiles=['weather.home'])
            self.assertEqual(len([one for one in self.t.page('kitchen', word)['tiles'] if one['section'] == 'sidebar']), 2)

    def test_what_does_not_belong(self):
        self.call('add_page', screen='kitchen', title='Home', sections=BOTH)
        self.assertIn('sidebar does take it', self.refused('does not belong in the console', 'add_tiles', screen='kitchen', page=1, section='console', tiles=['sensor.outside']))
        self.refused('does not belong in the sidebar', 'add_tiles', screen='kitchen', page=1, section='sidebar', tiles=['light.hall'])
        self.refused('holds 3 things', 'add_tiles', screen='kitchen', page=1, section='console', tiles=['light.hall'])
        self.refused('too narrow', 'add_page', screen='hall', sections=[BOTH[1]])
        self.refused('too narrow', 'add_page', screen='hall', tiles=['light.hall', 'scene.movie', 'sensor.outside', 'person.alex'], sections=[BOTH[1]])   # not: use more pages
        self.refused('has a console already', 'set_section', screen='kitchen', page=1, place='console')
        self.refused('no memory', 'add_page', screen='attic', sections=[BOTH[0]])

    def test_a_place_closes_up(self):
        self.call('add_page', screen='kitchen', title='Home', tiles=['light.hall'], sections=BOTH)
        self.call('move_tiles', screen='kitchen', tiles=[{'tile': 'media_player.living', 'row': 5, 'column': 5}])
        self.assertEqual(self.places('kitchen')['light.kitchen_ceiling'], (1, 4))
        self.call('move_tiles', screen='kitchen', tiles=[{'tile': 'light.hall', 'section': 'console'}])
        self.assertEqual(self.seats('console'), ['climate.living', 'light.kitchen_ceiling', 'light.hall'])
        self.call('move_tiles', screen='kitchen', tiles=[{'tile': 'light.hall', 'swap_with': 'climate.living'}])
        self.assertEqual(self.seats('console'), ['light.hall', 'light.kitchen_ceiling', 'climate.living'])
        said = self.call('remove_tiles', screen='kitchen', tiles=['light.hall', 'light.kitchen_ceiling', 'climate.living']).data['notes']
        self.assertIn('console was empty', ' '.join(said))
        self.assertEqual(list(self.blocks()), ['sidebar'])

    def test_a_size_of_ones_own(self):
        """A place has the size of the glass; the rows of the sidebar's tiles are to choose."""
        said = self.call('add_page', screen='kitchen', title='Home', sections=[{**BOTH[1], 'columns': 1, 'rows': 3}]).data['notes']
        self.assertIn('did nothing', ' '.join(said))
        self.call('update_tiles', screen='kitchen', tiles=[{'tile': 'calendar.family', 'size': '2x3'}])
        self.assertEqual(self.tiles('kitchen')['calendar.family']['size'], '2x3')
        self.assertEqual(self.tiles('kitchen')['weather.home']['size'], 'wide')

    def test_a_page_of_the_version_before(self):
        """0.4.136 made a sidebar one column wide and a console one row high; tidying the page gives both their own size."""
        self.call('add_page', screen='kitchen', title='Home', tiles=['light.hall'], sections=BOTH[1:])
        layout = json.loads(json.dumps(self.t.layout('kitchen')['layout']))
        page = layout['pages'][0]
        page['sections'][0]['placement']['columns'] = 1
        for tile in page['tiles']:
            tile['placement'].update(columns=1, rows=1)
            tile['appearance'].pop('presentation', None)
        from page_layout import FORMAT
        self.t.manager.save_pages('text.kitchen', {'format': FORMAT, 'layout': layout, 'revision': self.t.layout('kitchen')['revision']})
        self.assertEqual(self.blocks()['sidebar'], (1, 1, 1, 5))
        self.call('arrange_page', screen='kitchen', page=1)
        self.assertEqual(self.blocks()['sidebar'], (1, 1, 2, 5))
        self.assertEqual(self.tiles('kitchen')['calendar.family']['size'], 'square')

    def test_grouped_and_copied(self):
        self.call('add_page', screen='kitchen', title='Home', tiles=['light.hall', 'light.kitchen_counter', 'sensor.outside'], sections=BOTH)
        self.call('arrange_page', screen='kitchen', page=1, group_by='kind')
        self.assertEqual(self.blocks(), {'console': (1, 3, 3, 2), 'sidebar': (1, 1, 2, 5)})
        self.call('copy_page', screen='kitchen', page=1)
        self.assertEqual(self.blocks(2), self.blocks())
        said = ' '.join(self.call('copy_page', screen='kitchen', page=1, to_screen='hall').data['notes'])
        self.assertIn('no room for the sidebar', said)

    def test_what_a_screen_can(self):
        can = {one['name']: one['can_draw'] for one in self.call('list_screens').data['screens']}
        self.assertEqual((can['Kitchen']['console'], can['Kitchen']['sidebar']), ('up to 4 things', True))
        self.assertEqual((can['Hall']['console'], can['Hall']['sidebar']), ('up to 2 things', False))
        self.assertEqual((can['Attic']['console'], can['Attic']['sidebar']), (False, False))

    def test_a_small_tile_with_a_slider_stays_small(self):
        """A tile the editor made one cell keeps its slider for when it grows again: reading and writing back leaves it."""
        self.call('add_page', screen='kitchen', title='Home', tiles=[{'entity': 'light.kitchen_ceiling', 'size': 'wide', 'controls': 'brightness'}])
        self.call('update_tiles', screen='kitchen', tiles=[{'tile': 'light.kitchen_ceiling', 'size': 'single'}])
        self.assertEqual(self.tiles('kitchen')['light.kitchen_ceiling']['size'], 'single')
        self.assertIn('Nothing changed', self.call('write_screen', screen='kitchen', pages=self.call('read_screen', screen='kitchen').data['pages']).said)


class Ideas(Case):
    def of(self, **page):
        return self.call('add_page', screen=page.pop('screen', 'kitchen'), title='P', **page).data['pages'][0].get('ideas', [])

    def test_offered_where_it_fits(self):
        console, = self.of(tiles=['climate.living', 'media_player.living', 'light.hall'])
        self.assertRegex(console, r'thermostat.*console.*Offer it in one sentence, once.*unasked')
        sidebar, = self.of(tiles=['weather.home', 'calendar.family', 'scene.movie'])
        self.assertIn('sidebar', sidebar)
        self.assertEqual(len(self.of(tiles=['weather.home', 'calendar.family', 'climate.living', 'media_player.living'])), 2)

    def test_not_always(self):
        self.assertEqual(self.of(tiles=['light.hall', 'light.kitchen_ceiling', 'light.kitchen_counter']), [])   # lamps alone
        self.assertEqual(self.of(tiles=['weather.home', 'light.hall']), [])                                      # one thing to read
        self.assertEqual(self.of(sections=BOTH), [])                                                             # it has them
        self.assertEqual(self.of(screen='hall', tiles=['weather.home', 'calendar.family']), [])                  # no room for a sidebar
        self.assertEqual(self.of(screen='hall', tiles=['climate.living', 'media_player.living', 'light.hall', 'scene.movie', 'sensor.outside', 'person.alex']), [])   # a tile would leave the page

    def test_a_change_elsewhere_says_nothing(self):
        self.of(tiles=['weather.home', 'calendar.family'])
        self.assertNotIn('ideas', self.call('add_tiles', screen='kitchen', page=1, tiles=['scene.movie']).data['pages'][0])
        self.assertEqual(len(self.t.page('kitchen')['ideas']), 1)   # reading the page does

    def test_what_is_offered_works(self):
        self.of(tiles=['climate.living', 'media_player.living', 'light.hall'])
        idea = self.t.page('kitchen')['ideas'][0]
        self.call('set_section', screen='kitchen', page=1, place=re.search(r'"place": "(\w+)"', idea)[1])
        self.assertNotIn('ideas', self.t.page('kitchen'))


if __name__ == '__main__':
    unittest.main()
