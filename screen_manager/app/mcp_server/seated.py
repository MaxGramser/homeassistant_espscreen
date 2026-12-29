"""What a draft does with the console and the sidebar of a page (docs/MCP.md, "The console and the sidebar"): tiles that come in,
leave, change places or go, each time with the whole page laid out around them again (seats.py). Draft has these beside its own."""
from mcp_server.place import spot
from mcp_server.seats import CONSOLE, SIDEBAR, TAKES, WORD, Seats, resize
from mcp_server.tool import Refused
from page_layout import sections_of, tiles_in

# What a place has no say in: where it stands and how large it is.
SIZES = ('row', 'column', 'columns', 'rows')


def cell(data):
    """The cell a tile names, from 0: (row, column), each None when it names none."""
    return tuple(None if data.get(key) is None else data[key] - 1 for key in ('row', 'column'))


class Seated:
    """`self` is a Draft (draft.py)."""

    def paged(self, page):
        """Whether the screen has more than one page, so a bar to turn them: the empty page a screen starts with goes once there is another."""
        return sum(one is page or one is not self.starter for one in self.pages) > 1

    def has_room(self, place):
        """Whether one more page of this screen could have this place."""
        return bool(self.glass.columns(self.grid) if place == SIDEBAR else self.glass.rows(self.grid, self.starter is None))

    def place_for(self, page, data, section=None):
        """The place of a page a tile is meant for: the section it names, or the one its cell lies in."""
        if section:
            return section.get('place')
        row, column = cell(data)
        return None if row is None and column is None else Seats(self, page).place_at(row or 0, column or 0)

    def in_place(self, data):
        """Marks what a tool gave for the console or the sidebar: such a tile has no size or look of a card (looks.dress)."""
        self.placed.add(id(data))

    def height(self, data, tile):
        """The rows somebody asked for in the sidebar, or None. One that stood there keeps its own; of a new one a wide card is no wish."""
        rows = tile['placement']['rows']
        return rows if data.get('size') is not None and (data.get('id') or rows > 1) else None

    def only_on_the_grid(self, tile):
        entity = self.entity_of(tile)
        if self.glass.only_there(entity):
            raise Refused(f'{entity} is made for the sidebar and stands nowhere else on a page: name `section`: "sidebar" (set_section with place "sidebar" makes one).')

    # ----- In

    def put_in(self, page, place, data, tile):
        """A new tile into a place that is there."""
        self.in_place(data)
        seats = Seats(self, page)
        high = self.heights(seats)
        seats.add(place, tile, *cell(data), data.get('display'))
        if self.height(data, tile):
            high[id(tile)] = self.height(data, tile)
        seats.lay(high)

    @staticmethod
    def heights(seats):
        """The rows the tiles of the sidebar have now."""
        return {id(tile): tile['placement']['rows'] for tile in seats.on.get(SIDEBAR, ())}

    def fill_places(self, page, groups, loose):
        """The console and the sidebar of a page that is laid out anew, with the tiles they name and those given on their cells. What
        of `loose` went in is taken out of it."""
        groups = [(section, data, members) for section, data, members in groups if 'place' in section]
        if not groups:
            return
        page['sections'] = [section for section, _, _ in groups]
        if len({section['place'] for section, _, _ in groups}) < len(groups):
            raise Refused('A page has one console and one sidebar at most.')
        seats = Seats(self, page)
        for section, data, _ in groups:
            self.no_size(section, data)
            section['placement'] = seats.block(section['place'])
        high, rows = {}, {}
        for section, _, members in groups:
            place = section['place']
            members += [one for one in loose if None not in cell(one[0]) and seats.place_at(*cell(one[0])) == place]
            loose[:] = [one for one in loose if not any(one is mine for mine in members)]
            last = self.grid.slots
            members.sort(key=lambda one: tuple(last if at is None else at for at in cell(one[0])))
            for data, tile in members:
                self.in_place(data)
                seats.check(place, tile)
                seats.dress(place, tile, data.get('display'))
                seats.on[place].append(tile)
                if self.height(data, tile):
                    high[id(tile)] = self.height(data, tile)
                if data.get('row') is not None:
                    rows[id(tile)] = data['row'] - 1
            if not members and section['id'] not in self.blocks:
                raise Refused(f'Name the tiles of the {WORD[place]}.')
        self.kept(seats)
        seats.lay(high, rows, fill=not high and not rows)

    def kept(self, seats):
        """A console that held more than reads well on this glass keeps what it held."""
        seats.own = {place: sum(self.seated.get(tile['id']) == place for tile in tiles) for place, tiles in seats.on.items()}

    def no_size(self, section, data):
        """A place has the size the glass gives it: said once when somebody asks for another."""
        old = self.blocks.get(section['id'])
        asked = {key: data[key] for key in SIZES if data.get(key) is not None}
        if asked and not (old and all(asked[key] == old[key] + (key in ('row', 'column')) for key in asked)):
            self.note(f'The {WORD[section["place"]]} has a place and a size of its own on every screen, so {", ".join(asked)} did nothing.')

    # ----- A place put on a page, or changed

    def set_place(self, page, section, data):
        """The console or the sidebar put on a page, with `tiles` in it or with what the page has for it, or `tiles` added to one."""
        wanted = [self.tile(ref, page)[1] for ref in data.get('tiles') or []]
        new = section is None
        if new:
            section = self.section_in({key: value for key, value in data.items() if key != 'tiles'})
            if any(one.get('place') == section['place'] for one in sections_of(page)):
                raise Refused(f'Page {self.number(page["id"])} has a {WORD[section["place"]]} already: name it in `section` to change it.')
            page['sections'] = [*sections_of(page), section]
        else:
            self.section_look(section, data)
        self.no_size(section, data)
        if not new and not wanted:
            return section
        place, seats = section['place'], Seats(self, page)
        high = self.heights(seats)
        if new and not wanted:
            wanted = self.begins(page, place) + seats.own_choice(place)
        if not wanted:
            raise Refused(f'Nothing on page {self.number(page["id"])} belongs in the {WORD[place]}: it takes {TAKES[place]}. Put such a tile on the page first, or give '
                          'the page its console or sidebar with their tiles in replace_page.')
        for tile in wanted:
            seats.check(place, tile)
            here = seats.place_with(tile)
            if here:
                seats.on[here] = [one for one in seats.on[here] if one is not tile]
            if here != place:
                seats.dress(place, tile)
                high.pop(id(tile), None)
            seats.on[place].append(tile)
        self.drop_empty(page, seats, (place,))
        seats.lay(high, fill=new, spill=True)
        return section

    def begins(self, page, place):
        """A sidebar starts with the time, where the page has no clock."""
        if place != SIDEBAR or any(self.entity_of(tile) == 'screen.clock' for tile in page['tiles']):
            return []
        clock = self.made({'entity': 'screen.clock'})
        self.note('The sidebar starts with the clock; take it off with remove_tiles when the person wants it without.')
        return [clock]

    # ----- Out

    def drop_empty(self, page, seats, but=()):
        """A place whose last tile left goes with it. `but`: those that something is about to go into."""
        for place in [place for place, tiles in seats.on.items() if not tiles and place not in but]:
            if seats.own.get(place):
                page['sections'] = [one for one in page['sections'] if one is not seats.sections[place]]
                del seats.on[place], seats.sections[place]
                self.note(f'The {WORD[place]} was empty, so it is gone too.')

    def lift(self, gone, awaits=()):
        """[(page, tile)] off their pages. A console or a sidebar closes up behind what left it; what comes out of one is one cell.
        `awaits`: {(id(page), place)} that get a tile in a moment, so they stay when they are empty."""
        out = {id(tile) for _, tile in gone}
        for page in {id(page): page for page, _ in gone}.values():
            seats = Seats(self, page)
            left = [tile for tiles in seats.on.values() for tile in tiles if id(tile) in out]
            page['tiles'] = [tile for tile in page['tiles'] if id(tile) not in out]
            if left:
                high = self.heights(seats)
                seats.on = {place: [tile for tile in tiles if id(tile) not in out] for place, tiles in seats.on.items()}
                self.drop_empty(page, seats, [place for where, place in awaits if where == id(page)])
                for tile in left:
                    resize(tile, 1, 1, self.grid)
                seats.lay(high)

    def remove_section(self, page, section, tiles_too=False):
        """A section off its page; its tiles stay where they stand, or go too. Without the sidebar the console has the whole top."""
        inside = tiles_in(page, section)
        gone = [tile for tile in inside if tiles_too or self.glass.only_there(self.entity_of(tile))]
        if gone and not tiles_too:
            self.note(f'{", ".join(self.entity_of(tile) for tile in gone)} lives in the sidebar alone, so it is gone too.')
        page['tiles'] = [tile for tile in page['tiles'] if not any(tile is one for one in gone)]
        page['sections'] = [one for one in sections_of(page) if one is not section]
        if section.get('place') == SIDEBAR:
            seats = Seats(self, page)
            if CONSOLE in seats.on:
                seats.lay(spill=True)

    # ----- Around

    def move_in(self, to, place, tile, data, came):
        """A tile that was lifted into a place. `came`: it stood in that place before, so it keeps its look."""
        seats = Seats(self, to)
        high = self.heights(seats)
        if came:
            seats.on[place].insert(seats.seat_of(place, *cell(data)), tile)
            high[id(tile)] = came
        else:
            seats.add(place, tile, *cell(data))
        seats.lay(high)

    def swap_seats(self, one, other):
        """Two tiles in each other's place of which one at least stands in a console or a sidebar."""
        (page, a), (elsewhere, b) = one, other
        seats = {id(page): Seats(self, page)}
        seats.setdefault(id(elsewhere), Seats(self, elsewhere))
        home, away = seats[id(page)].place_with(a), seats[id(elsewhere)].place_with(b)
        high = {id(tile): tile['placement']['rows'] for mine in seats.values() for tile in mine.on.get(SIDEBAR, ())}
        cells = {id(tile): dict(tile['placement']) for tile in (a, b)}
        for where, place, old, new, came in ((page, home, a, b, away), (elsewhere, away, b, a, home)):
            if place:
                mine = seats[id(where)]
                mine.check(place, new)
                if came != place:
                    mine.dress(place, new)
                    high.pop(id(new), None)
        lists = [(seats[id(where)], place, next(n for n, tile in enumerate(seats[id(where)].on[place]) if tile is old), new)
                 for where, place, old, new in ((page, home, a, b), (elsewhere, away, b, a)) if place]
        for mine, place, n, new in lists:
            mine.on[place][n] = new
        for where in {id(page): page, id(elsewhere): elsewhere}.values():
            where['tiles'] = [tile for tile in where['tiles'] if tile is not a and tile is not b]
        for mine in seats.values():
            if mine.on:
                mine.lay(high)
        for where, place, old, new in ((page, home, a, b), (elsewhere, away, b, a)):
            if not place:
                self.only_on_the_grid(new)
                resize(new, 1, 1, self.grid)
                self.stand(where, new, cells[id(old)]['row'] + 1, cells[id(old)]['column'] + 1)
                where['tiles'].append(new)

    def arrange_places(self, page, first):
        """The places of a page tidied: those of `first` that stand in one come first there, and a block of a wrong size gets its own."""
        seats = Seats(self, page)
        if not seats.on:
            return
        high = self.heights(seats) if SIDEBAR in seats.on and seats.sections[SIDEBAR]['placement'] == seats.block(SIDEBAR) else {}
        for place, tiles in seats.on.items():
            named = [tile for tile in first if any(tile is one for one in tiles)]
            seats.on[place] = [*named, *(tile for tile in tiles if not any(tile is one for one in named))]
        seats.lay(high, spill=True)

    def check_cell(self, data):
        for key, last in (('row', self.grid.rows), ('column', self.grid.columns)):
            if data.get(key) is not None:
                spot(data[key], last, key)

