"""One layout while a tool changes it (docs/MCP.md): its pages, sections and tiles by the names an assistant has for them, and
every change of them. Nothing here saves or asks Home Assistant for more than names; `document` is what the tool then hands to
the editor's own save.

A page is meant by its id, its title or its number from 1, or `home`; a tile by its id, or by its entity or name while that is
one tile; a section by its id, its title, `console` or `sidebar`."""
from copy import deepcopy
import json

import core
import page_layout
import tile_icons
from mcp_server import form
from mcp_server.place import Blocks, Room, blocks_for, cells_of as page_cells, packs, spot
from mcp_server.presses import opens, with_default, with_target
from mcp_server.seated import Seated
from mcp_server.seats import CONSOLE, SIDEBAR, WORD, Glass, Seats, place_of
from mcp_server.tool import Refused, unknown
from mcp_server.within import scripts_in
from page_layout import new_id, section_of, sections_of, tiles_in

SECTION_KEYS = {'title': 'title', 'icon': 'icon', 'summary': 'summary', 'contrast': 'contrast', 'contrast_tiles': 'contrastTiles', 'light': 'light'}
SECTION_FIELDS = ('id', 'place', *SECTION_KEYS, 'row', 'column', 'columns', 'rows', 'tiles')
PAGE_FIELDS = ('title', 'icon', 'in_swipe', 'in_dock', 'home_key', 'top_bar')
PAGE_SAID = ('id', 'number', 'home', 'tiles', 'sections', 'free_cells', 'map', 'ideas')


class Draft(Seated):
    """`layout`: the document. `ha`: the home as this change sees it (within.Inside). `glass`: what the screen has room for (seats.py)."""

    def __init__(self, layout, grid, ha, glass=None):
        self.layout, self.grid, self.ha = deepcopy(layout), grid, ha
        self.notes = []       # what the assistant should know of what was done
        self.touched = []     # the tiles this change made or changed
        self.glass = glass or Glass()
        self.made_pages = []  # the pages that came by themselves, for what no longer fitted
        self.placed = set()   # what a tool gave for a console or a sidebar (in_place)
        # Where the tiles and blocks of the consoles and sidebars stood, and the one empty page a new screen has.
        self.blocks = {section['id']: section['placement'] for page in self.pages for section in sections_of(page) if 'place' in section}
        self.seated = {tile['id']: section['place'] for page in self.pages for section in sections_of(page) if 'place' in section for tile in tiles_in(page, section)}
        self.starter = self.pages[0] if len(self.pages) == 1 and self.blank(self.pages[0]) else None
        self.stood = {self.acts(tile) for page in self.pages for tile in page['tiles']}   # what presses on this screen did before

    def tiles(self):
        """Every page with its tiles as the tools show them: [(page id, tiles)]."""
        return form.tiles_out(self.layout, self.grid, self.ha)

    def copy(self):
        """The same layout to try something on."""
        return Draft(self.layout, self.grid, self.ha, self.glass)

    @property
    def pages(self):
        return self.layout['pages']

    def ids(self):
        return [page['id'] for page in self.pages]

    def note(self, text):
        if text not in self.notes:
            self.notes.append(text)

    # ----- What is meant

    def page(self, ref):
        word = str(ref).strip()
        if page_layout.PAGE_ID.match(word.lower()):
            found = [page for page in self.pages if page['id'] == word.lower()]
        elif word.isdigit():
            found = self.pages[int(word) - 1:int(word)] if int(word) else []
        else:
            found = [page for page in self.pages if core.loose(form.title_of(page)) == core.loose(word)]
            if not found and core.loose(word) == 'home':
                found = [page for page in self.pages if page['id'] == self.layout['homePageId']]
        if len(found) > 1:
            raise Refused(f'{len(found)} pages are called "{word}". Name one by its id: {", ".join(page["id"] for page in found)}.')
        if not found:
            raise Refused(f'There is no page "{word}". The pages are: {self.listing()}.')
        return found[0]

    def listing(self):
        return ', '.join(f'{n + 1} {form.title_of(page) or "without a title"} ({page["id"]})' for n, page in enumerate(self.pages))

    def target(self, ref):
        """'home', or the id of the page a tile or a key goes to."""
        return 'home' if core.loose(ref) == 'home' else self.page(ref)['id']

    def number(self, target):
        return self.ids().index(self.layout['homePageId'] if target == 'home' else target) + 1

    def numbered(self, button):
        """A button's presses as the app's own check reads them: the pages by their numbers of this moment, an action's entity
        in `target`."""
        out = dict(button)
        for name in ('tap', 'hold'):
            press = out[name] = with_target(out.get(name))
            if isinstance(press, dict) and press.get('page') is not None:
                out[name] = {**press, 'page': self.number(self.page(press['page'])['id'])}
            elif press is None:
                out.pop(name, None)
        return out

    def entity_of(self, tile):
        content = tile['content']
        return {'entity': lambda: content['entityId'], 'builtin': lambda: 'screen.' + content['name'],
                'plugin': lambda: f'plugin:{content["plugin"]}.{content["tile"]}',
                'navigation': lambda: form.PAGE + content['target'].get('pageId', 'home')}[content['kind']]()

    def called(self, tile):
        """Every name a tile goes by, loosely."""
        entity = self.entity_of(tile)
        return {core.loose(entity), core.loose(tile['appearance']['label'] or form.friendly(self.ha, entity))}

    def tile(self, ref, page=None):
        """(page, tile)"""
        every = [(p, tile) for p in ([page] if page else self.pages) for tile in p['tiles']]
        found = [one for one in every if one[1]['id'] == str(ref)] or [one for one in every if core.loose(ref) in self.called(one[1])]
        if len(found) > 1:
            raise Refused(f'{len(found)} tiles are "{ref}". Name one by its id: '
                          + ', '.join(f'{tile["id"]} on page {self.number(p["id"])}' for p, tile in found) + '.')
        if not found:
            raise unknown('tile', ref, {tile['id'] for _, tile in every} | {self.entity_of(tile) for _, tile in every},
                          f' on page {self.number(page["id"])}' if page else ' on this screen')
        return found[0]

    def section(self, ref, page=None):
        """(page, section)"""
        every = [(p, section) for p in ([page] if page else self.pages) for section in sections_of(p)]
        found = [one for one in every if one[1]['id'] == str(ref)] or [
            one for one in every if self.is_called(one[1], ref)]
        if len(found) > 1:
            raise Refused(f'{len(found)} sections are "{ref}". Name the page too, or the section by its id.')
        if not found:
            raise unknown('section', ref, [form.section_word(section) for _, section in every], ' there' if page else ' on this screen')
        return found[0]

    @staticmethod
    def is_called(section, word):
        """Whether a word means this section: its title, or any word for the console or the sidebar."""
        return place_of(word) == section['place'] if 'place' in section else bool(word) and core.loose(word) == core.loose(section['title'])

    @staticmethod
    def blank(page):
        return not (page['tiles'] or page.get('sections') or page.get('icon') or page['topbar']['title'].get('text'))

    # ----- Pages

    def add_page(self, data, position=None, page_id=None):
        """An empty page with its title and its bar; its tiles are for `fill`."""
        page = {'id': page_id or new_id(), 'navigation': {'excludeFromPagination': False},
                'topbar': {'leading': [{'id': new_id(), 'kind': 'home'}], 'title': {'source': 'screen'}, 'trailing': []}, 'tiles': []}
        # A new page has the bar of the first one, as in the editor.
        if self.pages:
            page['topbar']['trailing'] = [{**deepcopy(item), 'id': new_id()} for item in self.pages[0]['topbar']['trailing']]
        self.pages.insert(len(self.pages) if position is None else self.position(position, len(self.pages) + 1), page)
        self.page_look(page, data)
        return page

    @staticmethod
    def position(value, last):
        return min(spot(value, max(last, value if type(value) is int else 0), 'position'), last - 1)

    def page_look(self, page, data):
        """The title, the icon, the bar and the place in the dock and the swipe order; what is not named stays."""
        for key in data:
            if key not in PAGE_FIELDS and key not in PAGE_SAID:
                raise unknown('setting of a page', key, PAGE_FIELDS)
        if 'title' in data:
            page['topbar']['title'] = form.title_in(data['title'])
        if 'icon' in data:
            page.pop('icon', None)
            if data['icon'] not in (None, '', 'auto'):
                page['icon'] = icon_in(data['icon'])
        for key, name, turned in (('in_swipe', 'excludeFromPagination', True), ('in_dock', 'showInDock', False)):
            if data.get(key) is not None:
                if type(data[key]) is not bool:
                    raise Refused(f'{key} must be true or false.')
                page['navigation'][name] = data[key] != turned
        if page['navigation'].get('showInDock') is True:
            del page['navigation']['showInDock']
        if data.get('home_key') is not None:
            page['topbar']['leading'] = (page['topbar']['leading'] or [{'id': new_id(), 'kind': 'home'}]) if data['home_key'] else []
        if data.get('top_bar') is not None:
            page['topbar']['trailing'] = form.bar_in(
                data['top_bar'] if isinstance(data['top_bar'], list) else [data['top_bar']], page['topbar']['trailing'])

    def move_page(self, page, position):
        at = self.position(position, len(self.pages))
        self.pages.remove(page)
        self.pages.insert(at, page)

    def leads_to(self, page):
        """The tiles elsewhere with a press that goes to a page."""
        return [(p, tile) for p in self.pages if p is not page for tile in p['tiles'] if tile['interaction'].get('button') and any(
            isinstance(press, dict) and press.get('page') == page['id'] for press in tile['interaction']['button'].values())]

    def for_the_empty(self, made):
        """A screen starts with one empty page. The first page somebody makes comes in its place, not behind it."""
        others = [page for page in self.pages if page not in made]
        if len(others) == 1 and self.blank(others[0]):
            self.pages.remove(others[0])
            self.layout['homePageId'] = made[0]['id']
            self.note('It took the place of the empty page the screen started with.')
        return made

    def remove_page(self, page):
        """A page, the tiles that only go to it, and the presses of other tiles that go to it."""
        if len(self.pages) == 1:
            raise Refused('A screen keeps at least one page. Empty this one with replace_page instead.')
        for other, tile in self.leads_to(page):
            self.without_press(other, tile, page['id'])
        gone = [(p, tile) for p in self.pages if p is not page for tile in p['tiles'] if tile['content'].get('target') == {'kind': 'page', 'pageId': page['id']}]
        for other, tile in gone:
            other['tiles'].remove(tile)
            self.note(f'The tile on page {self.number(other["id"])} that went to this page is gone too.')
        self.pages.remove(page)
        if self.layout['homePageId'] == page['id']:
            self.layout['homePageId'] = self.pages[0]['id']
            self.note('It was the home page: the first page is that now.')

    def without_press(self, page, tile, page_id):
        """A tile's button without its presses to a page that goes."""
        button = tile['interaction']['button']
        for name in ('tap', 'hold'):
            if isinstance(button.get(name), dict) and button[name].get('page') == page_id:
                button[name].pop('page')
                if not button[name]:
                    button.pop(name)
        label = tile['appearance']['label'] or self.entity_of(tile)
        if tile['content'] == {'kind': 'builtin', 'name': 'button'} and 'tap' not in button:
            page['tiles'].remove(tile)
            self.note(f'The button {label} did nothing but go to this page, so it is gone too.')
            return
        if 'tap' not in button and 'hold' not in button:
            tile['interaction'].pop('button')
        self.note(f'{label} no longer goes to this page.')

    # ----- Tiles

    def made(self, data, tile_id=None, old=None):
        """A document's tile from what a tool was given, and what of it means nothing on this tile."""
        if not isinstance(data, dict):
            data = {'entity': data}
        tile, keys, lost = form.tile_in(data, self.grid, self, tile_id, old)
        if keys is not None:
            form.with_keys(tile, keys, core.NIGHTSTAND)
        if lost:
            self.note(f'{self.entity_of(tile)} has no use for {", ".join(lost)}, so that was left out.')
        return self.ask_first(tile, data)

    def ask_first(self, tile, data):
        """A new tap that opens a door or stops something asks for a second one, however it was written, unless "ask": false was said.
        What a person put on the screen like that stays as it is."""
        entity = self.entity_of(tile)
        name = tile['appearance']['label'] or entity
        if self.acts(tile) in self.stood:
            return tile
        for key in tile.get('children') or ():
            if opens(key, key['content'].get('entityId', ''), self.ha):
                raise Refused(f'A key under the clock acts at one touch and cannot ask first, so {key["content"].get("entityId")} cannot open from there. Put a button or its own tile on a page.')
        asked = data['button'].get('ask') if isinstance(data.get('button'), dict) else None
        sharp = opens(tile, entity, self.ha)
        if not sharp or asked is False:
            return tile
        if 'hold' in sharp:
            raise Refused(f'Holding {name} would open or stop something at once: only a tap can ask "are you sure". Put it on the tap, or give "ask": false when the person wants exactly this.')
        tap = with_default(tile, entity, self.ha)['tap']
        if tile['interaction'].get('tap') == 'action' and tap['action'].split('.')[0] not in (entity.split('.')[0], 'homeassistant'):
            raise Refused(f'{tap["action"]} is no action of {entity}. A tap that acts on something else goes in `button`, with its `target`.')
        button = {**tile['interaction'].get('button', {}), 'tap': tap, 'ask': True}
        tile['interaction'] = {**{key: value for key, value in tile['interaction'].items() if key not in ('tap', 'action')}, 'button': button}
        self.note(f'{name} asks "are you sure" first. Only when the person wants it to act at one tap: "button" with "ask": false.')
        return tile

    def reopened(self):
        """The tiles that open something at one touch through a script, and were not on this screen like that when the change began: a
        layout from before may have a button for a script that did something else then."""
        return [tile['appearance']['label'] or self.entity_of(tile) for page in self.pages for tile in page['tiles'] if self.acts(tile) not in self.stood
                and any(opens(one, one['content'].get('entityId', ''), self.ha) and scripts_in([one['content'], one['interaction']]) for one in (tile, *(tile.get('children') or ())))]

    def acts(self, tile):
        """What a tile does when it is pressed, to compare: its entity, its presses and those of its keys."""
        return json.dumps([self.entity_of(tile), with_default(tile, self.entity_of(tile), self.ha), (tile['interaction'].get('button') or {}).get('ask', False),
                           [[key['content'], with_default(key, key['content'].get('entityId', ''), self.ha)] for key in tile.get('children') or ()]], sort_keys=True)

    def put(self, page, data, section=None):
        """A new tile: on the place it names, else the first free one, in `section` when that is named."""
        data = data if isinstance(data, dict) else {'entity': data}
        tile = self.made(data)
        self.check_cell(data)
        if place := self.place_for(page, data, section):
            self.put_in(page, place, data, tile)
            self.touched.append(tile)
            return tile
        self.only_on_the_grid(tile)
        block = section['placement'] if section else None
        if data.get('row') is not None or data.get('column') is not None:
            self.stand(page, tile, data.get('row') or 1, data.get('column') or 1, block)
        else:
            if section and Room(page, self.grid).first(*self.size(tile), block) is None:
                self.grow(page, section, tile)
            self.settle(page, tile, section['placement'] if section else None)
        page['tiles'].append(tile)
        self.touched.append(tile)
        return tile

    def grow(self, page, section, tile):
        """A full section takes the free cells beside it that one more tile needs, as few as will do. Without any it stays as it is."""
        old, (columns, rows) = section['placement'], self.size(tile)
        others = [one['placement'] for one in (*(one for one in sections_of(page) if one is not section), *(one for one in page['tiles'] if section_of(page, one) is not section))]
        wider = [{'row': top, 'column': left, 'columns': right - left, 'rows': bottom - top}
                 for top in range(old['row'], -1, -1) for bottom in range(old['row'] + old['rows'], self.grid.rows + 1)
                 for left in range(old['column'], -1, -1) for right in range(old['column'] + old['columns'], self.grid.columns + 1)]
        for block in sorted(wider, key=lambda block: block['columns'] * block['rows']):
            if any(overlap(block, one) for one in others):
                continue
            section['placement'] = block
            if Room(page, self.grid).first(columns, rows, block) is not None:
                return
        section['placement'] = old

    def size(self, tile):
        return tile['placement']['columns'], tile['placement']['rows']

    def stand(self, page, tile, row, column, block=None):
        """A tile on the cell it names, or Refused with what is in the way."""
        row, column = spot(row, self.grid.rows, 'row'), spot(column, self.grid.columns, 'column')
        columns, rows = self.size(tile)
        if not Room(page, self.grid, [tile]).fits(row, column, columns, rows, block):
            raise Refused(f'{self.entity_of(tile)} ({columns} x {rows} cells) does not fit at row {row + 1}, column {column + 1} of page '
                          f'{self.number(page["id"])}: {self.in_the_way(page, tile, row, column)}. Free cells: {self.free_words(page, [tile])}.')
        tile['placement'].update(row=row, column=column)

    def in_the_way(self, page, tile, row, column):
        columns, rows = self.size(tile)
        if row + rows > self.grid.rows or column + columns > self.grid.columns:
            return f'the page has {self.grid.columns} columns and {self.grid.rows} rows'
        place = {'row': row, 'column': column, 'columns': columns, 'rows': rows}
        there = next((other for other in page['tiles'] if other is not tile and overlap(other['placement'], place)), None)
        if there:
            return f'{self.entity_of(there)} stands there'
        across = next((one for one in sections_of(page) if overlap(one['placement'], place) and not page_layout.inside(place, one['placement'])), None)
        return (f'it would lie across the edge of {self.section_words(across)}. Move or enlarge that section with set_section, or take a smaller size' if across
                else 'that is outside the section it is meant for')

    @staticmethod
    def section_words(section):
        return f'the {WORD[section["place"]]}' if 'place' in section else f'the section "{section["title"]}"'

    def free_words(self, page, skip=()):
        room = Room(page, self.grid, skip)
        free = [f'{r + 1},{c + 1}' for r in range(self.grid.rows) for c in range(self.grid.columns) if (r, c) not in room.taken]
        return ' '.join(free) + ' (row,column)' if free else 'none'

    def settle(self, page, tile, block=None):
        """A tile on the first place it fits."""
        room, (columns, rows) = Room(page, self.grid, [tile]), self.size(tile)
        place = room.first(columns, rows, block) if block else room.anywhere(columns, rows)
        if place is None and columns * rows == self.grid.columns * self.grid.rows:
            raise Refused(f'{self.entity_of(tile)} would fill the whole page, so it needs an empty one: add_page makes it, or move the other tiles of page '
                          f'{self.number(page["id"])} away first.')
        if place is None:
            raise Refused(f'{self.entity_of(tile)} ({columns} x {rows} cells) fits nowhere {"in this section " if block else ""}on page '
                          f'{self.number(page["id"])}. Free cells: {self.free_words(page, [tile])}. Use another page, a smaller size, '
                          'or make room (arrange_page, move_tiles, add_page).')
        tile['placement'].update(row=place[0], column=place[1])

    def page_with_room(self, data):
        """The first page a new tile fits on, or Refused."""
        columns, rows = self.size(form.tile_in(data if isinstance(data, dict) else {'entity': data}, self.grid, self)[0])
        found = next((page for page in self.pages if Room(page, self.grid).anywhere(columns, rows)), None)
        if found is None:
            raise Refused(f'No page has room for {columns} x {rows} cells. Add a page first (add_page), or take something away.')
        return found

    def change(self, page, tile, data):
        """Other options for a tile, on the place it has when it still fits there."""
        entity = data.get('entity') or self.entity_of(tile)
        same = entity == self.entity_of(tile)
        if entity == 'screen.clock' and not same:
            data = {'display': core.CLOCK_DEFAULT_DISPLAY, **data}   # the face a new clock starts with
        flat = self.flat(page, tile)
        new = self.made({**data, 'entity': entity}, tile['id'], (tile['appearance']['label'], flat if same else {
            key: value for key, value in flat.items() if key in ('size', 'icon', 'background')}))
        if same and tile['content']['kind'] == 'navigation':
            new['content'] = tile['content']
        if 'children' in tile and 'children' not in new and same and data.get('keys') is None:
            new['children'] = tile['children']
        place, asked = tile['placement'], data.get('row') is not None or data.get('column') is not None
        self.check_cell(data)
        seats = Seats(self, page)
        home = seats.place_with(tile)
        if home or (asked and self.place_for(page, data)):
            return self.change_seat(page, tile, new, data, seats)
        at = page['tiles'].index(tile)
        page['tiles'][at] = new
        row, column = data.get('row') or place['row'] + 1, data.get('column') or place['column'] + 1
        if asked or Room(page, self.grid, [new]).fits(row - 1, column - 1, *self.size(new)):
            self.stand(page, new, row, column)
        else:
            self.settle(page, new)
            self.note(f'{entity} no longer fitted on its place and moved to row {new["placement"]["row"] + 1}, column {new["placement"]["column"] + 1}.')
        self.touched.append(new)
        return new

    def change_seat(self, page, old, new, data, seats):
        """Other options for a tile that stands in the console or the sidebar, or goes there."""
        home = seats.place_with(old)
        new['placement'].update(row=old['placement']['row'], column=old['placement']['column'])
        page['tiles'] = [new if tile is old else tile for tile in page['tiles']]
        if home:
            seats.on[home] = [new if tile is old else tile for tile in seats.on[home]]
            if self.entity_of(new) != self.entity_of(old):
                self.seated.pop(old['id'], None)
                seats.on[home].remove(new)
                seats.check(home, new)
                seats.on[home].insert(seats.seat_of(home, new['placement']['row'], new['placement']['column']), new)
            if data.get('display') is not None:
                seats.dress(home, new, data['display'])
            if data.get('size') is not None and home == CONSOLE:
                self.note('A tile in the console has the size of the console, so size did nothing.')
            seats.lay(self.heights(seats), {id(tile): tile['placement']['row'] for tile in seats.on.get(SIDEBAR, ())}, held=id(new))
        if data.get('row') is not None or data.get('column') is not None:
            self.move([(page, new, page, data.get('row'), data.get('column'), None)])
        else:
            self.touched.append(new)
        return new

    def flat(self, page, tile):
        """The options of a tile as the app keeps them."""
        compiled = page_layout.compile_tiles({**self.layout, 'pages': [
            {**one, 'tiles': [tile] if one is page else []} for one in self.pages]}, self.grid)
        return compiled[0].get('options') or {}

    def move(self, moves):
        """[(page, tile, to, row, column, section)] at once: all of them are lifted first, so two may trade places. Those that
        name a cell go first; a tile that names none finds its own."""
        came = {}
        for page, tile, _, row, column, _ in moves:
            self.check_cell({'row': row, 'column': column})
            came[id(tile)] = Seats(self, page).place_with(tile), tile['placement']['rows']
        homes = {id(tile): self.place_for(to, {'row': row, 'column': column}, section) for _, tile, to, row, column, section in moves}
        self.lift([(page, tile) for page, tile, *_ in moves], {(id(to), homes[id(tile)]) for _, tile, to, *_ in moves})
        for _, tile, to, row, column, section in sorted(moves, key=lambda move: move[3] is None and move[4] is None):
            if home := homes[id(tile)]:
                was, rows = came[id(tile)]
                self.move_in(to, home, tile, {'row': row, 'column': column}, rows if was == home else None)
                self.touched.append(tile)
                continue
            self.only_on_the_grid(tile)
            block = section['placement'] if section else None
            if row is not None or column is not None:
                self.stand(to, tile, row or 1, column or 1, block)
            else:
                self.settle(to, tile, block)
            to['tiles'].append(tile)
            self.touched.append(tile)

    def swap(self, one, other):
        """Two tiles in each other's place. Of two sizes on one page they may not fit there: then they trade their turn in the
        reading order, and the tiles around them close up."""
        (page, a), (elsewhere, b) = one, other
        if Seats(self, page).place_with(a) or Seats(self, elsewhere).place_with(b):
            self.swap_seats(one, other)
            self.touched += [a, b]
            return
        turns = [tile for tile, _, _ in page_layout.placed_tiles(page)]
        section, places = section_of(page, a), {tile['id']: dict(tile['placement']) for tile in page['tiles']}
        try:
            self.trade(page, a, elsewhere, b)
        except Refused:
            if page is not elsewhere:
                raise
            page['tiles'] = turns
            for tile in turns:
                tile['placement'] = places[tile['id']]
            if section_of(page, b) is not section:
                raise
            turned = [b if tile is a else a if tile is b else tile for tile in turns if section_of(page, tile) is section]
            page['tiles'] = [tile for tile in turns if section_of(page, tile) is not section]
            self.flow(page, turned, section['placement'] if section else None)
            self.note('They have two sizes, so the tiles around them moved up to make them fit.')
        self.touched += [a, b]

    def trade(self, page, a, elsewhere, b):
        first, second = dict(a['placement']), dict(b['placement'])
        page['tiles'].remove(a)
        elsewhere['tiles'].remove(b)
        self.stand(elsewhere, a, second['row'] + 1, second['column'] + 1)
        elsewhere['tiles'].append(a)
        self.stand(page, b, first['row'] + 1, first['column'] + 1)
        page['tiles'].append(b)

    # ----- A whole page at once

    def fill(self, page, tiles, sections, ids=()):
        """The tiles and sections of a page, in place of what it had. What names a place stands there; the rest finds its own, a
        section as large as its tiles need. `ids`: the tiles and sections of the screen before, which keep their ids; each is
        taken out of it once it is used."""
        given = len(tiles) + sum(len(data.get('tiles') or ()) for data in sections if isinstance(data, dict))
        if given > self.grid.slots:
            # A place this screen cannot have is the news then: spreading its tiles over more pages would not help.
            for place in (place_of(data.get('place')) for data in sections if isinstance(data, dict)):
                if place and not self.has_room(place):
                    raise Refused(Seats(self, page).no_room(place))
            raise Refused(f'{given} tiles do not fit on page {self.number(page["id"])}: it has {self.grid.slots} cells. Use more pages.')
        page['tiles'] = []
        page.pop('sections', None)
        ids = ids if isinstance(ids, set) else set(ids)
        make = lambda data: (data, self.made(data, kept_id(data, ids)))
        tiles = [data if isinstance(data, dict) else {'entity': data} for data in tiles]
        groups = [(self.section_in(data, ids), data, [make(tile if isinstance(tile, dict) else {'entity': tile}) for tile in data.get('tiles') or []])
                  for data in sections if self.is_section(data)]
        loose = []
        for data in tiles:
            # A tile outside the sections that names one, without a cell of its own, belongs in it.
            home = None if data.get('row') is not None or data.get('column') is not None else next(
                (members for section, _, members in groups if self.is_called(section, data.get('section'))), None)
            (loose if home is None else home).append(make(data))
        self.fill_places(page, groups, loose)
        for data, tile in loose:
            self.only_on_the_grid(tile)
        blocks = [(section, data, members) for section, data, members in groups if 'place' not in section]
        for section, data, _ in blocks:
            if None not in (data.get('row'), data.get('column'), data.get('columns'), data.get('rows')):
                section['placement'] = self.block_in(section, data)
        pinned = [(data, tile) for data, tile in loose if data.get('row') is not None or data.get('column') is not None]
        taken = set()
        for section, _, _ in groups:
            if 'placement' in section:
                taken |= page_cells(section['placement'])
        for data, tile in pinned:
            row, column = spot(data.get('row') or 1, self.grid.rows, 'row'), spot(data.get('column') or 1, self.grid.columns, 'column')
            taken |= page_cells({'row': row, 'column': column, 'columns': self.size(tile)[0], 'rows': self.size(tile)[1]})
        self.find_blocks(page, groups, taken, [self.size(tile) for data, tile in loose if (data, tile) not in pinned])
        if groups:
            page['sections'] = [section for section, _, _ in groups]
        for data, tile in pinned:
            self.stand(page, tile, data.get('row') or 1, data.get('column') or 1)
            page['tiles'].append(tile)
        for section, _, members in blocks:
            self.fill_block(page, section['placement'], members)
        self.flow(page, [tile for data, tile in loose if not any(tile is one for _, one in pinned)], None)
        self.touched += page['tiles']

    def find_blocks(self, page, groups, taken, loose):
        """A block for every section that names none."""
        open_ones = [(section, data, members) for section, data, members in groups if 'placement' not in section]
        if not open_ones:
            return
        wanted = [blocks_for([self.size(tile) for _, tile in members], self.grid, data.get('columns'), data.get('rows')) for _, data, members in open_ones]
        found = Blocks(self.grid, taken, loose).find(wanted)
        if found is None:
            need = len(taken) + sum(c * r for c, r in loose) + sum(min((c * r for c, r in blocks), default=0) for blocks in wanted)
            raise Refused(f'These sections and tiles do not fit on page {self.number(page["id"])}: it has {self.grid.columns} x {self.grid.rows} = '
                          f'{self.grid.slots} cells, and they need at least {need}, in blocks. Use smaller tiles, or more pages.')
        for (section, _, _), (row, column, columns, rows) in zip(open_ones, found):
            section['placement'] = {'row': row, 'column': column, 'columns': columns, 'rows': rows}

    def fill_block(self, page, block, members):
        """A section's tiles: those that name a cell of the page there, the rest in its free cells."""
        free = []
        for data, tile in members:
            if data.get('row') is not None or data.get('column') is not None:
                self.stand(page, tile, data.get('row') or block['row'] + 1, data.get('column') or block['column'] + 1, block)
                page['tiles'].append(tile)
            else:
                free.append(tile)
        self.flow(page, free, block)

    def flow(self, page, tiles, block):
        """Tiles in their order, each on the first place it fits; when that leaves one over, all of them packed tighter."""
        if block and not any(overlap(tile['placement'], block) for tile in page['tiles']):
            places = packs([self.size(tile) for tile in tiles], block['columns'], block['rows'])
            if places:
                for tile, (row, column) in zip(tiles, places):
                    tile['placement'].update(row=block['row'] + row, column=block['column'] + column)
                    page['tiles'].append(tile)
                return
        there = list(page['tiles'])
        for order in (tiles, sorted(tiles, key=lambda tile: -self.size(tile)[0] * self.size(tile)[1])):
            page['tiles'] = list(there)
            try:
                for tile in order:
                    self.settle(page, tile, block)
                    page['tiles'].append(tile)
                return
            except Refused as error:
                refusal = error
        raise refusal

    def arrange(self, page, order=()):
        """The tiles of a page without gaps, in their order or the one given, each section's within it."""
        first = [self.tile(ref, page)[1] for ref in order]
        self.arrange_places(page, first)
        homes = {id(tile): section_of(page, tile) for tile in page['tiles']}
        first = [tile for tile in first if id(tile) in homes]
        rest = [tile for tile, _, _ in page_layout.placed_tiles(page) if not any(tile is one for one in first)]
        page['tiles'] = [tile for tile in page['tiles'] if 'place' in (homes[id(tile)] or ())]
        for section in [*(one for one in sections_of(page) if 'place' not in one), None]:
            self.flow(page, [tile for tile in [*first, *rest] if homes[id(tile)] is section], section['placement'] if section else None)

    def group(self, page, label):
        """The tiles of a page in sections by what `label` says of each; one it says nothing of stays outside."""
        groups, outside = {}, []
        places = [one for one in sections_of(page) if 'place' in one]
        seated = [tile for one in places for tile in tiles_in(page, one)]
        for tile, _, _ in page_layout.placed_tiles(page):
            if any(tile is one for one in seated):
                continue
            word = label(tile)
            groups.setdefault(word, []).append(tile) if word and tile['appearance'].get('presentation') != 'full' else outside.append(tile)
        page['sections'], page['tiles'] = places, seated
        made = [(self.section_in({'title': word[0], **({'icon': word[1]} if word[1] else {})}), {}, [({}, tile) for tile in tiles])
                for word, tiles in groups.items()]
        self.find_blocks(page, made, set().union(*(page_cells(one['placement']) for one in places)), [self.size(tile) for tile in outside])
        page['sections'] = [*places, *(section for section, _, _ in made)]
        for section, _, members in made:
            self.fill_block(page, section['placement'], members)
        self.flow(page, outside, None)

    # ----- Sections

    @staticmethod
    def is_section(data):
        if not isinstance(data, dict):
            raise Refused('A section is an object with a title and tiles.')
        return True

    def section_in(self, data, ids=()):
        """A section of the document from what a tool was given, still without its block."""
        for key in data:
            if key not in SECTION_FIELDS:
                raise unknown('setting of a section', key, SECTION_FIELDS)
        place = place_of(data.get('place'))
        if data.get('place') is not None and place is None:
            raise unknown('place', data['place'], WORD.values())
        section = {'id': kept_id(data, ids) or new_id(), **({'place': place} if place else {'title': str(data.get('title') or '').strip()})}
        self.section_look(section, data)
        return section

    def section_look(self, section, data):
        for key, name in SECTION_KEYS.items():
            if key not in data:
                continue
            value = data[key]
            if value is None or value is False or (key != 'title' and value == ''):
                section.pop(name, None)
            else:
                section[name] = icon_in(value) if key == 'icon' else value
        if not section.get('contrast'):
            section.pop('contrastTiles', None)
        if 'place' not in section and not str(section.get('title') or '').strip():
            raise Refused('A section needs a title.')
        if 'place' in section and (extra := {'title', 'icon', 'summary', 'contrast'} & set(section)):
            raise Refused(f'The {WORD[section["place"]]} has no {", ".join(sorted(extra))}.')

    def block_in(self, section, data):
        """The block a titled section names, 1-based."""
        block = {'row': spot(data['row'], self.grid.rows, 'row'), 'column': spot(data['column'], self.grid.columns, 'column'),
                 'columns': data['columns'], 'rows': data['rows']}
        if min(block['columns'], block['rows']) < 1 or block['row'] + block['rows'] > self.grid.rows or block['column'] + block['columns'] > self.grid.columns:
            raise Refused(f'A section must lie within the {self.grid.columns} columns and {self.grid.rows} rows of the page.')
        return block

    def set_section(self, page, section, data):
        """A new section (`section` None) or other settings for one, with its tiles: those in `tiles` come into it."""
        if section.get('place') if section else data.get('place'):
            return self.set_place(page, section, data)
        if data.get('place'):
            raise Refused(f'{self.section_words(section)[0].upper()}{self.section_words(section)[1:]} has a title and stays one. Leave `section` out to put a {WORD.get(place_of(data["place"]), "place")} on the page.')
        wanted = [self.tile(ref, page)[1] for ref in data.get('tiles') or []]
        self.lift([(page, tile) for tile in wanted if Seats(self, page).place_with(tile)])
        named_block = any(data.get(key) is not None for key in ('row', 'column', 'columns', 'rows'))
        if section is None:
            section, before = self.section_in({key: value for key, value in data.items() if key != 'tiles'}), None
            inside_now = []
        else:
            before, inside_now = section, tiles_in(page, section)
            self.section_look(section, data)
        members = [*inside_now, *(tile for tile in wanted if not any(tile is one for one in inside_now))]
        if before and not named_block and not wanted:
            return section
        others = [tile for tile in page['tiles'] if not any(tile is one for one in members)]
        page['tiles'] = others
        page['sections'] = [one for one in sections_of(page) if one is not section]
        old = section.pop('placement', None)
        section['placement'] = self.room_for(page, section, {**self.unchanged(old), **{k: v for k, v in data.items() if v is not None}}, members)
        there = next((one for one in page['sections'] if overlap(one['placement'], section['placement'])), None)
        if there:
            raise Refused(f'{self.section_words(there)[0].upper()}{self.section_words(there)[1:]} stands there. To let sections trade places, write the page with replace_page: '
                          'its sections in the order you want, without rows and columns.')
        page['sections'].append(section)
        caught = [tile for tile in others if overlap(tile['placement'], section['placement'])]
        page['tiles'] = [tile for tile in others if not any(tile is one for one in caught)]
        # Cells drawn around tiles that stand there make a section of these; one that grows makes room, and they go aside.
        around = [tile for tile in caught if page_layout.inside(tile['placement'], section['placement'])] if before is None and not wanted else []
        self.flow(page, [*members, *around], section['placement'])
        for tile in caught:
            if not any(tile is one for one in page['tiles']):
                self.settle(page, tile)
                page['tiles'].append(tile)
                self.note(f'{self.entity_of(tile)} stood in the way and moved.')
        return section

    @staticmethod
    def unchanged(old):
        """The block a section had, for what a change does not name."""
        return {'row': old['row'] + 1, 'column': old['column'] + 1, 'columns': old['columns'], 'rows': old['rows']} if old else {}

    def room_for(self, page, section, data, members):
        """The block of one section on a page that has others: the one it names, else the first where its tiles fit without
        moving any other tile, else the first where only tiles that can move stand."""
        if None not in (data.get('row'), data.get('column'), data.get('columns'), data.get('rows')):
            return self.block_in(section, data)
        sizes = [self.size(tile) for tile in members]
        blocks = [page_cells(one['placement']) for one in sections_of(page)]
        fixed = set().union(*blocks) if blocks else set()
        standing = set().union(*(page_cells(tile['placement']) for tile in page['tiles'])) if page['tiles'] else set()
        rows = [spot(data['row'], self.grid.rows, 'row')] if data.get('row') is not None else range(self.grid.rows)
        columns = [spot(data['column'], self.grid.columns, 'column')] if data.get('column') is not None else range(self.grid.columns)
        for taken in (fixed | standing, fixed):
            for wide, high in blocks_for(sizes, self.grid, data.get('columns'), data.get('rows')):
                for row in rows:
                    for column in columns:
                        block = {'row': row, 'column': column, 'columns': wide, 'rows': high}
                        if row + high <= self.grid.rows and column + wide <= self.grid.columns and not page_cells(block) & taken:
                            return block
        raise Refused(f'Page {self.number(page["id"])} has no room for this section. Free cells: {self.free_words(page)}.')

    # ----- Ready

    def document(self, screen_sections=True):
        """The layout, checked by the app's own rules, or Refused with the tile that is refused by its name."""
        for page in self.pages:
            if not sections_of(page):
                page.pop('sections', None)
            elif not screen_sections:
                raise Refused('This screen draws no sections: its board has no memory for them. Its tiles can stand in the same places without.')
        if len(self.pages) > self.grid.pages:
            raise Refused(f'This screen holds {self.grid.pages} pages.')
        count = sum(len(page['tiles']) for page in self.pages)
        if count > self.grid.max_tiles:
            raise Refused(f'This screen holds {self.grid.max_tiles} tiles; this would make {count}.')
        return page_layout.validate_document(self.layout, self.grid)


def icon_in(name):
    """An icon's name, or Refused with the nearest there are."""
    name = str(name).strip().removeprefix('mdi:')
    if name not in tile_icons.ICONS:
        raise unknown('icon', name, tile_icons.ICONS)
    return name


def kept_id(data, ids):
    """The id of something that was on the screen already, once."""
    if ids and data.get('id') in ids:
        ids.discard(data['id'])
        return data['id']
    return None


def overlap(one, other):
    return bool(page_cells(one) & page_cells(other))
