// A page's two places of its own (docs/PAGES.md "The console and the widget column"): the console, a block of round
// instruments at the top with the top bar in it, and the widget column, words on the page at its left. Both are blocks of
// the page as a section is (model/sections.ts), with a `place` instead of a title. What a glass has room for is the
// firmware's own rule, in millimetres (components/smart_display/spot_rule.h; web/tests/places.spec.ts holds the two
// together); what each takes, and how the page makes room, is here and only here. Pure: the draft in, an edit out.
import { columnFaces } from "./catalogue";
import { dimensions, isKey, sizeOf } from "./layout";
import { instanceId, adaptGrid, arrangeTiles, projectLayout } from "./pages";
import { sectionsOf, tilesIn } from "./page-tiles";
import { inBlock, type SectionEdit } from "./sections";
import { sizeFor } from "./sizes";
import { cardHeight, type Shape } from "./ui-scale";
import type { Layout, PageGrid, PageLayout, SectionBlock, Tile } from "../types";

export type Place = "console" | "widgets";
export const PLACES: Place[] = ["console", "widgets"];

// ---- What a glass has room for: spot_rule.h, number for number ----
export const SLOT_MM = 30, CONSOLE_MM = 28, SLOTS = 4, WIDE_MM = 145, COLUMN_MM = 52;
export const slotsOf = (widthMm: number) => Math.max(1, Math.min(SLOTS, Math.floor(Math.trunc(widthMm) / SLOT_MM)));
export function rowsOf(pageRows: number, rowMm: number, gapMm: number) {
  for (let n = 1; n < pageRows; ++n) if (n * rowMm + (n - 1) * gapMm >= CONSOLE_MM) return n;
  return 0;
}
export function columnsOf(pageColumns: number, widthMm: number) {
  const width = Math.trunc(widthMm);
  if (width < WIDE_MM) return 0;
  for (let n = 1; n < pageColumns; ++n) if (Math.floor((n * width) / pageColumns) >= COLUMN_MM) return n;
  return 0;
}
/** What a page of this glass and grid takes: the console's rows and the column's columns (0: none), and the instruments
 * a console holds that is `columns` cells wide. */
export type PlaceRoom = { rows: number; columns: number; slots(columns: number): number };
export function placeRoom(shape: Shape, grid: PageGrid, paged: boolean): PlaceRoom {
  const mm = (px: number) => (px * 25.4) / (shape.dpi || 170), width = mm(shape.width ?? 320);
  const gap = shape.spacing?.gap_y ?? shape.spacing?.gap ?? 12;
  return { rows: rowsOf(grid.rows, mm(cardHeight(shape, grid.rows, 1, 0, paged)), mm(gap)), columns: columnsOf(grid.columns, width),
    slots: (columns) => Math.min(columns, slotsOf((width * columns) / grid.columns)) };
}

// ---- What each takes ----
const KINDS: Record<Place, readonly string[]> = {
  console: ["climate", "light", "media_player", "vacuum", "lock", "cover"],
  widgets: ["screen.clock", "weather", "calendar", "todo", "sensor"],
};
/** The kinds a place takes, for the library's words. */
export const kindsOf = (place: Place) => KINDS[place];
/** Whether an entity may stand in a place; `plugin`: the places a plugin's tile names in its manifest (`places`). */
export function takes(place: Place, entity: string, plugin?: readonly string[] | null): boolean {
  if (entity.startsWith("plugin:")) return Boolean(plugin?.includes(place === "widgets" ? "column" : "console"));
  return KINDS[place].includes(entity) || KINDS[place].includes(entity.split(".")[0]);
}
/** A plugin's tile made for a place alone: never among a page's own tiles. */
export const onlyInPlaces = (plugin?: readonly string[] | null) => Boolean(plugin?.length && !plugin.includes("grid"));
/** The looks a tile has in the column (the catalogue's `column`), the column's own words first; none for one that is drawn
 * there one way. */
const looks = (entity: string) => (takes("widgets", entity) ? columnFaces(entity.split(".")[0]!) : []);
export const looksInPlace = (place: Place, entity: string) => place === "widgets" && looks(entity).length > 0;
export const lookInColumn = (entity: string, display: string) => !looks(entity).length || looks(entity).includes(display);
/** A tile as it comes into the column: with the column's own words, whatever look its card had. The other looks are chosen
 * there. */
export function dressed(tile: Tile): Tile {
  const [words] = looks(tile.entity);
  if (!words || !tile.options?.display) return tile;
  const { display: _display, ...options } = tile.options;
  return { ...tile, options: words === "standard" ? options : { ...options, display: words } };
}
const HIGH: Record<string, number> = { weather: 2, calendar: 2, todo: 2 };

/** The block a tile is shown in where it stands in no page yet (the library): a console as wide as one instrument has on
 * this glass, or the whole widget column, and the cells the tile takes there. Null where the glass has no room for it. */
export function sampleBlock(place: Place, tile: Tile, grid: PageGrid, rules: PlaceRules, light = false): { block: SectionBlock; columns: number; rows: number } | null {
  const { room } = rules, id = `library-${place}`;
  if (place === "console") {
    if (!room.rows) return null;
    const columns = Math.ceil(grid.columns / room.slots(grid.columns));
    return { block: { id, title: "", place, page: 0, row: 0, column: grid.columns - columns, columns, rows: room.rows, ...(light ? { light } : {}) }, columns, rows: room.rows };
  }
  if (!room.columns) return null;
  return { block: { id, title: "", place, page: 0, row: 0, column: 0, columns: room.columns, rows: grid.rows }, columns: room.columns,
    rows: Math.min(grid.rows, Math.max(rules.least(tile), wants(tile, grid, false, rules))) };
}

/** What an edit asks of whoever knows the plugins: whether a tile may stand in a place, and the fewest rows it takes
 * and the most (a plugin's `sizes`; none said: as many as there are). */
export type PlaceRules = { room: PlaceRoom; takes(place: Place, tile: Tile): boolean; least(tile: Tile): number; most?(tile: Tile): number };

// ---- Where they stand ----
export const isPlace = (block: { place?: Place }): boolean => block.place !== undefined;
const cellsOf = (grid: PageGrid) => grid.columns * grid.rows;
const local = (slot: number, grid: PageGrid) => ({ page: Math.floor(slot / cellsOf(grid)), row: Math.floor((slot % cellsOf(grid)) / grid.columns), column: slot % grid.columns });
/** The place a cell lies in. */
export function placeAt(blocks: readonly SectionBlock[] | undefined, slot: number, grid: PageGrid): SectionBlock | undefined {
  if (slot < 0) return undefined;
  const at = local(slot, grid);
  return blocks?.find((b) => isPlace(b) && b.page === at.page && inBlock(b, at.row, at.column));
}
/** A place's tiles in their order. */
export const tilesOfPlace = (layout: Layout, block: SectionBlock, grid: PageGrid) =>
  layout.tiles.filter((tile) => !isKey(tile) && placeAt([block], tile.slot, grid)).sort((a, b) => a.slot - b.slot);

/** An instrument's place on its console and how many share its width with it: they stand side by side in reading order,
 * each as wide as the next, whatever their cells (components/smart_display/section_layout.h). Null for any other tile. */
export function ringOf(layout: { tiles: Tile[]; sections?: SectionBlock[] }, tile: Tile, cells: number): [number, number] | null {
  if (tile.slot < 0) return null;
  const page = Math.floor(tile.slot / cells), block = layout.sections?.find((b) => b.place === "console" && b.page === page);
  if (!block) return null;
  // The console ends at the page's right edge, which says how many columns the page has.
  const across = block.column + block.columns;
  const on = (one: Tile) => !isKey(one) && Math.floor(one.slot / cells) === page && inBlock(block, Math.floor((one.slot % cells) / across), (one.slot % cells) % across);
  const all = layout.tiles.filter(on).sort((a, b) => a.slot - b.slot), at = all.findIndex((one) => same(one, tile));
  return at < 0 ? null : [at, all.length];
}

// ---- A page laid out around its places ----
type Seated = { id: string; tiles: Tile[]; light?: boolean };
export type Seats = Partial<Record<Place, Seated>>;
type Box = { row: number; column: number; columns: number; rows: number };
type Sized = { tile: Tile; columns: number; rows: number };
const same = (a: Tile, b: Tile) => a === b || Boolean(a.id && a.id === b.id);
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
/** The rows a tile wants in the column: what it has there, else what its kind reads well at. A plugin's widget says how
 * low it can be, not how high it reads well: it comes in at three rows, a feed's first few items. */
const PLUGIN_HIGH = 3;
const wants = (tile: Tile, grid: PageGrid, inside: boolean, rules: PlaceRules) => {
  const now = dimensions(sizeOf(tile), grid).rows;
  if (!inside && tile.entity.startsWith("plugin:")) return Math.max(now, Math.min(PLUGIN_HIGH, rules.most?.(tile) ?? now));
  return inside ? now : HIGH[tile.entity.split(".")[0]] ?? 1;
};

/** Page `page` with these places and these tiles in them. The other tiles and sections keep their cells where those are
 * still theirs, else take the page's first free ones, else go together to a new page at the end; with `stay`, an edit
 * that would send any away is refused instead. A place the glass has no room for refuses the edit as well.
 * `high` and `row`: the rows a tile of the column is to have and the one it is to start on, where not its own. */
export function seat(layout: Layout, grid: PageGrid, page: number, seats: Seats, rules: PlaceRules,
  { stay = false, high, row: rowFor, held }: { stay?: boolean; high?: Map<Tile, number>; row?: Map<Tile, number>; held?: Tile } = {}): SectionEdit {
  const { room } = rules, cells = cellsOf(grid), base = page * cells;
  const wide = seats.widgets ? room.columns : 0;
  if ((seats.widgets && !wide) || (seats.console && !room.rows)) return { refused: "editor.places.no_glass" };
  const boxes: SectionBlock[] = [], entries: { tile: Tile; slot: number }[] = [], out: Tile[] = [];
  const taken = new Set<number>();
  const cover = (box: Box) => { for (let y = box.row; y < box.row + box.rows; y++) for (let x = box.column; x < box.column + box.columns; x++) taken.add(y * grid.columns + x); };
  const free = (box: Box) => {
    if (box.row < 0 || box.column < 0 || box.row + box.rows > grid.rows || box.column + box.columns > grid.columns) return false;
    for (let y = box.row; y < box.row + box.rows; y++) for (let x = box.column; x < box.column + box.columns; x++) if (taken.has(y * grid.columns + x)) return false;
    return true;
  };
  if (seats.widgets) {
    const box = { row: 0, column: 0, columns: wide, rows: grid.rows };
    boxes.push({ id: seats.widgets.id, title: "", place: "widgets", page, ...box });
    cover(box);
    const before = (layout.sections ?? []).find((b) => b.id === seats.widgets!.id);
    const list = seats.widgets.tiles;
    const kept = heights(list, list.map((tile) => high?.get(tile) ?? wants(tile, grid, Boolean(before && placeAt([before], tile.slot, grid)), rules)), grid.rows, rules, held);
    // Each keeps its row while the column holds them all with the free rows between; else they close up.
    const rowNow = (tile: Tile) => rowFor?.get(tile) ?? (before && placeAt([before], tile.slot, grid) ? local(tile.slot, grid).row : -1);
    let row = 0, spare = grid.rows - kept.reduce((sum, item) => sum + item.rows, 0);
    for (const item of kept) {
      const skip = Math.min(spare, Math.max(0, rowNow(item.tile) - row));
      row += skip; spare -= skip;
      entries.push({ tile: at(item.tile, wide, item.rows, grid), slot: base + row * grid.columns });
      row += item.rows;
    }
    out.push(...list.filter((tile) => !kept.some((item) => item.tile === tile)));
  }
  if (seats.console) {
    const columns = grid.columns - wide, box = { row: 0, column: wide, columns, rows: room.rows };
    boxes.push({ id: seats.console.id, title: "", place: "console", ...(seats.console.light ? { light: true } : {}), page, ...box });
    cover(box);
    // As many as the glass reads well with. Those that stand there already stay while the console keeps its width, also
    // where they are more (a layout made elsewhere): an edit of something else never sends one away.
    const before = (layout.sections ?? []).find((b) => b.id === seats.console!.id);
    const own = before?.columns === columns ? tilesOfPlace(layout, before, grid) : [];
    const most = Math.min(Math.max(room.slots(columns), own.length), columns * room.rows);
    seats.console.tiles.forEach((tile, n) => {
      if (n < most) entries.push({ tile: at(tile, 1, 1, grid), slot: base + wide + Math.floor(n / columns) * grid.columns + (n % columns) });
      else out.push(tile);
    });
  }
  // The rest of the page: its sections whole with their tiles, and its loose tiles, in reading order.
  const seated = [...(seats.widgets?.tiles ?? []), ...(seats.console?.tiles ?? [])];
  const blocks = (layout.sections ?? []).filter((b) => b.page === page && !isPlace(b));
  const rest = layout.tiles.filter((tile) => !isKey(tile) && local(tile.slot, grid).page === page && !seated.some((one) => same(one, tile)));
  type Unit = { box: Box | null; size: Sized | null; block?: SectionBlock; tiles: Tile[] };
  const units: Unit[] = blocks.map((block) => ({ box: block, size: null, block, tiles: rest.filter((tile) => { const c = local(tile.slot, grid); return inBlock(block, c.row, c.column); }) }));
  const sectioned = new Set(units.flatMap((unit) => unit.tiles));
  const narrow = grid.columns - wide;
  const sized = (tile: Tile): Sized => {
    const d = dimensions(sizeOf(tile), grid), columns = Math.min(d.columns, narrow), rows = seats.console ? Math.min(d.rows, grid.rows - (columns === narrow || d.rows === grid.rows ? room.rows : 0)) : d.rows;
    return { tile: columns === d.columns && rows === d.rows ? tile : at(tile, columns, rows, grid), columns, rows };
  };
  for (const tile of rest) if (!sectioned.has(tile)) {
    const size = sized(tile), c = local(tile.slot, grid);
    units.push({ box: { row: c.row, column: c.column, columns: size.columns, rows: size.rows }, size, tiles: [tile] });
  }
  units.sort((a, b) => a.box!.row - b.box!.row || a.box!.column - b.box!.column);
  // What left a place comes last, and takes what is still free; an entity out of the column or the console is one cell.
  for (const tile of out) if (tile.id || tile.slot >= 0) units.push({ box: null, size: { tile: at(tile, 1, 1, grid), columns: 1, rows: 1 }, tiles: [tile] });
  const later: Unit[] = [], extra: SectionBlock[] = [];
  const put = (unit: Unit, box: Box, to: number) => {
    if (unit.block) {
      const block = { ...unit.block, page: to, row: box.row, column: box.column };
      extra.push(block);
      for (const tile of unit.tiles) { const c = local(tile.slot, grid);
        entries.push({ tile, slot: to * cells + (c.row - unit.block.row + box.row) * grid.columns + c.column - unit.block.column + box.column }); }
    } else entries.push({ tile: unit.size!.tile, slot: to * cells + box.row * grid.columns + box.column });
    cover(box);
  };
  const first = (unit: Unit): Box | null => {
    const { columns, rows } = unit.block ?? unit.size!;
    for (let row = 0; row < grid.rows; row++) for (let column = 0; column < grid.columns; column++) if (free({ row, column, columns, rows })) return { row, column, columns, rows };
    return null;
  };
  const moving: Unit[] = [];
  for (const unit of units) { if (unit.box && free(unit.box)) put(unit, unit.box, page); else moving.push(unit); }
  for (const unit of moving) { const box = first(unit); if (box) put(unit, box, page); else later.push(unit); }
  if (later.length && stay) return { refused: "editor.places.page_full" };
  let to = Math.max(layout.pages ?? 1, ...layout.tiles.map((tile) => (tile.slot >= 0 && !isKey(tile) ? local(tile.slot, grid).page + 1 : 1))) - 1;
  while (later.length) {
    to++;
    if (to >= (grid.pages ?? Infinity)) return { refused: "editor.places.page_full" };
    taken.clear();
    const before = later.length;
    for (const unit of later.splice(0)) { const box = first(unit); if (box) put(unit, box, to); else later.push(unit); }
    if (later.length === before) return { refused: "editor.places.page_full" };
  }
  const touched = new Set([...rest, ...seated]);
  for (const tile of layout.tiles) if (!isKey(tile) && ![...touched].some((one) => same(one, tile))) entries.push({ tile, slot: tile.slot });
  for (const tile of layout.tiles) if (isKey(tile)) entries.push({ tile, slot: tile.slot });
  return { entries, blocks: [...(layout.sections ?? []).filter((b) => b.page !== page), ...boxes, ...extra] };
}
/** What stands in a page's places now. */
export function seatsNow(layout: Layout, grid: PageGrid, page: number, without?: Tile): Seats {
  const seats: Seats = {};
  for (const block of layout.sections ?? []) if (block.page === page && block.place)
    seats[block.place] = { id: block.id, light: block.light, tiles: tilesOfPlace(layout, block, grid).filter((tile) => !without || !same(tile, without)) };
  return seats;
}
/** The pages an edit would have beside those there are: what found no room on its own page. */
export const spilled = (edit: SectionEdit, pages: number, grid: PageGrid) =>
  "refused" in edit ? 0 : edit.entries.filter(({ tile, slot }) => !isKey(tile) && Math.floor(slot / cellsOf(grid)) >= pages).length;

// ---- What a person does ----
/** A place put on a page, filled with what the page already has for it: for the console one of each kind first, in the
 * order they stand, then the next of any; for the column what tells and is not pressed. `more`: tiles to begin the column
 * with where the page has none of their kind (a clock). */
export function addPlace(layout: Layout, grid: PageGrid, page: number, place: Place, rules: PlaceRules, more: Tile[] = []): SectionEdit {
  const seats = seatsNow(layout, grid, page);
  if (seats[place]) return { refused: "editor.places.there" };
  const loose = layout.tiles.filter((tile) => !isKey(tile) && sizeOf(tile) !== "full" && local(tile.slot, grid).page === page && !(layout.sections ?? []).some((b) => {
    const c = local(tile.slot, grid);
    return b.page === page && inBlock(b, c.row, c.column);
  })).sort((a, b) => a.slot - b.slot).filter((tile) => rules.takes(place, tile));
  let tiles: Tile[];
  if (place === "console") {
    const slots = rules.room.slots(grid.columns - (seats.widgets ? rules.room.columns : 0)), kinds = new Set<string>();
    const first = loose.filter((tile) => { const kind = tile.entity.split(".")[0]; return !kinds.has(kind) && kinds.add(kind); });
    const chosen = new Set([...first, ...loose.filter((tile) => !first.includes(tile))].slice(0, slots));
    tiles = loose.filter((tile) => chosen.has(tile));
  } else {
    const own = loose.filter((tile) => tile.entity.split(".")[0] !== "sensor");
    const kinds = new Set(own.map((tile) => tile.entity.split(".")[0]));
    const all = [...own, ...more.filter((tile) => !kinds.has(tile.entity.split(".")[0]))];
    const order = (tile: Tile) => ["screen", "weather", "calendar", "todo"].indexOf(tile.entity.split(".")[0]);
    tiles = all.sort((a, b) => order(a) - order(b)).map(dressed);
  }
  return seat(layout, grid, page, { ...seats, [place]: { id: instanceId(), tiles } }, rules);
}
/** A page whose column was taken off: its console runs along the whole top again, and what stood there closes up below.
 * Nothing to do on a page without a console. */
export function widened(layout: Layout, grid: PageGrid, page: number, rules: PlaceRules): SectionEdit | null {
  const seats = seatsNow(layout, grid, page);
  return seats.console ? seat(layout, grid, page, seats, rules) : null;
}
/** Where a widget let go in the column goes among the others, and the rows they then stand on. The pointer's row says so,
 * and where that is on free rows or still on the widget itself, its own edges do (`top`, its first row): a high one is
 * carried by its middle, and its edge is over the next one long before the pointer is. Onto one above it takes that one's
 * row; onto one below, those between move up into the rows it left. */
function inColumn(before: Tile[], moving: Tile, pointer: number, top: number | undefined, grid: PageGrid): { spot: number; rows: Map<Tile, number> } {
  const others = before.filter((tile) => !same(tile, moving)), own = before.find((tile) => same(tile, moving));
  const start = (tile: Tile) => local(tile.slot, grid).row, high = (tile: Tile) => dimensions(sizeOf(tile), grid).rows;
  const on = (row: number) => others.findIndex((tile) => row >= start(tile) && row < start(tile) + high(tile));
  const first = Math.max(0, own ? top ?? pointer : pointer), last = own ? Math.min(grid.rows, first + high(own)) - 1 : first;
  let over = on(pointer);
  if (over < 0 && own) over = first < start(own) ? on(first) : on(last);
  if (over < 0) return { spot: others.filter((tile) => start(tile) < first).length, rows: new Map([[moving, first]]) };
  const under = others[over]!;
  if (!own || start(own) > start(under)) return { spot: over, rows: new Map([[moving, start(under)]]) };
  const between = others.filter((tile) => start(tile) > start(own) && start(tile) <= start(under));
  return { spot: over + 1, rows: new Map([...between.map((tile) => [tile, start(tile) - high(own)] as const), [moving, start(under) + high(under) - high(own)] as const]) };
}
/** A tile put into a place, or to another spot of it: before the one under the pointer (`target`), after the last one on
 * free ground; in the column as inColumn says (`top`: the row its first row is held over). A full console gives that one's seat, which goes to the cell the tile came from, else to the nearest free
 * one. Refused where the page has no cell left for it, and for what the place does not take. */
export function putIntoPlace(layout: Layout, grid: PageGrid, tile: Tile, id: string, target: number, rules: PlaceRules, after = false, top?: number): SectionEdit {
  const block = (layout.sections ?? []).find((b) => b.id === id);
  if (!block?.place) return { refused: "addon.errors.pages.fields" };
  const moving = block.place === "widgets" && (tile.slot < 0 || placeAt(layout.sections, tile.slot, grid)?.place !== "widgets") ? dressed(tile) : tile;
  if (!rules.takes(block.place, moving)) return { refused: `editor.places.not_in_${block.place}` };
  const seats = seatsNow(layout, grid, block.page, moving), list = seats[block.place]!.tiles;
  const before = tilesOfPlace(layout, block, grid), under = target >= 0 ? before.findIndex((tile) => tile.slot === target) : -1;
  if (block.place === "console") {
    // An instrument of this console takes the seat it is let go on. One from elsewhere comes before the one there, or
    // behind it when let go on its right half (`after`).
    const own = before.some((tile) => same(tile, moving)), slots = rules.room.slots(block.columns);
    const spot = under < 0 ? list.length : own || !after ? under : under + 1;
    let freed: Tile | undefined;
    if (list.length < slots) list.splice(spot, 0, moving);
    else if (under < 0) return { refused: "editor.places.console_full" };
    else { freed = list[under]; list[under] = moving; }
    if (freed) {
      // The seat's old tile stands where the new one came from, so the page keeps its picture.
      const came = moving.slot >= 0 && local(moving.slot, grid).page === block.page && !placeAt(layout.sections, moving.slot, grid);
      const gone = freed, next: Layout = { ...layout, tiles: layout.tiles.map((tile) => (tile === gone ? { ...at(tile, 1, 1, grid), slot: came ? moving.slot : cellsOf(grid) * block.page + cellsOf(grid) - 1 } : tile)) };
      return seat(next, grid, block.page, seats, rules, { stay: true });
    }
  } else {
    const put = target < 0 ? { spot: list.length, rows: undefined } : inColumn(before, moving, local(target, grid).row, top, grid);
    list.splice(put.spot, 0, moving);
    const least = list.reduce((sum, tile) => sum + rules.least(tile), 0);
    if (least > grid.rows) return { refused: "editor.places.column_full" };
    return seat(layout, grid, block.page, seats, rules, { stay: true, row: put.rows });
  }
  return seat(layout, grid, block.page, seats, rules, { stay: true });
}
/** A widget higher or lower: the ones after it move along, and give way down to their least. */
export function highWidget(layout: Layout, grid: PageGrid, tile: Tile, rows: number, rules: PlaceRules): SectionEdit {
  const block = placeAt(layout.sections, tile.slot, grid);
  if (block?.place !== "widgets") return { refused: "addon.errors.pages.fields" };
  const seats = seatsNow(layout, grid, block.page), own = seats.widgets!.tiles.find((one) => same(one, tile))!;
  return seat(layout, grid, block.page, seats, rules, { stay: true, high: new Map([[own, rows]]), held: own });
}
/** The rows a widget may take beside the others of its column. */
export function widgetRows(layout: Layout, grid: PageGrid, tile: Tile, rules: PlaceRules): number[] {
  const block = placeAt(layout.sections, tile.slot, grid);
  if (block?.place !== "widgets") return [];
  const others = tilesOfPlace(layout, block, grid).filter((one) => !same(one, tile)).reduce((sum, one) => sum + rules.least(one), 0);
  return Array.from({ length: grid.rows }, (_, n) => n + 1).filter((n) => n >= rules.least(tile) && n <= grid.rows - others);
}
/** A layout on another grid, its places with it: they are taken out, the rest is laid out on the new grid (model/pages.ts
 * adaptGrid), and they are put back as wide and as high as that grid has them. One the new grid has no room for goes, and
 * its tiles join the page. */
export function adaptPlaces(layout: PageLayout, source: PageGrid, target: PageGrid, rules: PlaceRules): PageLayout {
  if (!layout.pages.some((page) => sectionsOf(page).some(isPlace))) return adaptGrid(layout, source, target);
  const seated = new Map<string, Seats>(), view = projectLayout(layout, source);
  layout.pages.forEach((page, n) => {
    const seats = seatsNow(view, source, n);
    if (Object.keys(seats).length) seated.set(page.id, seats);
  });
  const bare: PageLayout = { ...layout, pages: layout.pages.map((page) => {
    const places = sectionsOf(page).filter(isPlace);
    if (!places.length) return page;
    const inside = new Set(places.flatMap((section) => tilesIn(page, section)));
    const { sections, ...rest } = page, kept = (sections ?? []).filter((section) => !isPlace(section));
    return { ...rest, ...(kept.length ? { sections: kept } : {}), tiles: page.tiles.filter((tile) => !inside.has(tile)) };
  }) };
  let next = adaptGrid(bare, source, target);
  const tilesOf = new Map(layout.pages.flatMap((page) => page.tiles.map((tile) => [tile.id, tile] as const)));
  for (const [id, seats] of seated) {
    const page = next.pages.findIndex((one) => one.id === id), now = projectLayout(next, target);
    const lost: Tile[] = [];
    const fits: Seats = {};
    for (const place of PLACES) if (seats[place]) {
      if (place === "console" ? rules.room.rows : rules.room.columns) fits[place] = seats[place];
      else lost.push(...seats[place]!.tiles);
    }
    // The seats' tiles, not on any page of the new layout while they are placed: they come back as they are.
    const parked = target.columns * target.rows * page;
    const edit = seat({ ...now, tiles: [...now.tiles, ...lost.map((tile) => ({ ...at(tile, 1, 1, target), slot: parked }))] }, target, page, fits, rules);
    if ("refused" in edit) continue;
    const mine = new Set([...Object.values(seats)].flatMap((one) => one!.tiles.map((tile) => tile.id)));
    const holder: PageLayout = { ...next, pages: next.pages.map((one, n) => (n === page ? { ...one, tiles: [...one.tiles, ...[...mine].map((tile) => tilesOf.get(tile!)!).filter(Boolean)] } : one)) };
    next = arrangeTiles(holder, target, edit.entries, edit.blocks);
  }
  return next;
}
/** The size a widget of `rows` rows has in its column, none where the grid has no name for it. */
export const sizeIn = (block: SectionBlock, rows: number, grid: PageGrid) => { const size = sizeFor(block.columns, rows, grid); return size ? [size] : []; };
export const rowsOfSize = (size: Parameters<typeof dimensions>[0], grid: PageGrid) => dimensions(size, grid).rows;
