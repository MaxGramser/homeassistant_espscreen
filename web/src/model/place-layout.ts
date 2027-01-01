// A page laid out around its places (docs/PAGES.md "Places"): the console and the widget column on the cells the glass has
// for them, and the rest of the page beside and below. Plain values in and out; what a person does to them is
// place-edits.ts.
import { dimensions, isKey, sizeOf } from "./layout";
import { inBlock, type SectionEdit } from "./sections";
import { sizeFor } from "./sizes";
import type { Layout, PageGrid, SectionBlock, Tile } from "../types";
import { cellsOf, isPlace, local, placeAt, same, tilesOfPlace, wants, type Place, type PlaceRules } from "./places";

type Seated = { id: string; tiles: Tile[]; light?: boolean };
export type Seats = Partial<Record<Place, Seated>>;
type Box = { row: number; column: number; columns: number; rows: number };
/** The tile at a size of the grid; a card one column wide loses a look that needs two (a forecast). */
export function at(tile: Tile, columns: number, rows: number, grid: PageGrid): Tile {
  const size = sizeFor(columns, rows, grid) ?? "single";
  if (size === sizeOf(tile)) return tile;
  const { size: _size, ...options } = tile.options ?? {};
  if (columns === 1 && ["weather", "sun"].includes(tile.entity.split(".")[0])) delete options.display;
  const next = { ...options, ...(size === "single" ? {} : { size }) };
  return { ...tile, options: next };
}
/** The heights of the column's tiles so they fill at most `rows`: the tallest give way first, down to the least each
 * takes; `held` keeps its own as long as another can give. Who is last goes when even that is too much. */
function heights(tiles: Tile[], wanted: number[], rows: number, rules: PlaceRules, held?: Tile) {
  const kept = tiles.map((tile, n) => ({ tile, rows: Math.max(rules.least(tile), wanted[n]) }));
  const total = () => kept.reduce((sum, item) => sum + item.rows, 0);
  while (total() > rows) {
    const can = kept.filter((item) => item.rows > rules.least(item.tile));
    const pick = (can.some((item) => item.tile !== held) ? can.filter((item) => item.tile !== held) : can).reduce<(typeof can)[number] | null>((best, item) => (!best || item.rows >= best.rows ? item : best), null);
    if (pick) pick.rows--;
    else {
      const last = kept.findLastIndex((item) => item.tile !== held);
      if (last < 0) break;
      kept.splice(last, 1);
    }
  }
  return kept;
}
/** The cells of one page that are taken. */
function cellsTaken(grid: PageGrid) {
  const taken = new Set<number>();
  const cells = (box: Box) => Array.from({ length: box.columns * box.rows }, (_, n) => (box.row + Math.floor(n / box.columns)) * grid.columns + box.column + (n % box.columns));
  const cover = (box: Box) => { for (const cell of cells(box)) taken.add(cell); };
  const free = (box: Box) => box.row >= 0 && box.column >= 0 && box.row + box.rows <= grid.rows && box.column + box.columns <= grid.columns
    && cells(box).every((cell) => !taken.has(cell));
  /** The first free cells of this size, in reading order. */
  const first = ({ columns, rows }: { columns: number; rows: number }): Box | null => {
    for (let row = 0; row < grid.rows; row++) for (let column = 0; column < grid.columns; column++) if (free({ row, column, columns, rows })) return { row, column, columns, rows };
    return null;
  };
  return { cover, free, first };
}
type Placed = { tile: Tile; slot: number };
/** A place on its page: its block, its tiles at their cells, and the ones it has no room for. */
type Laid = { block: SectionBlock; entries: Placed[]; out: Tile[] };
/** What an edit of a page's places asks beside the places themselves. `stay`: refused where it would send a tile off the
 * page. `high` and `row`: the rows a tile of the column is to have and the one it is to start on, where not its own;
 * `held`: the tile that keeps its height as long as another can give. */
export type SeatWishes = { stay?: boolean; high?: Map<Tile, number>; row?: Map<Tile, number>; held?: Tile };

/** The column: at the left over the whole height, its tiles as wide as it is and as high as they read well at. */
function layColumn({ id, tiles }: Seated, layout: Layout, grid: PageGrid, page: number, rules: PlaceRules, { high, row: rowFor, held }: SeatWishes): Laid {
  const columns = rules.room.columns, before = (layout.sections ?? []).find((block) => block.id === id);
  const inside = (tile: Tile) => Boolean(before && placeAt([before], tile.slot, grid));
  const kept = heights(tiles, tiles.map((tile) => high?.get(tile) ?? wants(tile, grid, inside(tile), rules)), grid.rows, rules, held);
  // Each keeps its row while the column holds them all with the free rows between; else they close up.
  const rowNow = (tile: Tile) => rowFor?.get(tile) ?? (inside(tile) ? local(tile.slot, grid).row : -1);
  const entries: Placed[] = [];
  let row = 0, spare = grid.rows - kept.reduce((sum, item) => sum + item.rows, 0);
  for (const item of kept) {
    const skip = Math.min(spare, Math.max(0, rowNow(item.tile) - row));
    row += skip; spare -= skip;
    entries.push({ tile: at(item.tile, columns, item.rows, grid), slot: page * cellsOf(grid) + row * grid.columns });
    row += item.rows;
  }
  return { block: { id, title: "", place: "widgets", page, row: 0, column: 0, columns, rows: grid.rows }, entries,
    out: tiles.filter((tile) => !kept.some((item) => item.tile === tile)) };
}
/** The console: at the top beside the column (`left`: how wide that is), its instruments one cell each. */
function layConsole({ id, tiles, light }: Seated, layout: Layout, grid: PageGrid, page: number, { room }: PlaceRules, left: number): Laid {
  const columns = grid.columns - left;
  // As many as the glass reads well with. Those that stand there already stay while the console keeps its width, also
  // where they are more (a layout made elsewhere): an edit of something else never sends one away.
  const before = (layout.sections ?? []).find((block) => block.id === id);
  const own = before?.columns === columns ? tilesOfPlace(layout, before, grid) : [];
  const most = Math.min(Math.max(room.slots(columns), own.length), columns * room.rows);
  return { block: { id, title: "", place: "console", ...(light ? { light: true } : {}), page, row: 0, column: left, columns, rows: room.rows },
    entries: tiles.slice(0, most).map((tile, n) => ({ tile: at(tile, 1, 1, grid), slot: page * cellsOf(grid) + left + Math.floor(n / columns) * grid.columns + (n % columns) })),
    out: tiles.slice(most) };
}

/** What stands on a page beside its places, moved as one: a section with its tiles, or one loose tile. `box`: where it
 * stands now, none for what comes out of a place. */
type Unit = { box: Box | null; size: { columns: number; rows: number }; block?: SectionBlock; tiles: Tile[] };
/** The page's own sections and loose tiles in reading order, each no larger than the places leave room for. */
function unitsOf(rest: Tile[], layout: Layout, grid: PageGrid, page: number, left: number, top: number): Unit[] {
  const units = (layout.sections ?? []).filter((block) => block.page === page && !isPlace(block)).map((block): Unit => ({ box: block, size: block, block,
    tiles: rest.filter((tile) => { const cell = local(tile.slot, grid); return inBlock(block, cell.row, cell.column); }) }));
  const sectioned = new Set(units.flatMap((unit) => unit.tiles)), across = grid.columns - left;
  for (const tile of rest) if (!sectioned.has(tile)) {
    const now = dimensions(sizeOf(tile), grid), columns = Math.min(now.columns, across);
    const rows = Math.min(now.rows, grid.rows - (columns === across || now.rows === grid.rows ? top : 0)), size = { columns, rows };
    const cell = local(tile.slot, grid), same = columns === now.columns && rows === now.rows;
    units.push({ box: { row: cell.row, column: cell.column, ...size }, size, tiles: [same ? tile : at(tile, columns, rows, grid)] });
  }
  return units.sort((a, b) => a.box!.row - b.box!.row || a.box!.column - b.box!.column);
}
/** A unit at `box` of page `to`. */
function putUnit(unit: Unit, box: Box, to: number, grid: PageGrid): { entries: Placed[]; block?: SectionBlock } {
  const base = to * cellsOf(grid), { block } = unit;
  if (!block) return { entries: [{ tile: unit.tiles[0], slot: base + box.row * grid.columns + box.column }] };
  return { block: { ...block, page: to, row: box.row, column: box.column }, entries: unit.tiles.map((tile) => {
    const cell = local(tile.slot, grid);
    return { tile, slot: base + (cell.row - block.row + box.row) * grid.columns + cell.column - block.column + box.column };
  }) };
}

/** Page `page` with these places and these tiles in them. The other tiles and sections keep their cells where those are
 * still theirs, else take the page's first free ones, else go together to a new page at the end; with `stay`, an edit
 * that would send any away is refused instead. A place the glass has no room for refuses the edit as well. */
export function seat(layout: Layout, grid: PageGrid, page: number, seats: Seats, rules: PlaceRules, wishes: SeatWishes = {}): SectionEdit {
  const { room } = rules, left = seats.widgets ? room.columns : 0;
  if ((seats.widgets && !left) || (seats.console && !room.rows)) return { refused: "editor.places.no_glass" };
  const laid = [...(seats.widgets ? [layColumn(seats.widgets, layout, grid, page, rules, wishes)] : []),
    ...(seats.console ? [layConsole(seats.console, layout, grid, page, rules, left)] : [])];
  const entries = laid.flatMap((place) => place.entries), blocks = laid.map((place) => place.block);
  let cells = cellsTaken(grid);
  for (const block of blocks) cells.cover(block);

  const seated = [...(seats.widgets?.tiles ?? []), ...(seats.console?.tiles ?? [])];
  const rest = layout.tiles.filter((tile) => !isKey(tile) && local(tile.slot, grid).page === page && !seated.some((one) => same(one, tile)));
  // What left a place comes last, and takes what is still free; an entity out of the column or the console is one cell.
  const units: Unit[] = [...unitsOf(rest, layout, grid, page, left, seats.console ? room.rows : 0),
    ...laid.flatMap((place) => place.out).filter((tile) => tile.id || tile.slot >= 0).map((tile) => ({ box: null, size: { columns: 1, rows: 1 }, tiles: [at(tile, 1, 1, grid)] }))];
  const put = (unit: Unit, box: Box, to: number) => {
    const done = putUnit(unit, box, to, grid);
    entries.push(...done.entries);
    if (done.block) blocks.push(done.block);
    cells.cover(box);
  };
  /** Each on the first free cells of page `to`; the ones it has no room for come back. */
  const putFirst = (list: Unit[], to: number) => list.filter((unit) => {
    const box = cells.first(unit.size);
    if (box) put(unit, box, to);
    return !box;
  });
  const moving = units.filter((unit) => {
    const stays = unit.box !== null && cells.free(unit.box);
    if (stays) put(unit, unit.box!, page);
    return !stays;
  });
  let later = putFirst(moving, page);
  if (later.length && wishes.stay) return { refused: "editor.places.page_full" };
  // The rest together on new pages behind the last.
  let to = Math.max(layout.pages ?? 1, ...layout.tiles.map((tile) => (tile.slot >= 0 && !isKey(tile) ? local(tile.slot, grid).page + 1 : 1))) - 1;
  while (later.length) {
    const waiting = later.length;
    to++;
    cells = cellsTaken(grid);
    if (to < (grid.pages ?? Infinity)) later = putFirst(later, to);
    if (later.length === waiting) return { refused: "editor.places.page_full" };
  }
  // The other pages as they are, and the keys, which have no cell.
  const touched = [...rest, ...seated], stand = (tile: Tile) => ({ tile, slot: tile.slot });
  entries.push(...layout.tiles.filter((tile) => !isKey(tile) && !touched.some((one) => same(one, tile))).map(stand), ...layout.tiles.filter(isKey).map(stand));
  return { entries, blocks: [...(layout.sections ?? []).filter((block) => block.page !== page), ...blocks] };
}
/** What stands in a page's places now. */
export function seatsNow(layout: Layout, grid: PageGrid, page: number, without?: Tile): Seats {
  const seats: Seats = {};
  for (const block of layout.sections ?? []) if (block.page === page && block.place)
    seats[block.place] = { id: block.id, light: block.light, tiles: tilesOfPlace(layout, block, grid).filter((tile) => !without || !same(tile, without)) };
  return seats;
}
