"""The console and the sidebar of a page (docs/PAGES.md, "The console and the widget column"), for a tool that puts something in
them (docs/MCP.md, "The console and the sidebar").

How large they are follows from the glass, in millimetres, and is nobody's choice: `Glass` is that rule, the firmware's
(components/smart_display/spot_rule.h) and the editor's (web/src/model/places.ts), number for number; tests/test_mcp_places.py holds
the three together. `Seats` lays a page out around them as the editor does (web/src/model/place-layout.ts)."""
import catalogue
import core
from mcp_server.place import Room, cells_of
from mcp_server.tool import Refused
from page_layout import footprint_size, placed_tiles, sections_of, tiles_in

SLOT_MM, CONSOLE_MM, SLOTS, WIDE_MM, COLUMN_MM = 30, 28, 4, 145, 52
CONSOLE, SIDEBAR = 'console', 'widgets'
# The word a person sees for a place, and every word it is called by.
WORD = {CONSOLE: 'console', SIDEBAR: 'sidebar'}
CALLED = {**dict.fromkeys(('console',), CONSOLE), **dict.fromkeys(('sidebar', 'side bar', 'widgets', 'widget column', 'side column'), SIDEBAR)}
KINDS = {CONSOLE: ('climate', 'light', 'media_player', 'vacuum', 'lock', 'cover'), SIDEBAR: ('screen.clock', 'weather', 'calendar', 'todo', 'sensor')}
TAKES = {CONSOLE: 'what is turned or switched: thermostats, lamps, media players, vacuums, locks and covers',
         SIDEBAR: 'what is read: the clock (screen.clock), the weather, calendars, to-do lists and sensors'}
PLUGIN_PLACE = {CONSOLE: 'console', SIDEBAR: 'column'}
# The rows a kind reads well at in the sidebar, its order there, and what has more to show in more rows.
HIGH = {'weather': 2, 'calendar': 2, 'todo': 2}
ORDER = ('screen', 'weather', 'calendar', 'todo')
GROWS = ('calendar', 'todo')
PLUGIN_HIGH = 3
FLAT = ('weather', 'sun')   # their other looks need a card of two columns


class Glass:
    """What a screen's glass has room for. `shape`: the screen's (core.shape_of); `foot`: what stands under the tiles where
    there is more than one page, the page bar ('bar'), the Dock ('dock') or nothing (None); `draws`: whether its board has
    these places at all; `plugin(entity)`: a plugin tile's manifest."""

    def __init__(self, shape=None, foot='bar', draws=False, plugin=lambda entity: None):
        self.shape, self.foot, self.draws, self.plugin = shape or {}, foot, draws, plugin

    def mm(self, pixels):
        return pixels * 25.4 / (self.shape.get('dpi') or 170)

    def width(self):
        return self.mm(self.shape.get('width') or 320)

    def rows(self, grid, paged):
        """The rows of the console, 0 where the glass has no room for one."""
        space = self.shape.get('spacing')
        if not self.draws or not space:
            return 0
        gap = space.get('gap_y', space['gap'])
        free = max(0, self.shape['height'] - space['top'] - (self.under(space) if paged and self.foot else space['margin']) - (grid.rows - 1) * gap)
        row, gap = self.mm((free + grid.rows // 2) // grid.rows), self.mm(gap)
        return next((n for n in range(1, grid.rows) if n * row + (n - 1) * gap >= CONSOLE_MM), 0)

    def under(self, space):
        """The height of what stands under the tiles. The Dock's differs with the way the glass hangs: [lying, standing]."""
        dock = space.get('dock') if self.foot == 'dock' else None
        return dock[self.shape['height'] > self.shape['width']] if dock else space['page_bar']

    def columns(self, grid):
        """The columns of the sidebar, 0 where the glass is too narrow."""
        width = int(self.width())
        if not self.draws or width < WIDE_MM:
            return 0
        return next((n for n in range(1, grid.columns) if n * width // grid.columns >= COLUMN_MM), 0)

    def slots(self, grid, columns):
        """How many instruments a console holds that is `columns` cells wide."""
        return min(columns, max(1, min(SLOTS, int(self.width() * columns / grid.columns) // SLOT_MM)))

    def takes(self, place, entity):
        if entity.startswith('plugin:'):
            return PLUGIN_PLACE[place] in ((self.plugin(entity) or {}).get('places') or ('grid',))
        return entity in KINDS[place] or entity.split('.')[0] in KINDS[place]

    def only_there(self, entity):
        """A plugin's tile that has no place on the grid."""
        return entity.startswith('plugin:') and 'grid' not in ((self.plugin(entity) or {}).get('places') or ('grid',))

    def least(self, entity):
        size = (self.plugin(entity) or {}).get('min') if entity.startswith('plugin:') else None
        return size[1] if size else 1

    def wants(self, entity):
        """The rows a tile reads well at in the sidebar."""
        if not entity.startswith('plugin:'):
            return HIGH.get(entity.split('.')[0], 1)
        size = (self.plugin(entity) or {}).get('max')
        return max(self.least(entity), min(PLUGIN_HIGH, size[1]) if size else 1)

    def can(self, grid, paged):
        """What a tool says of a screen: how many instruments its console holds (0: none), and whether it has a sidebar."""
        return {'console': self.slots(grid, grid.columns) if self.rows(grid, paged) else 0, 'sidebar': bool(self.columns(grid))}


def place_of(word):
    """The place a word means, or None."""
    return CALLED.get(core.loose(word).replace('_', ' ')) if word else None


def faces(entity):
    """The looks a tile has in the sidebar, the sidebar's own words first; none for one that is drawn there one way."""
    domain = entity.split('.')[0]
    if domain == 'screen' and entity != 'screen.clock':
        return []
    own = [item['key'] for item in (catalogue.of_type(domain) or {}).get('displays', ()) if item.get('column')]
    return [core.DISPLAYS[domain][0], *own] if own else []


def resize(tile, columns, rows, grid):
    """The tile at a size of the grid; one a column wide loses a look that needs two."""
    place, look = tile['placement'], tile['appearance']
    if (place['columns'], place['rows']) == (columns, rows):
        return
    place.update(columns=columns, rows=rows)
    size = footprint_size(columns, rows, grid)
    look.pop('presentation', None)
    if size != 'single':
        look['presentation'] = size
    if columns == 1 and (tile['content'].get('entityId') or '').split('.')[0] in FLAT:
        look.pop('display', None)


class Seats:
    """The console and the sidebar of one page of a draft: `on` is what stands in them, {place: [tile]}, to change before `lay`."""

    def __init__(self, draft, page):
        self.draft, self.page, self.grid, self.glass = draft, page, draft.grid, draft.glass
        self.sections = {section['place']: section for section in sections_of(page) if 'place' in section}
        self.on = {place: self.standing(section) for place, section in self.sections.items()}
        self.own = {place: len(tiles) for place, tiles in self.on.items()}

    def standing(self, section):
        """The tiles of a place in reading order."""
        if 'placement' not in section:
            return []
        inside = {id(tile) for tile in tiles_in(self.page, section)}
        return [tile for tile, _, _ in placed_tiles(self.page) if id(tile) in inside]

    def place_with(self, tile):
        return next((place for place, tiles in self.on.items() if any(tile is one for one in tiles)), None)

    def place_at(self, row, column):
        """The place a cell lies in, counted from 0."""
        return next((place for place, section in self.sections.items() if 'placement' in section and (row, column) in cells_of(section['placement'])), None)

    # ----- What goes in

    def check(self, place, tile):
        """Refused for a tile that has no business there; one that stands there already may stay."""
        entity = self.draft.entity_of(tile)
        if not self.glass.takes(place, entity) and not any(tile is one for one in self.on[place]) and self.draft.seated.get(tile['id']) != place:
            other = next((one for one in KINDS if one != place and self.glass.takes(one, entity)), None)
            raise Refused(f'{entity} does not belong in the {WORD[place]}: it takes {TAKES[place]}.'
                          + (f' The {WORD[other]} does take it.' if other else ' Put it among the other tiles of the page.'))

    def dress(self, place, tile, asked=None):
        """A tile as it comes into a place: the sidebar draws the looks it has room for, and starts with its own words."""
        looks = faces(self.draft.entity_of(tile)) if place == SIDEBAR else []
        if not looks or asked in looks:
            return
        if asked:
            self.draft.note(f'The sidebar does not draw {self.draft.entity_of(tile)} as {asked}; it can be {", ".join(looks)} there.')
        tile['appearance'].pop('display', None)
        if looks[0] != 'standard':
            tile['appearance']['display'] = looks[0]

    def seat_of(self, place, row=None, column=None):
        """Where among the tiles of a place one goes that names a cell of the page, from 0; without a cell at the end, or at its turn in
        the sidebar's own order."""
        tiles, section = self.on[place], self.sections[place]
        if row is None and column is None:
            return len(tiles)
        if place == SIDEBAR:
            return sum(tile['placement']['row'] < (row or 0) for tile in tiles)
        block = section.get('placement') or {'column': 0, 'columns': self.grid.columns}
        return min(len(tiles), max(0, (row or 0) * block['columns'] + (column if column is not None else block['column']) - block['column']))

    def add(self, place, tile, row=None, column=None, asked=None):
        self.check(place, tile)
        self.dress(place, tile, asked)
        self.on[place].insert(self.seat_of(place, row, column), tile)

    # ----- The blocks

    def block(self, place):
        """The cells of a place on this page. One that stood there on a glass that would get none now keeps its cells."""
        section, left = self.sections[place], self.block(SIDEBAR)['columns'] if place == CONSOLE and SIDEBAR in self.sections else 0
        size = self.glass.rows(self.grid, self.draft.paged(self.page)) if place == CONSOLE else self.glass.columns(self.grid)
        if not size and section['id'] in self.draft.blocks:
            old = self.draft.blocks[section['id']]
            size = old['rows'] if place == CONSOLE else old['columns']
        if not size:
            raise Refused(self.no_room(place))
        if place == CONSOLE:
            return {'row': 0, 'column': left, 'columns': self.grid.columns - left, 'rows': size}
        return {'row': 0, 'column': 0, 'columns': size, 'rows': self.grid.rows}

    def no_room(self, place):
        if not self.glass.draws:
            return f'This screen has no {WORD[place]}: its board has no memory for one. Put the tiles on the page itself.'
        if place == SIDEBAR:
            return 'This screen is too narrow for a sidebar: that needs a glass of about 15 cm wide or more, as a 7-inch one lying down. Put the tiles on the page itself, or in a console.'
        return 'This screen is too low for a console: its page would have no row left. Put the tiles on the page itself.'

    def most(self):
        """The instruments the console may have now: as many as read well, or those that stood there already."""
        block = self.block(CONSOLE)
        return min(max(self.glass.slots(self.grid, block['columns']), self.own.get(CONSOLE, 0)), block['columns'] * block['rows'])

    # ----- On the page

    def lay(self, high=(), rows=(), fill=False, spill=False, held=None):
        """The page with these places on their cells and `on` in them. The other tiles and sections stay where they stand, else they
        take the first free cells; what finds none is refused, or goes to a page of its own (`spill`). `high`, `rows`: {id(tile):
        rows} the sidebar's tiles are to have and to start on; `held`: the one that keeps its rows as long as another can give; `fill`:
        its lists take the rows that are left."""
        seated = {id(tile) for tiles in self.on.values() for tile in tiles}
        rest = [(tile, dict(tile['placement'])) for tile, _, _ in placed_tiles(self.page) if id(tile) not in seated]
        units = self.units(rest)
        for place in (SIDEBAR, CONSOLE):
            if place in self.sections:
                block = self.block(place)
                (self.lay_sidebar if place == SIDEBAR else self.lay_console)(block, *((dict(high), dict(rows), held, fill) if place == SIDEBAR else ()))
                self.sections[place]['placement'] = block
        self.page['tiles'] = [tile for place in (SIDEBAR, CONSOLE) for tile in self.on.get(place, ())]
        self.page['sections'] = [section for section in self.sections.values()]
        waiting = [unit for unit in units if not self.stay(unit)]
        later = [unit for unit in waiting if not self.settle(unit)]
        if later:
            self.elsewhere(later, spill)

    def lay_console(self, block):
        tiles, most = self.on[CONSOLE], self.most()
        if len(tiles) > most:
            raise Refused(f'The console of this screen{" beside the sidebar" if block["column"] else ""} holds {most} things, for each needs room for a finger; these are {len(tiles)}. '
                          'Keep the ones used most and put the others on the page.')
        for n, tile in enumerate(tiles):
            resize(tile, 1, 1, self.grid)
            tile['placement'].update(row=n // block['columns'], column=block['column'] + n % block['columns'])

    def lay_sidebar(self, block, high, rows, held, fill):
        tiles, name = self.on[SIDEBAR], self.draft.entity_of
        least = [self.glass.least(name(tile)) for tile in tiles]
        if sum(least) > block['rows']:
            raise Refused(f'The sidebar of this screen is {block["rows"]} rows high and these {len(tiles)} tiles need {sum(least)}. Leave one out.')
        size = [max(low, high.get(id(tile), self.glass.wants(name(tile)))) for tile, low in zip(tiles, least)]
        while sum(size) > block['rows']:   # the highest gives way first, the last of two alike
            n = max((n for n in range(len(size)) if size[n] > least[n]), key=lambda n: (id(tiles[n]) != held, size[n], n))
            size[n] -= 1
        lists = [n for n, tile in enumerate(tiles) if name(tile).split('.')[0] in GROWS] if fill else []
        spare = block['rows'] - sum(size)
        while lists and spare:
            size[min(lists, key=lambda n: size[n])] += 1
            spare -= 1
        at = 0
        for tile, height in zip(tiles, size):
            skip = min(spare, max(0, rows.get(id(tile), 0) - at))
            at, spare = at + skip, spare - skip
            resize(tile, block['columns'], height, self.grid)
            tile['placement'].update(row=at, column=0)
            at += height

    def units(self, rest):
        """What stands beside the places, each to move as one: (the section or None, its block, [(tile, where it stood)])."""
        out, inside = [], set()
        for section in sections_of(self.page):
            if 'place' not in section:
                mine = [(tile, place) for tile, place in rest if cells_of(place) <= cells_of(section['placement'])]
                inside |= {id(tile) for tile, _ in mine}
                out.append((section, dict(section['placement']), mine))
        out += [(None, place, [(tile, place)]) for tile, place in rest if id(tile) not in inside]
        return sorted(out, key=lambda unit: (unit[1]['row'], unit[1]['column']))

    def put(self, page, unit, row, column):
        section, block, tiles = unit
        for tile, place in tiles:
            tile['placement'].update(row=place['row'] - block['row'] + row, column=place['column'] - block['column'] + column)
            page['tiles'].append(tile)
        if section:
            section['placement'] = {**block, 'row': row, 'column': column}
            page.setdefault('sections', []).append(section)

    def stay(self, unit):
        """A tile or a section on the cells it had, narrower where the sidebar leaves it less."""
        section, block, tiles = unit
        if not section:
            left = self.sections[SIDEBAR]['placement']['columns'] if SIDEBAR in self.sections else 0
            top = self.sections[CONSOLE]['placement']['rows'] if CONSOLE in self.sections else 0
            wide = min(block['columns'], self.grid.columns - left)
            tall = min(block['rows'], self.grid.rows - (top if wide == self.grid.columns - left or block['rows'] == self.grid.rows else 0))
            resize(tiles[0][0], wide, tall, self.grid)
            block.update(columns=wide, rows=tall)
        if not Room(self.page, self.grid).free_block(block):
            return False
        self.put(self.page, unit, block['row'], block['column'])
        return True

    def settle(self, unit, page=None):
        """A tile or a section on the first free cells of a page, or False."""
        page = page or self.page
        found = Room(page, self.grid).first_block(unit[1]['columns'], unit[1]['rows'])
        if found:
            self.put(page, unit, *found)
        return bool(found)

    def elsewhere(self, units, spill):
        """What the page has no room for: a page of its own, behind this one."""
        draft, count = self.draft, sum(len(tiles) for _, _, tiles in units)
        if not spill:
            raise Refused(f'Page {draft.number(self.page["id"])} has no room left beside {" and ".join(f"the {WORD[place]}" for place in self.sections)} for '
                          + ', '.join(draft.entity_of(tile) for _, _, tiles in units for tile, _ in tiles) + '. Use another page, or take something away first.')
        title = (self.page['topbar']['title'].get('text') or '')[:80]
        page = draft.add_page({'title': f'{title} 2'} if title else {}, draft.pages.index(self.page) + 2)
        if any(not self.settle(unit, page) for unit in units):
            raise Refused(f'Page {draft.number(self.page["id"])} is too full for this. Take tiles away first, or lay the page out anew with replace_page.')
        draft.made_pages.append(page)
        draft.note(f'{count} tile{"" if count == 1 else "s"} no longer fitted beside it and moved to a page of {"its" if count == 1 else "their"} own, page {draft.number(page["id"])}. Tell the person.')

    # ----- What a page has for them

    def loose(self, place):
        """The page's own tiles that belong in a place, in reading order: none out of a titled section and no whole page."""
        inside = {id(tile) for section in sections_of(self.page) for tile in (tiles_in(self.page, section) if 'placement' in section else ())}
        return [tile for tile, _, _ in placed_tiles(self.page) if id(tile) not in inside and tile['appearance'].get('presentation') != 'full'
                and self.glass.takes(place, self.draft.entity_of(tile))]

    def own_choice(self, place):
        """The tiles a new place starts with, out of the page's own: in the console one of each kind first, as many as it holds; in the
        sidebar what tells and is not pressed."""
        found, kind = self.loose(place), lambda tile: self.draft.entity_of(tile).split('.')[0]
        if place == CONSOLE:
            first = list({kind(tile): tile for tile in reversed(found)}.values())
            ranked = sorted(found, key=lambda tile: not any(tile is one for one in first))
            chosen = {id(tile) for tile in ranked[:self.most()]}
            return [tile for tile in found if id(tile) in chosen]
        found = sorted((tile for tile in found if kind(tile) in ORDER), key=lambda tile: ORDER.index(kind(tile)))
        rows = self.block(SIDEBAR)['rows']
        return found[:rows]

