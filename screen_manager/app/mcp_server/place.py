"""Where a tile or a section finds room on a page (docs/MCP.md, "Placing"). Only free cells: what may stand where is
page_layout.py's to say, and it has the last word when the layout is saved.

A page is a grid of cells. A section is a block of them, and a tile stands wholly in one block or wholly outside all."""
from functools import lru_cache

from mcp_server.tool import Refused
from page_layout import inside, sections_of

# How many places the search for sections may look at before it says there is no room; far more than a page of any board needs.
MOST_STEPS = 50_000


def cells(row, column, columns, rows):
    return {(r, c) for r in range(row, row + rows) for c in range(column, column + columns)}


def cells_of(place):
    return cells(place['row'], place['column'], place['columns'], place['rows'])


class Room:
    """The free cells of a page. `skip`: tiles that are about to go somewhere else. The console and the sidebar are never free: what
    stands there is seats.py's to say."""

    def __init__(self, page, grid, skip=()):
        self.grid = grid
        gone = {id(tile) for tile in skip}
        self.taken = set()
        for tile in page['tiles']:
            if id(tile) not in gone:
                self.taken |= cells_of(tile['placement'])
        self.blocks = []
        for section in sections_of(page):
            if 'place' in section:
                self.taken |= cells_of(section['placement'])
            else:
                self.blocks.append(section['placement'])

    def fits(self, row, column, columns, rows, block=None):
        """Whether a tile of columns x rows may stand here: on free cells, wholly in one section or outside all, and in
        `block` when one is named (False: outside all)."""
        if row < 0 or column < 0 or row + rows > self.grid.rows or column + columns > self.grid.columns:
            return False
        mine = cells(row, column, columns, rows)
        if mine & self.taken:
            return False
        place = {'row': row, 'column': column, 'columns': columns, 'rows': rows}
        home = next((b for b in self.blocks if inside(place, b)), None)
        if home is None and any(mine & cells_of(b) for b in self.blocks):
            return False
        return True if block is None else home is None if block is False else home == block

    def first(self, columns, rows, block=None):
        """The first place in reading order, (row, column), or None."""
        return next(((row, column) for row in range(self.grid.rows) for column in range(self.grid.columns)
                     if self.fits(row, column, columns, rows, block)), None)

    def anywhere(self, columns, rows):
        """The first place outside the sections, else the first in one."""
        return self.first(columns, rows, False) or self.first(columns, rows)

    def free_block(self, block):
        """Whether nothing at all stands on these cells, no section either."""
        return self.fits(block['row'], block['column'], block['columns'], block['rows'], False)

    def first_block(self, columns, rows):
        return self.first(columns, rows, False)

    def free(self):
        return self.grid.slots - len(self.taken)


def bits(row, column, columns, rows, wide):
    """The cells of a place as one number, on a page `wide` cells wide: laying two on each other is then one step."""
    return ((1 << columns) - 1) * sum(1 << (r * wide) for r in range(row, row + rows)) << column


@lru_cache(4096)
def places(columns, rows, wide, high):
    """Every place of a tile of columns x rows on a field of wide x high in reading order: ((row, column), its bits)."""
    return tuple(((r, c), bits(r, c, columns, rows, wide)) for r in range(high - rows + 1) for c in range(wide - columns + 1))


def packs(sizes, columns, rows):
    """Whether tiles of these (columns, rows) fit a block, each at the first free place in reading order: their places, or
    None. The large ones may need to go first; then they do."""
    if sum(wide * high for wide, high in sizes) > columns * rows:
        return None
    for order in (range(len(sizes)), sorted(range(len(sizes)), key=lambda n: -sizes[n][0] * sizes[n][1])):
        taken, found = 0, {}
        for n in order:
            place = next((one for one in places(*sizes[n], columns, rows) if not one[1] & taken), None)
            if place is None:
                break
            taken |= place[1]
            found[n] = place[0]
        else:
            return [found[n] for n in range(len(sizes))]
    return None


def blocks_for(sizes, grid, columns=None, rows=None):
    """The blocks a section of these tiles may be, the best first: as few empty cells as possible, then nearest to a
    square, then the wider one."""
    if not sizes:
        return [(columns or min(2, grid.columns), rows or 1)]
    found = [(w, h) for w in ([columns] if columns else range(1, grid.columns + 1)) for h in ([rows] if rows else range(1, grid.rows + 1))
             if packs(sizes, w, h) is not None]
    return sorted(found, key=lambda block: (block[0] * block[1], abs(block[0] - block[1]), -block[0]))


class Blocks:
    """Places for the sections that name none, so that all of them and the tiles outside fit: one after the other in
    reading order, and back a step when the rest no longer fits. It runs in the app's one loop, so it looks at MOST_STEPS places in all
    and then says there is no room."""

    def __init__(self, grid, taken, loose):
        self.grid, self.steps = grid, 0
        self.taken = sum(bits(row, column, 1, 1, grid.columns) for row, column in taken)
        self.loose = sorted(loose, key=lambda size: -size[0] * size[1])

    def find(self, wanted):
        """`wanted`: per section its possible blocks. [(row, column, columns, rows)] or None."""
        # What the sections from the n-th on and the loose tiles need at least; with fewer cells left there is nothing to look for.
        need = [sum(columns * rows for columns, rows in self.loose)]
        for blocks in reversed(wanted):
            need.insert(0, need[0] + min((columns * rows for columns, rows in blocks), default=0))
        return self.next(wanted, need, self.taken, 0) if all(wanted) else None

    def next(self, wanted, need, taken, n):
        if self.grid.slots - taken.bit_count() < need[n]:
            return None
        if n == len(wanted):
            return [] if self.loose_fit(taken) else None
        for columns, rows in wanted[n]:
            for (row, column), mine in places(columns, rows, self.grid.columns, self.grid.rows):
                self.steps += 1
                if self.steps > MOST_STEPS:
                    return None
                if mine & taken:
                    continue
                rest = self.next(wanted, need, taken | mine, n + 1)
                if rest is not None:
                    return [(row, column, columns, rows), *rest]
        return None

    def loose_fit(self, taken):
        for columns, rows in self.loose:
            for _, mine in places(columns, rows, self.grid.columns, self.grid.rows):
                self.steps += 1
                if not mine & taken:
                    taken |= mine
                    break
            else:
                return False
        return True


def spot(value, last, what):
    """A row or a column as people count it, from 1, as the page keeps it, from 0."""
    if type(value) is not int or not 1 <= value <= last:
        raise Refused(f'The {what} must be from 1 to {last} on this screen.')
    return value - 1
