"""The grid of a screen's pages: how many cells, where a tile of a size may stand, and how many tiles and pages a screen
takes (docs/RESPONSIVE.md, docs/PAGES.md). tests/test_grid.py"""
import re

from i18n import t
from core.versions import (CLIMATE_RANGE_MIN_FIRMWARE, ENTITY_REPEAT_MIN_FIRMWARE, FREE_PAGES_MIN_FIRMWARE,
                           NO_TITLE_MIN_FIRMWARE, PAGE_TILE_REPEAT_MIN_FIRMWARE)


# One tile per slot, a tile over the whole page and the screen.page tile (firmware 0.2.62+). How many tiles a
# screen holds follows from its grid (Grid.max_tiles below): 48 on the boards that shipped first.
LEGACY_MAX_TILES = 20
FULL_PAGE_MIN_FIRMWARE = (0, 2, 62)

# Twenty tiles from firmware 0.2.7, ten before.
TWENTY_TILES_MIN_FIRMWARE = (0, 2, 7)
FIRST_MAX_TILES = 10

# ----- The grid of a screen's pages -----
# A page is a grid of cells, and each screen has its own: two columns of three on the boards that shipped first,
# three by three on a 800 x 480 panel, whatever a later board's glass asks for. A tile's `slot` is its absolute
# cell (page * cells + row * columns + column); a wide tile starts in a column that has a cell to its right and
# covers both; a full tile (firmware 0.2.62+) starts a page and covers every cell of it. Empty cells are allowed.
#
# The rules are the firmware's (components/smart_display/runtime_model.h): the same pages whatever the grid, and never
# more tiles on one screen than its board takes, so a page need not be full (firmware 0.18.0+). That is eight pages and
# 64 tiles, or what the screen says in its hello on a board with more (firmware 0.34.0+, page_delivery.Sender: max_pages,
# max_tiles; Manager.ceilings). Older firmware had as many pages as 64 tiles fill (legacy_pages): seven of nine cells,
# three of twenty. Everything that counts cells, rows, pages or tiles goes through the screen's Grid
# (`Manager.grid_of(screen)`); DEFAULT_GRID is the two by three of the first boards, which is also what every layout
# stored before app 0.2.94 was made on.
FIRMWARE_MAX_PAGES = 8
FIRMWARE_MAX_TILES = 64

# The items one page's top bar holds: six, or what the screen's hello says on a board with room for more (firmware 0.34.0+,
# max_bar_items); the glass's width decides how many of them show (header_bar::place, the editor's topbar.ts).
FIRMWARE_MAX_BAR_ITEMS = 6

# The most any board may state (page_protocol.h): what a stored layout is held to when no screen is there to ask, so a
# layout made for a board with more pages still loads whatever is connected, and a save is held to the screen's own.
STORE_MAX_PAGES = 32
STORE_MAX_TILES = 1024

# A page holds at most this many sections (docs/PAGES.md "Sections"), and a screen that draws them names this feature in
# its hello (firmware module sections, the full tier only).
STORE_MAX_SECTIONS = 16
SECTIONS_FEATURE = 'sections'
# A screen that also draws a page's console and widget column (docs/PAGES.md "The console and the widget column").
PLACES_FEATURE = 'places'
# A screen on which a plugin's tile over the whole page can take the page over (docs/PLUGINS.md "Takeover"), and one on
# which a media player's does (docs/MEDIA_SHOW.md).
TAKEOVER_FEATURE = 'takeover'
MEDIA_TAKEOVER_FEATURE = 'media_takeover'


def sections_drawn(features):
    """What a screen with these features draws of a page's sections: 0 nothing, 1 the titled blocks, 2 the console and
    the widget column too."""
    return 0 if SECTIONS_FEATURE not in features else 2 if PLACES_FEATURE in features else 1


def takes_page(options, grid, features, feature):
    """Whether a tile that can take the page over does (docs/PLUGINS.md "Takeover"), the one place that says it: over the
    whole page, or on every cell of it where the page's `grid` is given, on a screen whose hello names `feature`, unless
    switched off."""
    size = options.get('size', 'single')
    return (feature in (features or ()) and options.get('takeover') is not False
            and (size == 'full' or (grid is not None and grid.whole(size))))


STORE_MAX_BAR_ITEMS = 16


class Grid:
    __slots__ = ('columns', 'rows', 'page_cap', 'tile_cap', 'bar_cap')

    def __init__(self, columns=2, rows=3, pages=FIRMWARE_MAX_PAGES, tiles=FIRMWARE_MAX_TILES, bar_items=FIRMWARE_MAX_BAR_ITEMS):
        columns, rows = int(columns), int(rows)
        if columns < 1 or rows < 1 or columns * rows > FIRMWARE_MAX_TILES:
            raise ValueError(f'no screen holds a page of {columns} x {rows} cells')
        self.columns, self.rows = columns, rows
        # The pages and tiles the screen takes (its hello, for_firmware); the cells alone say nothing about them any more.
        self.page_cap = max(1, min(STORE_MAX_PAGES, int(pages)))
        self.tile_cap = max(1, min(STORE_MAX_TILES, int(tiles)))
        self.bar_cap = max(1, min(STORE_MAX_BAR_ITEMS, int(bar_items)))

    def with_ceilings(self, pages, tiles, bar_items=FIRMWARE_MAX_BAR_ITEMS):
        """The same cells with these ceilings (a screen's hello, Manager.ceilings)."""
        return Grid(self.columns, self.rows, pages, tiles, bar_items)

    @property
    def bar_items(self):
        """The items one page's top bar takes."""
        return self.bar_cap

    def for_firmware(self, version):
        """The same cells with the pages and tiles firmware `version` takes (page_limit): this grid's own from 0.18.0,
        fewer pages and 64 tiles before."""
        new = (version or (0, 0, 0)) >= FREE_PAGES_MIN_FIRMWARE
        return Grid(self.columns, self.rows, page_limit(version, self), self.tile_cap if new else FIRMWARE_MAX_TILES,
                    self.bar_cap if new else FIRMWARE_MAX_BAR_ITEMS)

    def __eq__(self, other):
        return isinstance(other, Grid) and (self.columns, self.rows) == (other.columns, other.rows)

    def __hash__(self):
        return hash((self.columns, self.rows))

    def __repr__(self):
        return f'Grid({self.columns}x{self.rows})'

    @property
    def slots(self):
        """The cells of one page."""
        return self.columns * self.rows

    @property
    def pages(self):
        return self.page_cap

    @property
    def legacy_pages(self):
        """The pages firmware before 0.18.0 takes on this grid: as many as 64 tiles fill, eight at most."""
        return min(FIRMWARE_MAX_PAGES, FIRMWARE_MAX_TILES // self.slots)

    @property
    def max_slots(self):
        return self.pages * self.slots

    @property
    def max_tiles(self):
        return min(self.tile_cap, self.max_slots)

    @property
    def wide_span(self):
        """A wide tile takes two cells, or the one there is on a single-column screen."""
        return min(2, self.columns)

    def dimensions(self, size):
        """Width and height in grid cells, independent of the tile's content."""
        if size == 'full': return self.columns, self.rows
        if size in ('wide', True): return self.wide_span, 1
        if size == 'tall': return 1, 2
        if size == 'square': return 2, 2
        span = span_of(size)
        if span: return span
        return 1, 1

    def whole(self, size):
        """Whether a tile of `size` takes every cell of a page, whatever the size is called."""
        return self.dimensions(size) == (self.columns, self.rows)

    def cells(self, size):
        columns, rows = self.dimensions(size)
        return columns * rows

    def fits(self, slot, size):
        columns, rows = self.dimensions(size)
        return (type(slot) is int and 0 <= slot < self.max_slots
                and (size != 'full' or slot % self.slots == 0)
                and slot % self.columns + columns <= self.columns
                and slot % self.slots // self.columns + rows <= self.rows)

    def page_start(self, slot):
        return slot - slot % self.slots

    def wide_fits(self, slot):
        """Whether a wide tile may start here: a cell beside it in the same row, or a single column."""
        return self.columns == 1 or slot % self.columns <= self.columns - 2

    def footprint(self, slot, size):
        """The cells a tile of `size` takes from `slot` (True still means wide)."""
        if size == 'full':
            return tuple(range(self.page_start(slot), self.page_start(slot) + self.slots))
        columns, rows = self.dimensions(size)
        return tuple(slot + row * self.columns + column for row in range(rows) for column in range(columns))

    def pack(self, tiles):
        """In-order packing, the rule before explicit positions and what firmware without `slots` still does:
        fill left to right, a wide card that would straddle two rows starts the next, a full one a new page."""
        position, slots, taken = 0, [], set()
        for tile in tiles:
            size = tile_size(tile)
            columns, rows = self.dimensions(size)
            if columns > self.columns or rows > self.rows:
                raise ValueError(t('addon.errors.layout.eight_pages'))
            while not self.fits(position % self.slots, size) or taken.intersection(self.footprint(position, size)):
                position += 1
            slots.append(position)
            taken.update(self.footprint(position, size))
            position += self.dimensions(size)[0]
        return slots

    def holds(self, tiles):
        """Whether every stored position is a cell of this grid that a tile of its size may start in."""
        for tile in tiles:
            slot, size = tile.get('slot'), tile_size(tile)
            if type(slot) is not int or not 0 <= slot < self.max_slots:
                return False
            if not self.fits(slot, size):
                return False
        return True

    def page_of(self, slot):
        return slot // self.slots

    def row_of(self, slot):
        """The row within its page, counted from 1 as people do."""
        return slot % self.slots // self.columns + 1

    def column_of(self, slot):
        """The column, counted from 1."""
        return slot % self.columns + 1

    def column_word(self, slot):
        """The column as the layout sensor names it: left and right on a two-column screen, the number elsewhere."""
        return ('left', 'right')[slot % 2] if self.columns == 2 else self.column_of(slot)

    def slot_at(self, page, row, column):
        """The cell at `row` and `column` of `page`, all three counted from the first."""
        return page * self.slots + (row - 1) * self.columns + (column - 1)


DEFAULT_GRID = Grid(2, 3)

# The first boards' numbers, for what has no screen in hand (the store, a test); anything per screen asks its grid.
SLOTS_PER_PAGE = DEFAULT_GRID.slots
MAX_PAGES = DEFAULT_GRID.pages
MAX_SLOTS = DEFAULT_GRID.max_slots
MAX_TILES = DEFAULT_GRID.max_tiles
TILE_SIZES_ON_SCREEN = ('single', 'wide', 'tall', 'square', 'full')

# A span (app 0.4.32, firmware 0.19.0): "CxR", a tile of C columns and R rows, set with the tile's handles. The five
# names keep their sizes; a span is every other rectangle smaller than the grid, and a screen says in its hello which
# of them its grid takes (tile_sizes), so an older screen is never sent one.
SPAN = re.compile(r'^([1-9])x([1-9])$')


def span_of(size):
    """(columns, rows) of a span such as "3x2", or None for a name or anything else."""
    found = SPAN.match(size) if isinstance(size, str) else None
    return (int(found[1]), int(found[2])) if found else None


def span_offered(columns, rows, grid):
    """Whether a grid takes this rectangle as a span: smaller than the grid, and more than the names say (2 x 2)."""
    return columns <= grid.columns and rows <= grid.rows and (columns, rows) != (grid.columns, grid.rows) and (columns > 2 or rows > 2)


def sizes_on(grid):
    """The sizes a screen on this grid takes, as its hello says them (tile_sizes, packages/core.yaml): the names that fit
    and every span the grid offers. For a screen given another grid with its layout (firmware 0.53.0+), whose hello
    still names the sizes of the grid it is on."""
    names = {'single', 'wide', 'full'} | ({'tall'} if grid.rows >= 2 else set()) | ({'square'} if grid.columns >= 2 and grid.rows >= 2 else set())
    return names | {f'{c}x{r}' for c in range(1, grid.columns + 1) for r in range(1, grid.rows + 1) if span_offered(c, r, grid)}


def is_size(size):
    return size in TILE_SIZES_ON_SCREEN or span_of(size) is not None


def size_rows(size):
    """How many rows a size is high, apart from the whole page: tall and square two, a span its own."""
    span = span_of(size)
    return span[1] if span else 2 if size in ('tall', 'square') else 1


def size_columns(size):
    """How many columns a size is wide, apart from the whole page and a wide tile's grid: a span its own."""
    span = span_of(size)
    return span[0] if span else 2 if size in ('wide', 'square') else 1


def tile_size(tile):
    """The symbolic presentation size; dimensions are resolved by the screen's grid."""
    size = tile.get('options', {}).get('size', 'single')
    return size if is_size(size) else 'single'


def is_full(tile):
    return tile_size(tile) == 'full'


def page_start(slot, grid=DEFAULT_GRID):
    return grid.page_start(slot)


def footprint(slot, size, grid=DEFAULT_GRID):
    """The cells a tile of `size` takes from `slot` (True still means wide)."""
    return grid.footprint(slot, size)


def pack_slots(tiles, grid=DEFAULT_GRID):
    """In-order packing on the screen's grid (Grid.pack)."""
    return grid.pack(tiles)


def packed_slots(tiles, grid=DEFAULT_GRID):
    """pack_slots for tiles that must fit on the screen: ValueError when the packing runs past the last page (48
    tiles with one of them double-width, or 43 with one full-page tile, on a two by three screen), before a save or
    an event stores it (app 0.2.78; the save used to fail later with "Invalid tile position")."""
    slots = grid.pack(tiles)
    if any(grid.footprint(slot, tile_size(tile))[-1] >= grid.max_slots for tile, slot in zip(tiles, slots)):
        raise ValueError(t('addon.errors.layout.eight_pages'))
    return slots


def has_gaps(tiles, grid=DEFAULT_GRID):
    """True when the stored positions differ from the in-order packing, so firmware
    before 0.2.26 (which ignores `slots`) would show another arrangement."""
    return [t.get('slot') for t in tiles] != grid.pack(tiles)


def page_limit(version, grid=DEFAULT_GRID):
    """How many pages firmware `version` (a tuple, or None when unknown) takes on a screen with this grid: the grid's
    own from firmware 0.18.0 (eight, or what the screen's hello says), as many as 64 tiles fill before."""
    return grid.pages if (version or (0, 0, 0)) >= FREE_PAGES_MIN_FIRMWARE else grid.legacy_pages


def tile_limit(version, grid=DEFAULT_GRID):
    """How many tiles firmware `version` (a tuple, or None when unknown) takes on a screen with this grid: the grid's
    ceiling over its pages (firmware 0.18.0+: 64, or what the screen's hello says), one per cell of its pages (0.2.62+),
    twenty from 0.2.7, ten before."""
    version = version or (0, 0, 0)
    if version >= FREE_PAGES_MIN_FIRMWARE: return grid.max_tiles
    return grid.legacy_pages * grid.slots if version >= FULL_PAGE_MIN_FIRMWARE else LEGACY_MAX_TILES if version >= TWENTY_TILES_MIN_FIRMWARE else FIRST_MAX_TILES


def firmware_features(version, grid=DEFAULT_GRID):
    """What the editor may offer a screen with firmware `version` (a tuple, or None): the tile limit, full-page and
    navigation tiles, the same navigation tile on several pages, any entity on several tiles and a screen without a
    title."""
    version = version or (0, 0, 0)
    return {'tile_limit': tile_limit(version, grid), 'page_limit': page_limit(version, grid), 'full_page': version >= FULL_PAGE_MIN_FIRMWARE,
            'page_tiles_repeat': version >= PAGE_TILE_REPEAT_MIN_FIRMWARE,
            'entity_tiles_repeat': version >= ENTITY_REPEAT_MIN_FIRMWARE, 'no_title': version >= NO_TITLE_MIN_FIRMWARE,
            # A thermostat with only a range on its -/+ (drawn_controls sends older screens the tile without them).
            'climate_range': version >= CLIMATE_RANGE_MIN_FIRMWARE}
