"""Where a tile or a section finds room on a page (docs/MCP.md, "Placing"). Only free cells: what may stand where is
page_layout.py's to say, and it has the last word when the layout is saved.

A page is a grid of cells. A section is a block of them, and a tile stands wholly in one block or wholly outside all."""
from mcp_server.tool import Refused
from page_layout import inside, sections_of

# How many places the search for sections may try before it says there is no room; far more than a page of any board needs.
MOST_TRIES = 20000


def cells(row, column, columns, rows):
    return {(r, c) for r in range(row, row + rows) for c in range(column, column + columns)}


def cells_of(place):
    return cells(place['row'], place['column'], place['columns'], place['rows'])


class Room:
    """The free cells of a page. `skip`: tiles that are about to go somewhere else."""

    def __init__(self, page, grid, skip=()):
        self.grid = grid
        gone = {id(tile) for tile in skip}
        self.taken = set()
        for tile in page['tiles']:
            if id(tile) not in gone:
                self.taken |= cells_of(tile['placement'])
        self.blocks = [section['placement'] for section in sections_of(page)]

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

    def take(self, row, column, columns, rows):
        self.taken |= cells(row, column, columns, rows)

    def free(self):
        return self.grid.slots - len(self.taken)


def packs(sizes, columns, rows):
    """Whether tiles of these (columns, rows) fit a block, each at the first free place in reading order: their places, or
    None. The large ones may need to go first; then they do."""
    for order in (range(len(sizes)), sorted(range(len(sizes)), key=lambda n: -sizes[n][0] * sizes[n][1])):
        taken, found = set(), {}
        for n in order:
            wide, high = sizes[n]
            spot = next(((r, c) for r in range(rows - high + 1) for c in range(columns - wide + 1)
                         if not cells(r, c, wide, high) & taken), None)
            if spot is None:
                break
            taken |= cells(*spot, wide, high)
            found[n] = spot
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
    reading order, and back a step when the rest no longer fits."""

    def __init__(self, grid, taken, loose):
        self.grid, self.taken, self.loose, self.tries = grid, frozenset(taken), loose, 0

    def find(self, wanted, taken=None, n=0):
        """`wanted`: per section its possible blocks. [(row, column, columns, rows)] or None."""
        taken = self.taken if taken is None else taken
        if n == len(wanted):
            return [] if self.loose_fit(taken) else None
        for columns, rows in wanted[n]:
            for row in range(self.grid.rows - rows + 1):
                for column in range(self.grid.columns - columns + 1):
                    self.tries += 1
                    if self.tries > MOST_TRIES:
                        return None
                    mine = cells(row, column, columns, rows)
                    if mine & taken:
                        continue
                    rest = self.find(wanted, taken | mine, n + 1)
                    if rest is not None:
                        return [(row, column, columns, rows), *rest]
        return None

    def loose_fit(self, taken):
        taken = set(taken)
        for columns, rows in sorted(self.loose, key=lambda size: -size[0] * size[1]):
            spot = next(((r, c) for r in range(self.grid.rows - rows + 1) for c in range(self.grid.columns - columns + 1)
                         if not cells(r, c, columns, rows) & taken), None)
            if spot is None:
                return False
            taken |= cells(*spot, columns, rows)
        return True


def spot(value, last, what):
    """A row or a column as people count it, from 1, as the page keeps it, from 0."""
    if type(value) is not int or not 1 <= value <= last:
        raise Refused(f'The {what} must be from 1 to {last} on this screen.')
    return value - 1
