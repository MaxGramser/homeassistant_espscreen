// The layout the firmware behind the editor runs (docs/EMULATOR_ARCHITECTURE.md, "One firmware, fed what is asked for"):
// the asked cards alone, each at a place of its own on pages of the screen's grid. Pure, so tests/face-layout.spec.ts
// holds it without a firmware: what goes in first, what waits for the next round, and that one tile the rules of a
// layout refuse never takes the others with it.
import { arrangeTiles, clone, emptyLayout, emptyPage, instanceId, keepTiles, validatePages } from "./pages";
import rules from "./page-rules.json";
import type { Asked } from "../stores/faces";
import type { PageGrid, PageLayout, PageTile, SectionBlock, Tile } from "../types";

// What the screen's firmware takes: its grid, and the most pages and tiles one layout of it holds.
export type FaceRoom = PageGrid & { pages: number; tiles: number };
export type Placed = { key: string; tile: Tile; slot: number; example: boolean; keys: Tile[]; sections?: SectionBlock[] };

/** A place for each asked card: those that can wait (`drawn`: they have a picture, or are out of sight) last, and among equals the cards of the pages before the library's,
 * so what the person is working on is there before what they might add. A card that finds no room waits for the next
 * round. The cards of a page with sections stand together on a page of their own, each at its place there. A tile that holds keys names them by its entity, so a layout takes one of it: another waits as well. */
export function placeFaces(asks: Asked[], room: FaceRoom, drawn: (key: string) => boolean): Placed[] {
  const { columns, rows } = room, cells = columns * rows;
  const rank = (ask: Asked) => (drawn(ask.key) ? 2 : 0) + (ask.tile.id ? 0 : 1);
  const taken: boolean[][] = [], out: Placed[] = [], holders = new Set<string>();
  const pagesOf = new Map<string, number>();
  let tiles = 0;
  const cover = (page: number, at: number, wide: number, high: number) => {
    taken[page] ??= [];
    for (let y = 0; y < high; y++) for (let x = 0; x < wide; x++) taken[page]![at + y * columns + x] = true;
  };
  const free = (page: number, at: number, wide: number, high: number) => {
    const column = at % columns, row = Math.floor(at / columns);
    if (column + wide > columns || row + high > rows) return false;
    for (let y = row; y < row + high; y++) for (let x = column; x < column + wide; x++) if (taken[page]?.[y * columns + x]) return false;
    return true;
  };
  for (const ask of [...asks].sort((a, b) => rank(a) - rank(b))) {
    // An instrument is as wide as the others on its console leave it: the draft draws it, never a page of its own.
    if (ask.within?.ring) continue;
    const many = 1 + (ask.keys?.length ?? 0);
    if (ask.columns > columns || ask.rows > rows || tiles + many > room.tiles) continue;
    if (holders.has(ask.tile.entity)) continue;
    const put = (page: number, at: number) => {
      cover(page, at, ask.columns, ask.rows);
      out.push({ key: ask.key, tile: ask.tile, slot: page * cells + at, example: ask.example, keys: ask.keys ?? [],
        ...(ask.within ? { sections: ask.within.sections } : {}) });
      tiles += many;
      if (ask.tile.entity in rules.keyHolders) holders.add(ask.tile.entity);
    };
    if (ask.within) {
      const { page: id, at, sections } = ask.within, own = JSON.stringify([ask.within.alone ? ask.key : id, ...sections.map((s) => [s.row, s.column, s.columns, s.rows])]);
      let page = pagesOf.get(own);
      if (page === undefined) {
        page = Array.from({ length: room.pages }, (_, i) => i).find((i) => !taken[i]);
        if (page === undefined) continue;
        pagesOf.set(own, page);
        taken[page] = [];
      }
      if (free(page, at, ask.columns, ask.rows)) put(page, at);
      continue;
    }
    const others = new Set(pagesOf.values());
    search: for (let page = 0; page < room.pages; page++) {
      if (others.has(page)) continue;
      for (let at = 0; at < cells; at++) {
        if (!free(page, at, ask.columns, ask.rows)) continue;
        put(page, at);
        break search;
      }
    }
  }
  return out;
}

/** A tile as the firmware behind the editor is handed it. Nobody presses a key there, so a button goes home and holds
 * nothing, which draws the same: the page it names may be gone from the draft. */
function drawable(tile: Tile): Tile {
  const button = tile.options?.button;
  if (!button) return tile;
  if (tile.entity !== "screen.button") {   // a press on any other tile draws nothing
    const { button: _button, ...options } = tile.options!;
    return { ...tile, options };
  }
  const { hold: _hold, ...look } = button;
  return { ...tile, options: { ...tile.options, button: { ...look, tap: { local: "home" } } } };
}

/** The pages the asked cards are put on: as many as the draft has, with its ids and titles and nothing on them, since a
 * tile that goes to a page names it by these. */
function ground(draft: PageLayout | null | undefined): PageLayout {
  if (!draft?.pages?.length) return emptyLayout(draft?.title || "");
  const bar = emptyPage().topbar;
  return { title: draft.title, homePageId: draft.homePageId, pages: draft.pages.map((page) => ({
    ...emptyPage({ ...clone(bar), title: clone(page.topbar.title) }), id: page.id, ...(page.icon ? { icon: page.icon } : {}) })) };
}

/** Those places as a document the add-on takes, and the cards it holds. The rules of a layout hold here too, and they
 * refuse a whole document: the tiles that cannot be in one are left out, each named in `refused` with the reason, and
 * the rest is drawn. */
export function faceLayout(placed: Placed[], draft: PageLayout | null | undefined, room: FaceRoom): { layout: PageLayout; placed: Placed[]; refused: Map<string, string> } {
  const base = ground(draft), takes: PageGrid = { columns: room.columns, rows: room.rows, pages: Math.max(room.pages, base.pages.length), plugins: true };
  // A bedside clock's keys go under it: a key names its clock by the clock's entity, and stands at its place.
  const entries = (items: Placed[]) => items.flatMap(({ tile, slot, keys }) => [{ tile: { ...drawable(tile), id: undefined, slot }, slot },
    ...keys.map((key) => ({ tile: { ...key, id: undefined, in: tile.entity }, slot }))]);
  // The sections of the pages that have them, with their contrast, which the cards in them take on; their headers have
  // nothing to read here.
  const cells = room.columns * room.rows;
  const blocks = (items: Placed[]) => [...new Map(items.filter((item) => item.sections).map((item) => [Math.floor(item.slot / cells), item.sections!])).entries()]
    .flatMap(([page, sections]) => sections.map(({ title, place, light, contrast, contrastTiles, row, column, columns, rows }): SectionBlock => ({ id: instanceId(), title, place, light, contrast, contrastTiles, row, column, columns, rows, page })));
  const arrange = (items: Placed[]) => arrangeTiles(base, takes, entries(items), blocks(items));
  const refused = new Map<string, string>();
  try { return { layout: arrange(placed), placed, refused }; } catch { /* One of them: found below. */ }
  const held: Placed[] = [];
  for (const item of placed) {
    try { arrange([item]); held.push(item); }
    catch (error) { refused.set(item.key, error instanceof Error ? error.message : String(error)); }
  }
  return { layout: arrange(held), placed: held, refused };
}

// A card of the draft: its key, the tile as the draft has it, and its place.
export type Own = { key: string; tile: Tile; keys: Tile[] };
/** The layout the firmware lives in: the draft itself, page for page, so each page's top bar, sections and page bar come
 * out as on the glass, with the library's cards on pages of their own behind it, outside the pages one leafs through. A
 * tile of the draft that no layout takes (an option half typed) is left out, as faceLayout does. `pages`: the ids of the
 * draft's pages, which stand first. */
export function draftLayout(draft: PageLayout, own: Own[], others: Placed[], room: FaceRoom): { layout: PageLayout; placed: Placed[]; refused: Map<string, string>; pages: string[] } {
  const grid: PageGrid = { columns: room.columns, rows: room.rows, pages: Math.max(room.pages, draft.pages.length), plugins: true };
  const refused = new Map<string, string>(), bare = { ...draft, pages: draft.pages.map((page) => ({ ...page, tiles: [] as typeof page.tiles })) };
  const keyOf = new Map(own.map((item) => [item.tile.id, item.key]));
  const takes = (layout: PageLayout) => { try { validatePages(layout, grid); return ""; } catch (error) { return error instanceof Error ? error.message : String(error); } };
  let pages = draft.pages;
  if (takes(draft)) pages = draft.pages.map((page, at) => keptOnly(clone(page), (tile) => {
    const why = takes({ ...bare, pages: bare.pages.map((other, index) => (index === at ? { ...other, tiles: [tile] } : other)) });
    if (why && keyOf.has(tile.id)) refused.set(keyOf.get(tile.id)!, why);
    return !why;
  }));
  const behind = others.length ? faceLayout(others, draft, room) : null;
  const more = behind ? behind.layout.pages.slice(0, 1 + Math.max(...others.map((item) => Math.floor(item.slot / (room.columns * room.rows))))) : [];
  const first = draft.pages.length * room.columns * room.rows;
  for (const [key, why] of behind?.refused ?? []) refused.set(key, why);
  return {
    layout: { ...draft, pages: [...pages, ...more.map((page) => ({ ...page, id: instanceId(), navigation: { excludeFromPagination: true } }))] },
    placed: [...own.filter((item) => !refused.has(item.key) && item.tile.slot >= 0).map(({ key, tile, keys }) => ({ key, tile, slot: tile.slot, example: false, keys })),
      ...(behind?.placed ?? []).map((item) => ({ ...item, slot: item.slot + first }))],
    refused, pages: draft.pages.map((page) => page.id),
  };
}
function keptOnly(page: PageLayout["pages"][number], keep: (tile: PageTile) => boolean) { keepTiles(page, keep); return page; }
