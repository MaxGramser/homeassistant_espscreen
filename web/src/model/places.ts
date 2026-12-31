// A page's two places of its own (docs/PAGES.md "The console and the widget column"): the console, a block of round
// instruments at the top with the top bar in it, and the widget column, words on the page at its left. Both are blocks of
// the page as a section is (model/sections.ts), with a `place` instead of a title. What a glass has room for is the
// firmware's own rule, in millimetres (components/smart_display/spot_rule.h; web/tests/places.spec.ts holds the two
// together); what each takes, and how the page makes room, is here and only here. Pure: the draft in, an edit out.
import { columnFaces } from "./catalogue";
import { dimensions, isKey, sizeOf } from "./layout";
import { inBlock } from "./sections";
import type { Foot } from "./pages";
import { cardHeight, type Shape } from "./ui-scale";
import type { Layout, PageGrid, SectionBlock, Tile } from "../types";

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
export function placeRoom(shape: Shape, grid: PageGrid, foot: Foot): PlaceRoom {
  const mm = (px: number) => (px * 25.4) / (shape.dpi || 170), width = mm(shape.width ?? 320);
  const gap = shape.spacing?.gap_y ?? shape.spacing?.gap ?? 12;
  return { rows: rowsOf(grid.rows, mm(cardHeight(shape, grid.rows, 1, 0, foot)), mm(gap)), columns: columnsOf(grid.columns, width),
    slots: (columns) => Math.min(columns, slotsOf((width * columns) / grid.columns)) };
}

// ---- What each takes ----
const KINDS: Record<Place, readonly string[]> = {
  console: ["climate", "light", "media_player", "vacuum", "lock", "cover"],
  widgets: ["screen.clock", "weather", "calendar", "todo", "sensor"],
};
/** The kinds a place takes, for the library's words. */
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
export const cellsOf = (grid: PageGrid) => grid.columns * grid.rows;
export const local = (slot: number, grid: PageGrid) => ({ page: Math.floor(slot / cellsOf(grid)), row: Math.floor((slot % cellsOf(grid)) / grid.columns), column: slot % grid.columns });
/** The place a cell lies in. */
export function placeAt(blocks: readonly SectionBlock[] | undefined, slot: number, grid: PageGrid): SectionBlock | undefined {
  if (slot < 0) return undefined;
  const at = local(slot, grid);
  return blocks?.find((b) => isPlace(b) && b.page === at.page && inBlock(b, at.row, at.column));
}
/** A place's tiles in their order. */
export const tilesOfPlace = (layout: Layout, block: SectionBlock, grid: PageGrid) =>
  layout.tiles.filter((tile) => !isKey(tile) && placeAt([block], tile.slot, grid)).sort((a, b) => a.slot - b.slot);

/** The same tile, also as an edit gives it back: a copy with its id. */
export const same = (a: Tile, b: Tile) => a === b || Boolean(a.id && a.id === b.id);
/** The rows a tile wants in the column: what it has there, else what its kind reads well at. A plugin's widget says how
 * low it can be, not how high it reads well: it comes in at three rows, a feed's first few items. */
const PLUGIN_HIGH = 3;
export const wants = (tile: Tile, grid: PageGrid, inside: boolean, rules: PlaceRules) => {
  const now = dimensions(sizeOf(tile), grid).rows;
  if (!inside && tile.entity.startsWith("plugin:")) return Math.max(now, Math.min(PLUGIN_HIGH, rules.most?.(tile) ?? now));
  return inside ? now : HIGH[tile.entity.split(".")[0]] ?? 1;
};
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
