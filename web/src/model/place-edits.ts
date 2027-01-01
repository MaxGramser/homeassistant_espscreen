// What a person does to a page's places (docs/PAGES.md "Places"): one put on, a tile dropped in, a widget made higher, and
// a layout with places taken to another grid. Each gives the whole page as it would stand (place-layout.ts seat) or says why
// not.
import { dimensions, isKey, sizeOf } from "./layout";
import { instanceId, arrangeTiles, projectLayout } from "./pages";
import { adaptGrid } from "./adapt-grid";
import { sectionsOf, tilesIn } from "./page-tiles";
import { inBlock, type SectionEdit } from "./sections";
import { sizeFor } from "./sizes";
import type { Layout, PageGrid, PageLayout, SectionBlock, Tile } from "../types";
import { cellsOf, isPlace, local, placeAt, PLACES, same, dressed, tilesOfPlace, type Place, type PlaceRules } from "./places";
import { at, seat, seatsNow, type Seats } from "./place-layout";

/** The pages an edit would have beside those there are: what found no room on its own page. */
export const spilled = (edit: SectionEdit, pages: number, grid: PageGrid) =>
  "refused" in edit ? 0 : edit.entries.filter(({ tile, slot }) => !isKey(tile) && Math.floor(slot / cellsOf(grid)) >= pages).length;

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
