"""Sections on a page (docs/PAGES.md "Sections"): what the add-on sends a screen that draws them, and that a layout
without sections reaches every screen exactly as before (the same messages, the same revision)."""
from copy import deepcopy
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
from core import Grid  # noqa: E402
import page_delivery  # noqa: E402
from page_layout import FORMAT, LayoutError, compile_tiles, flattened, grown, section_of, tiles_in, validate_document, without_sections  # noqa: E402
from layout_store import LayoutStore  # noqa: E402

CASES = {case['name']: case for case in json.loads((ROOT / 'tests/fixtures/page-conformance.json').read_text())}
SECTIONED = CASES["a section's tiles are its page's own, in its block"]
# The same page as sections first kept it on dev (2026-11-15, never released): each section holding its own tiles,
# placed from its block's corner.
NESTED = CASES["a section that holds tiles of its own, the first form of sections, is refused"]
REGION = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)


def record_of(case):
    return {'format': FORMAT, 'sourceGrid': dict(case['grid']), 'layout': deepcopy(case['document']), 'revision': 'r1'}


def prepared(record, sections, sums=None):
    grid = Grid(**record['sourceGrid'])
    tiles = compile_tiles(record['layout'], grid)
    values = [{'v': 2, 'op': 'state', 'i': i, 'state': 'on', 'o': {}} for i, _ in enumerate(tiles)]
    bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
    return page_delivery.prepare('text.screen', record, REGION, values, bars, (), sections, sums)


def placed(*places, tiles=()):
    """A page of 5 x 4 with a console and a widget column beside a titled section."""
    blocks = {'widgets': {'row': 0, 'column': 0, 'columns': 2, 'rows': 4}, 'console': {'row': 0, 'column': 2, 'columns': 3, 'rows': 1}}
    page = {'id': '00000000000000a1', 'navigation': {'excludeFromPagination': False}, 'topbar': {'leading': [], 'title': {'source': 'screen'}, 'trailing': []},
            'tiles': list(tiles), 'sections': [{'id': 'i_00000000000000b0', 'title': 'Lights', 'placement': {'row': 2, 'column': 2, 'columns': 3, 'rows': 2}},
                                               *({'id': f'i_00000000000000b{i}', 'place': place, 'placement': blocks[place]} for i, place in enumerate(places, 1))]}
    return {'title': 'Home', 'homePageId': '00000000000000a1', 'pages': [page]}


class Places(unittest.TestCase):
    """The console and the widget column of a page (docs/PAGES.md "The console and the widget column")."""
    GRID = Grid(5, 4)

    def refused(self, change):
        document = placed('widgets', 'console')
        change(document['pages'][0]['sections'])
        with self.assertRaises(LayoutError):
            validate_document(document, self.GRID)

    def test_a_page_holds_one_of_each_where_it_belongs(self):
        validate_document(placed('widgets', 'console'), self.GRID)
        self.refused(lambda s: s[1]['placement'].update(rows=3))                  # a column that stops halfway
        self.refused(lambda s: s[2]['placement'].update(row=1))                   # a console under the top
        self.refused(lambda s: s[2]['placement'].update(columns=2))               # one that stops short of the right side
        self.refused(lambda s: s[1].update(title='Widgets'))
        self.refused(lambda s: s[1].update(light=True))                           # only a console has a ground of its own
        self.refused(lambda s: s[2].update(place='attic'))
        self.refused(lambda s: s[2].update(place='widgets', placement=dict(s[1]['placement'])))

    def test_a_screen_is_told_what_it_draws(self):
        page = placed('widgets', 'console')['pages'][0]
        page['sections'][2]['light'] = True
        self.assertEqual([(w[5], w[7]) for w in page_delivery.section_wire(page)], [('Lights', 0), ('', 8), ('', 20)])
        self.assertEqual([w[5] for w in page_delivery.section_wire(page, [], 1)], ['Lights'], 'firmware from before them')
        self.assertEqual(page_delivery.sums_messages([page], [['a', 'b', 'c']], [], 1), [{'op': 'sums', 'p': 0, 't': ['a']}])

    def test_new_firmware_gets_the_layout_again_with_them(self):
        record = lambda *places: {'layout': placed(*places), 'sourceGrid': {'columns': 5, 'rows': 4}}
        told = lambda record, level: page_delivery.configuration(record, REGION, (), level)
        self.assertNotEqual(told(record('console'), 1), told(record('console'), 2))
        self.assertEqual(told(record(), 1), told(record(), 2), 'a page without them keeps its revision')

    def test_they_reach_the_edges_of_a_grid_that_grew(self):
        blocks = [s['placement'] for s in grown(placed('widgets', 'console'), self.GRID, Grid(6, 5))['pages'][0]['sections']]
        self.assertEqual(blocks[1], {'row': 0, 'column': 0, 'columns': 2, 'rows': 5})
        self.assertEqual(blocks[2], {'row': 0, 'column': 2, 'columns': 4, 'rows': 1})


class Sections(unittest.TestCase):
    def test_a_layout_without_sections_reaches_every_screen_as_before(self):
        for name, case in CASES.items():
            if not case['valid'] or any(page.get('sections') for page in case['document']['pages']):
                continue
            with self.subTest(case=name):
                record = record_of(case)
                self.assertEqual(prepared(record, True), prepared(record, False))
                self.assertEqual(page_delivery.configuration(record, REGION, (), True), page_delivery.configuration(record, REGION))

    def test_a_screen_that_draws_sections_gets_them_in_the_page_message(self):
        record = record_of(SECTIONED)
        _, _, pages, _ = prepared(record, True, [['8.6 °C']])
        self.assertEqual(pages[0]['sections'], [[1, 0, 2, 2, pages[0]['sections'][0][4], 'Lights', '8.6 °C', 0]])
        contrast = deepcopy(record)
        contrast['layout']['pages'][0]['sections'][0]['contrast'] = True
        self.assertEqual(prepared(contrast, True, [['']])[2][0]['sections'][0][7], 1)
        contrast['layout']['pages'][0]['sections'][0]['contrastTiles'] = True
        self.assertEqual(prepared(contrast, True, [['']])[2][0]['sections'][0][7], 3)
        # Tiles that follow a contrast the section does not have are refused.
        del contrast['layout']['pages'][0]['sections'][0]['contrast']
        with self.assertRaises(ValueError):
            validate_document(contrast['layout'], Grid(**contrast['sourceGrid']))
        self.assertTrue(pages[0]['sections'][0][4], 'the icon travels as its codepoint')
        # A screen without the feature gets the same tiles, without the sections.
        _, tiles, plain, _ = prepared(record, False)
        self.assertNotIn('sections', plain[0])
        self.assertEqual(tiles, prepared(record, True)[1])
        self.assertNotEqual(page_delivery.configuration(record, REGION, (), True), page_delivery.configuration(record, REGION))

    def test_the_fullest_page_of_sections_fits_a_screens_message(self):
        # Sixteen sections, each with the longest title and summary a section may have, in letters of three bytes: the
        # page's message stays within what a screen takes, with room to spare for its top bar.
        import core
        import page_layout
        record = record_of(SECTIONED)
        record['sourceGrid'] = {'columns': 8, 'rows': 8}
        page = record['layout']['pages'][0]
        page['tiles'] = []
        title = '\u20ac' * (page_layout.SECTION_TITLE_BYTES // 3)
        page['sections'] = [{'id': f'5ec7{n:012x}', 'title': title, 'icon': 'lightbulb', 'contrast': True, 'contrastTiles': True,
                             'summary': f'sensor.s{n}', 'placement': {'row': n // 8, 'column': n % 8, 'columns': 1, 'rows': 1}}
                            for n in range(core.STORE_MAX_SECTIONS)]
        validate_document(record['layout'], Grid(8, 8, 8, 64))
        sums = ['\u20ac' * (page_layout.SECTION_SUMMARY_BYTES // 3)] * core.STORE_MAX_SECTIONS
        message = page_delivery.page_message(page, 0, [], initial=True, sections=True, sums=sums)
        size = len(json.dumps(message, ensure_ascii=False, separators=(',', ':')).encode())
        self.assertEqual(len(message['sections']), 16)
        self.assertLess(size, page_delivery.MAX_MESSAGE - 1024, 'a kilobyte stays for the page\'s top bar items')
        self.assertEqual(page_delivery.bounded(message), message)
        update = {'op': 'sums', 'p': 0, 't': sums}
        self.assertEqual(page_delivery.bounded(update), update)

    def test_summaries_go_only_when_they_change(self):
        pages = record_of(SECTIONED)['layout']['pages']
        self.assertEqual(page_delivery.sums_messages(pages, [['8.6 °C']], [['8.6 °C']]), [])
        self.assertEqual(page_delivery.sums_messages(pages, [['9.0 °C']], [['8.6 °C']]), [{'op': 'sums', 'p': 0, 't': ['9.0 °C']}])

    def test_the_store_moves_to_version_3_only_with_a_section_and_keeps_version_2(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'screens.json'
            plain = record_of(CASES['minimal canonical page'])
            path.write_text(json.dumps({'version': 2, 'screens': {'text.screen': plain}}))
            store = LayoutStore(path, lambda inbox: Grid(**plain['sourceGrid']))
            self.assertEqual(json.loads(path.read_text())['version'], 2)
            sectioned = record_of(SECTIONED)
            store._replace({'text.screen': sectioned})
            self.assertEqual(json.loads(path.read_text())['version'], 3)
            backup = path.with_name('screens.v2.backup.json')
            self.assertEqual(json.loads(backup.read_text())['version'], 2)
            # The store goes back to version 2 when its last section goes, and on to 3 with the next one, any number of
            # times: beside it stay the store as it first was and as it last was, never a file per time.
            for round_ in range(3):
                renamed = deepcopy(plain)
                renamed['layout']['title'] = f'House {round_}'
                store._replace({'text.screen': renamed})
                self.assertEqual(json.loads(path.read_text())['version'], 2)
                store._replace({'text.screen': sectioned})
            kept = sorted(p.name for p in Path(temp).glob('*.backup.json'))
            self.assertEqual(kept, ['screens.v2.backup.json', 'screens.v2.latest.backup.json'])
            self.assertEqual(json.loads(backup.read_text())['screens']['text.screen']['layout']['title'], plain['layout']['title'])
            self.assertEqual(json.loads((Path(temp) / 'screens.v2.latest.backup.json').read_text())['screens']['text.screen']['layout']['title'], 'House 2')
            # Read again, version 3 is taken and every document still validates.
            again = LayoutStore(path, lambda inbox: Grid(**sectioned['sourceGrid']))
            validate_document(again.get('text.screen')['layout'], Grid(**sectioned['sourceGrid']))

    def test_a_screen_whose_board_draws_no_sections_keeps_its_tiles_and_no_sections(self):
        layout = record_of(SECTIONED)['layout']
        plain = without_sections(layout)
        self.assertFalse(any('sections' in page for page in plain['pages']))
        self.assertEqual(plain['pages'][0]['tiles'], layout['pages'][0]['tiles'])
        self.assertIn('sections', layout['pages'][0], 'the layout given is left as it was')
        grid = Grid(**SECTIONED['grid'])
        self.assertEqual(compile_tiles(validate_document(plain, grid), grid), compile_tiles(layout, grid))
        # A layout without any is the same object: nothing is copied for the screens that never had one.
        self.assertIs(without_sections(plain), plain)

    def test_a_tile_belongs_to_the_section_whose_block_it_lies_in(self):
        page = record_of(SECTIONED)['layout']['pages'][0]
        lights = page['sections'][0]
        homes = {tile['id']: (section_of(page, tile) or {}).get('title') for tile in page['tiles']}
        self.assertEqual(homes, {'lock': None, 'tv': None, 'ceiling': 'Lights', 'sofa': 'Lights', 'desk': 'Lights'})
        self.assertEqual([tile['id'] for tile in tiles_in(page, lights)], ['ceiling', 'sofa', 'desk'])
        # A page's tiles are one list: nothing that counts or walks them has to know sections.
        self.assertEqual(len(page['tiles']), 5)
        self.assertNotIn('tiles', lights)

    def test_sections_that_held_tiles_of_their_own_become_the_form_kept_now(self):
        grid = Grid(**NESTED['grid'])
        with self.assertRaises(LayoutError):
            validate_document(deepcopy(NESTED['document']), grid)
        layout, changed = flattened(deepcopy(NESTED['document']))
        self.assertTrue(changed)
        self.assertEqual(validate_document(layout, grid), layout)
        # The same tiles in the same cells as the page kept flat from the start, so a screen gets the same layout.
        self.assertEqual(sorted((t['entity'], t['slot']) for t in compile_tiles(layout, grid)),
                         sorted((t['entity'], t['slot']) for t in compile_tiles(SECTIONED['document'], grid)))
        self.assertEqual(flattened(layout), (layout, False))
        # A store written in that first form is read, kept as it was beside it, and written in the form kept now.
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'screens.json'
            first = json.dumps({'version': 3, 'screens': {'text.screen': record_of(NESTED)}})
            path.write_text(first)
            store = LayoutStore(path, lambda inbox: grid)
            kept = store.get('text.screen')['layout']
            self.assertEqual(len(kept['pages'][0]['tiles']), 5)
            self.assertNotIn('tiles', kept['pages'][0]['sections'][0])
            self.assertEqual(path.with_name('screens.v3.backup.json').read_text(), first)
            self.assertNotIn('"tiles":[{"id":"ceiling"', path.read_text().split('"sections"')[1])
            # Read once more: nothing left to convert, no second backup.
            LayoutStore(path, lambda inbox: grid)
            self.assertEqual(len(list(Path(temp).glob('*.backup.json'))), 1)



class HelloInTheRound(unittest.IsolatedAsyncioTestCase):
    """The screen's hello in the middle of a delivery decides (page_delivery.Sender.synchronize): a screen last heard
    without sections that now draws them gets its pages with them in the same round, and one flashed back to firmware
    without them gets its pages without; the revision follows, so neither is sent the layout twice."""
    async def deliver(self, said, draws):
        from test_page_delivery import Screen
        peer = Screen()
        async def screen(message):
            answer = await peer.send(message)
            if message['op'] == 'hello':
                answer.update(features=['sections'] if draws else [], tile_keys=1)
            return answer
        sender = page_delivery.Sender(screen)
        sender.features = {'sections'} if said else set()  # what its last hello said
        record = record_of(SECTIONED)
        grid = Grid(**record['sourceGrid'])
        tiles = compile_tiles(record['layout'], grid)
        values = [{'v': 1, 'op': 'state', 'i': i, 'entity': t['entity'], 'name': t['entity'], 'state': 'on', 'a': {},
                   **({'o': t['options']} if t.get('options') else {})} for i, t in enumerate(tiles)]
        bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
        await sender.synchronize('text.screen', record, REGION, values, bars, sums=[['8.6 °C']])
        return peer, sender, record

    async def test_a_screen_that_now_draws_sections_gets_them_in_the_same_round(self):
        peer, sender, record = await self.deliver(said=False, draws=True)
        self.assertEqual(peer.pages[0]['sections'][0][5:7], ['Lights', '8.6 °C'])
        self.assertEqual(sender.confirmed, page_delivery.configuration(record, REGION, (), True))

    async def test_a_screen_that_no_longer_draws_them_gets_its_pages_without(self):
        peer, sender, record = await self.deliver(said=True, draws=False)
        self.assertNotIn('sections', peer.pages[0])
        self.assertEqual(sender.confirmed, page_delivery.configuration(record, REGION))
        self.assertFalse([m for m in peer.messages if m['op'] == 'sums'], 'no summaries to a screen without sections')

if __name__ == '__main__':
    unittest.main()
