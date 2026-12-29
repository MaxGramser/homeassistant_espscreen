"""Long random work with the MCP server's tools, as an assistant that does everything and gets much of it wrong: whatever is
asked, a tool answers or refuses in words, the layout stays one the app takes, what is read can be written back, and every
change can be taken back. MCP_ROUNDS=<n> for a longer run, MCP_SEED=<n> for another one."""
import os
from pathlib import Path
import random
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from mcp_home import NAMED, Tried

import core
import page_layout
from mcp_server.seats import CALLED as PLACE, Glass, Seats

ROUNDS, SEED = int(os.environ.get('MCP_ROUNDS', '150')), int(os.environ.get('MCP_SEED', '20261229'))
SCREENS = ('hall', 'kitchen', 'desk', 'attic')
ENTITIES = [entity for entity, *_ in NAMED] + [f'{kind}.thing_{n}' for kind, n in (('light', 0), ('switch', 1), ('sensor', 2), ('binary_sensor', 3), ('cover', 6), ('fan', 9))] + [
    'screen.clock', 'screen.map', 'screen.energy', 'screen.nightstand', 'page:home', 'page:1']
SIZES = ['single', 'single', 'single', 'wide', 'tall', 'square', 'full', '3x2', '2x3', '9x9']
JUNK = [None, True, False, 0, -1, 1, 99999, 1.5, '', ' ', 'x', 'home', '1', '\x00', 'é' * 60, 'a' * 300, [], [[]], [None], {}, {'a': 1}, {'entity': None}, [{}], [{'entity': 5}], '{"entity": "light.hall"}', '[1',
        {'tap': None}, {'tap': {'page': []}}, 'light.hall', 'page:', 'page:home', 'plugin:a.b', 'screen.page_99', 10 ** 30, 'nan', [1] * 50]


class Work:
    def __init__(self, folder, seed):
        self.t, self.r, self.done, self.refused = Tried(folder), random.Random(seed), 0, 0

    def tile(self):
        r = self.r
        out = {'entity': r.choice(ENTITIES)}
        if r.random() < .6:
            out['size'] = r.choice(SIZES)
        if r.random() < .3:
            out |= {'row': r.randint(1, 5), 'column': r.randint(1, 5)}
        domain = out['entity'].split('.')[0]
        for key, values in (('display', core.DISPLAYS.get(domain, ('standard', 'watch'))), ('controls', [key for key, _ in core.CONTROLS.get(domain, ())] or ['none']),
                            ('color', core.TILE_BACKGROUNDS), ('icon', ('sofa', 'mdi:bed', 'auto')), ('name', ('A', 'Lamp', '')), ('line', ('words', '')),
                            ('button', ({'hold': {'page': 1}}, {'tap': {'local': 'back'}, 'ask': True}, {'tap': {'action': 'light.turn_on', 'target': 'light.hall'}}))):
            if r.random() < .15:
                out[key] = r.choice(list(values))
        return out

    def section(self):
        r = self.r
        out = {'title': r.choice(('Lights', 'Doors', 'More')), 'tiles': [self.tile() for _ in range(r.randint(0, 3))]}
        if r.random() < .3:
            place = r.choice(('console', 'sidebar'))
            fit = [entity for entity in ENTITIES if Glass().takes(PLACE[place], entity)]
            out = {'place': place, 'tiles': [{**one, 'entity': r.choice(fit)} if r.random() < .9 else one for one in (self.tile() for _ in range(r.randint(1, 3)))]}
        if r.random() < .2:
            out |= {'columns': r.randint(1, 5), 'rows': r.randint(1, 3)}
        return out

    def content(self):
        r = self.r
        return {'title': r.choice(('One', 'Two', 'Three', '')), 'tiles': [self.tile() for _ in range(r.randint(0, 5))], 'sections': [self.section() for _ in range(r.choice((0, 0, 1, 2)))]}

    def step(self, screen):
        """(tool, arguments) that make sense most of the time."""
        r, layout = self.r, self.t.home.record(self.t.home.screen(screen))['layout']
        page = r.choice(layout['pages'])
        ids = [tile['id'] for tile in page['tiles']] or ['nothing']
        blocks = [section['id'] for section in page.get('sections', ())]
        some = lambda most=3: r.sample(ids, min(len(ids), r.randint(1, most)))
        cell = lambda: {'row': r.randint(1, 5), 'column': r.randint(1, 5)} if r.random() < .5 else {}
        name = r.choice(['add_tiles'] * 4 + ['update_tiles'] * 3 + ['move_tiles'] * 4 + ['remove_tiles', 'add_page', 'update_page', 'replace_page', 'remove_page', 'arrange_page', 'arrange_page', 'set_section',
                                             'set_section', 'remove_section', 'set_top_bar', 'copy_page', 'write_screen', 'undo'])
        return name, {'screen': screen, **{
            'add_tiles': lambda: {'tiles': [self.tile() for _ in range(r.randint(1, 3))], **({'page': page['id']} if r.random() < .5 else {}), **({'section': r.choice(blocks)} if blocks and r.random() < .3 else {})},
            'update_tiles': lambda: {'tiles': [{**{key: value for key, value in self.tile().items() if key != 'entity' or r.random() < .2}, 'tile': one, 'reset': r.choice(([], ['icon'], ['button', 'name']))} for one in some()]},
            'move_tiles': lambda: {'tiles': [{'tile': one, **({'swap_with': r.choice(ids)} if r.random() < .2 else {**cell(), **({'page': r.choice(layout['pages'])['id']} if r.random() < .3 else {})})} for one in some()]},
            'remove_tiles': lambda: {'tiles': some(2)}, 'add_page': lambda: {**self.content(), 'position': r.randint(1, 4), 'home': r.random() < .2},
            'update_page': lambda: {'page': page['id'], 'title': r.choice('ABC'), 'position': r.randint(1, 9), 'in_swipe': r.random() < .5, 'in_dock': r.random() < .5, 'home_key': r.random() < .5},
            'replace_page': lambda: {'page': page['id'], **self.content(), 'confirm': True}, 'remove_page': lambda: {'page': page['id'], 'confirm': True},
            'arrange_page': lambda: {'page': page['id'], 'order': some(), 'group_by': r.choice((None, None, 'room', 'kind', 'none'))},
            'set_section': lambda: {'page': page['id'], **({'section': r.choice(blocks)} if blocks and r.random() < .5 else {'title': 'New'} if r.random() < .5 else {'place': r.choice(('console', 'sidebar'))}), 'tiles': some() if r.random() < .7 else [], **cell(),
                                    **({'columns': r.randint(1, 5), 'rows': r.randint(1, 5)} if r.random() < .4 else {})},
            'remove_section': lambda: {'section': r.choice(blocks or ['no']), 'tiles_too': r.random() < .3},
            'set_top_bar': lambda: {'items': r.sample(['clock', 'date', 'sensor.outside', 'wifi', 'battery'], r.randint(0, 4))},
            'copy_page': lambda: {'page': page['id'], 'to_screen': r.choice((None, *SCREENS))}, 'write_screen': lambda: {'pages': [self.content() for _ in range(r.randint(1, 3))], 'confirm': True},
            'undo': lambda: {'confirm': r.random() < .5}}[name]()}

    def do(self, name, given):
        """The answer, or None for a refusal in words. Anything else is a mistake of ours, and raises."""
        try:
            answer = self.t.call(name, **given)
        except ValueError as error:
            words = str(error)
            if len(words) < 10 or 'Traceback' in words or type(error).__name__ in ('JSONDecodeError', 'UnicodeEncodeError'):
                raise AssertionError(f'{name} {given}: no words to go on: {words!r}') from error
            self.refused += 1
            return None
        self.done += 1
        return answer


class LongCase(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def holds(self, work, screen, last):
        """The layout is one the app takes, and what is read of it writes back as it is."""
        found = work.t.home.screen(screen)
        record = work.t.layout(screen)
        if not record:
            return
        self.assertEqual(page_layout.validate_document(record['layout'], work.t.home.grid(found)), record['layout'], last)
        pages = work.t.call('read_screen', screen=screen).data['pages']
        self.assertEqual(sum(len(page['tiles']) for page in pages), sum(len(page['tiles']) for page in record['layout']['pages']))
        try:
            answer = work.t.call('write_screen', screen=screen, pages=pages)
        except ValueError as error:
            raise AssertionError(f'after {last}: what was read is refused: {error}') from error
        self.assertIn('Nothing changed', answer.said, f'after {last}: {work.t.call("list_changes", screen=screen).data["changes"][:1]}')


class Seated:
    """Random work on pages with a console and a sidebar."""
    CONSOLE = ['light.hall', 'light.kitchen_ceiling', 'climate.living', 'media_player.living', 'lock.front_door', 'cover.garage']
    SIDEBAR = ['screen.clock', 'weather.home', 'calendar.family', 'sensor.outside']

    def __init__(self, work):
        self.t, self.r = work.t, work.r

    def cell(self):
        return {'row': self.r.randint(1, 4), 'column': self.r.randint(1, 4)} if self.r.random() < .6 else {}

    def place(self, name=None):
        name = name or self.r.choice(('console', 'sidebar'))
        among = self.CONSOLE if name == 'console' else self.SIDEBAR
        return {'place': name, 'tiles': [{'entity': one, **({'size': '2x3'} if self.r.random() < .15 else {})} for one in self.r.sample(among, self.r.randint(1, 3))]}

    def step(self, screen):
        r, pages = self.r, self.t.home.record(self.t.home.screen(screen))['layout']['pages']
        page, every = r.choice(pages), self.CONSOLE + self.SIDEBAR
        ids, at = [tile['id'] for tile in page['tiles']] or ['x'], {'screen': screen, 'page': page['id']}
        some = lambda most=2: r.sample(ids, min(len(ids), r.randint(1, most)))
        blocks = lambda: r.choice(([self.place()], [self.place('console'), self.place('sidebar')], [self.place('sidebar'), self.place('console'), {'title': 'T', 'tiles': ['light.hall']}]))
        return r.choice([
            lambda: ('add_page', {'screen': screen, 'title': r.choice('PQR'), 'tiles': r.sample(ENTITIES[:12], r.randint(0, 4)), 'sections': blocks()}),
            lambda: ('replace_page', {**at, 'confirm': True, 'tiles': r.sample(ENTITIES[:12], r.randint(0, 4)), 'sections': blocks()}),
            lambda: ('add_tiles', {**at, 'section': r.choice(('console', 'sidebar')), 'tiles': [r.choice(every)]}),
            lambda: ('add_tiles', {**at, 'tiles': [{'entity': r.choice(every), **self.cell()}]}),
            lambda: ('move_tiles', {'screen': screen, 'tiles': [{'tile': one, **(self.cell() if r.random() < .6 else {'section': r.choice(('console', 'sidebar'))})} for one in some()]}),
            lambda: ('move_tiles', {'screen': screen, 'tiles': [{'tile': some(1)[0], 'swap_with': r.choice(ids)}]}),
            lambda: ('move_tiles', {'screen': screen, 'tiles': [{'tile': one, 'page': r.choice(pages)['id'], **self.cell()} for one in some(3)]}),
            lambda: ('update_tiles', {'screen': screen, 'tiles': [{'tile': one, **r.choice(({'size': r.choice(('wide', '2x2', '2x3', 'single'))}, {'name': 'N'}, self.cell(), {'entity': r.choice(every)}))} for one in some()]}),
            lambda: ('remove_tiles', {'screen': screen, 'tiles': some()}), lambda: ('remove_section', {**at, 'section': r.choice(('console', 'sidebar')), 'tiles_too': r.random() < .3}),
            lambda: ('set_section', {**at, 'place': r.choice(('console', 'sidebar')), **({'tiles': some()} if r.random() < .4 else {})}),
            lambda: ('set_section', {**at, 'title': 'New', 'tiles': some()}), lambda: ('arrange_page', {**at, 'order': some(), **({'group_by': r.choice(('room', 'kind', 'none'))} if r.random() < .6 else {})}),
            lambda: ('copy_page', {**at, 'to_screen': r.choice(('hall', 'kitchen', 'desk', 'attic'))}), *[lambda: ('remove_page', {**at, 'confirm': True})] * 2])()


class Places(LongCase):
    def whole(self, work, screen, last):
        """Every console and sidebar has the cells the glass gives it, and in it only what belongs there, one cell each or as wide as it is."""
        draft = work.t.home.draft(work.t.home.screen(screen))
        for page in draft.pages:
            seats = Seats(draft, page)
            for place, tiles in seats.on.items():
                block = seats.sections[place]['placement']
                self.assertEqual(seats.block(place), block, last)
                self.assertTrue(tiles, last)
                for tile in tiles:
                    size = tile['placement']['columns'], tile['placement']['rows']
                    self.assertTrue(draft.glass.takes(place, draft.entity_of(tile)), last)
                    self.assertEqual(size, (1, 1) if place == 'console' else (block['columns'], size[1]), last)
        return sum(len(Seats(draft, page).on) for page in draft.pages)

    def test_work(self):
        work = Work(self.tmp.name, SEED)
        hands, seen = Seated(work), 0
        for n in range(ROUNDS * 2):
            screen = work.r.choice(('kitchen', 'kitchen', 'hall', 'desk'))
            before = work.t.home.record(work.t.home.screen(screen))['layout']
            step = hands.step(screen)
            answer = work.do(*step)
            now = work.t.home.record(work.t.home.screen(screen))['layout']
            if answer is None:
                self.assertEqual(now, before, f'{n}: {step} was refused, and changed something')
                continue
            if step[0] in ('move_tiles', 'arrange_page', 'set_section'):
                self.assertLessEqual(ids(before), ids(now), f'{n}: {step} lost a tile')
            goes_to = step[1].get('to_screen') or screen
            self.holds(work, goes_to, (n, step))
            seen += self.whole(work, goes_to, (n, step))
        self.assertGreater(seen, ROUNDS // 4)


def ids(layout):
    return {tile['id'] for page in layout['pages'] for tile in page['tiles']}


class Random(LongCase):
    def test_work(self):
        work = Work(self.tmp.name, SEED)
        for n in range(ROUNDS):
            screen = work.r.choice(SCREENS)
            before = work.t.home.record(work.t.home.screen(screen))['layout']
            step = work.step(screen)
            answer = work.do(*step)
            goes_to = step[1].get('to_screen') or screen
            now = work.t.home.record(work.t.home.screen(screen))['layout']
            if answer is None:
                self.assertEqual(now, before, f'{n}: {step} was refused, and changed something')
            elif goes_to == screen and answer.data.get('change') and work.r.random() < .3:
                # Back, and the taking back undone: the same two layouts.
                back = work.t.call('undo', screen=screen, change=answer.data['change'])
                self.assertEqual(work.t.layout(screen)['layout'], before, f'{n}: {step}')
                work.t.call('undo', screen=screen, change=back.data['change'])
                self.assertEqual(work.t.layout(screen)['layout'], now, f'{n}: {step}')
            self.holds(work, goes_to, (n, step))
        print(f'random work: {work.done} done, {work.refused} refused', file=sys.stderr)
        self.assertGreater(work.done, ROUNDS // 4)


class Junk(LongCase):
    part = 0

    def test_every_argument_wrong(self):
        """Each argument of each tool with every kind of nonsense: words come back, never a fault of the app."""
        work = Work(self.tmp.name, SEED)
        work.t.call('add_page', screen='kitchen', title='One', tiles=['light.hall', 'lock.front_door'], sections=[{'title': 'Lights', 'tiles': ['light.kitchen_ceiling']}])
        good = {'screen': 'kitchen', 'page': 'One', 'section': 'Lights', 'entity': 'light.hall', 'tiles': ['light.hall'], 'title': 'T', 'pages': [{'title': 'One'}], 'name': 'Kitchen', 'screensaver': {'show': True}}
        for name, tool in list(work.t.tools.items())[self.part::4]:
            for wrong in tool.args:
                for value in JUNK:
                    given = {key: good[key] for key in {*tool.needs, 'screen'} if key in tool.args and key in good}
                    given[wrong] = value
                    work.do(name, given)
            if tool.args and not tool.reads:
                self.holds(work, 'kitchen', name)


class JunkB(Junk):
    part = 1


class JunkC(Junk):
    part = 2


class JunkD(Junk):
    part = 3


class Inside(LongCase):
    def test_nonsense_inside_a_tile(self):
        work = Work(self.tmp.name, SEED)
        from mcp_server import options
        for option in sorted({*options.known(), 'row', 'column', 'keys', 'id', 'name', 'button', 'nonsense'}):
            for value in work.r.sample(JUNK, min(len(JUNK), 2 + ROUNDS // 100)):
                for entity in work.r.sample(ENTITIES, 1):
                    if work.do('add_page', {'screen': 'kitchen', 'title': 'X', 'tiles': [{'entity': entity, option: value}]}):
                        self.holds(work, 'kitchen', (entity, option, value))
                        work.t.call('undo', screen='kitchen')


if __name__ == '__main__':
    unittest.main()
