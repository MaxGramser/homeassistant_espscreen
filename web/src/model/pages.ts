import { t } from "../i18n";
/** Page document operations. Neither editor mode nor a live HA value owns configuration.
 *
 * All operations return a complete validated replacement. Tile/card renderers
 * consume a derived view with stable instance IDs. Only the persistence and
 * delivery boundaries translate to another format.
 */
import type { ChildTile, HeaderItem, Layout, Page, PageGrid, PageLayout, PageTarget, PageTile, Section, SectionBlock, Tile } from "../types";
import { BUILTIN_CARDS, type BuiltinName } from "../types";
import { PLUGIN_TILE, pluginTileId } from "./plugins";
import { spanOf, spanOffered } from "./sizes";

import { STORE_MAX_BAR_ITEMS, STORE_MAX_PAGES, dimensions, type Size } from "./layout";
import { isSize } from "./sizes";
import { validateCardOptions, validatePageShape } from './page-validation';
import { keyLookOf, keyOptionsOf, keyPressOf, lookOfOptions, optionsOf, pressOfOptions } from "./option-fields";
import { cleanPreset, MAX as PRESETS_MAX, type Preset } from './light-presets';
import rules from './page-rules.json';
import { inDock } from "./page-icon";
import { allTiles, inside, keepTiles, placedTiles, sectionOf, sectionsOf } from "./page-tiles";
export { allTiles, inside, keepTiles, looseTiles, placedTiles, sectionOf, sectionsOf, tilesIn } from "./page-tiles";

export const clone = <T>(value: T): T => JSON.parse(JSON.stringify(value));
// The same document whatever the order of its keys (app 0.4.1): a tile the add-on wrote keeps its fields in another order
// than one the editor rebuilt, and comparing the text of the two marked a change that changed nothing as unsaved.
const ordered = (value: unknown): unknown => Array.isArray(value) ? value.map(ordered)
  : value && typeof value === "object" ? Object.fromEntries(Object.keys(value).sort().map((key) => [key, ordered((value as Record<string, unknown>)[key])])) : value;
export const sameValue = (a: unknown, b: unknown) => JSON.stringify(ordered(a)) === JSON.stringify(ordered(b));
export const instanceId = () => [...crypto.getRandomValues(new Uint8Array(8))].map((b) => b.toString(16).padStart(2, "0")).join("");
// The pages a grid takes: what its screen takes when the grid says (the store passes the screen's page_limit), else the
// most any board may state, which is what a stored document is held to (the add-on's page_layout.grid_of_record).
export const pageLimit = (grid: PageGrid) => grid.pages ?? STORE_MAX_PAGES;
// The items one page's top bar takes, the same way: the screen's when the grid says, else the most any board takes.
export const barLimit = (grid: PageGrid) => grid.barItems ?? STORE_MAX_BAR_ITEMS;
export const sameGrid = (a: PageGrid, b: PageGrid) => a.columns === b.columns && a.rows === b.rows;
const byteLength = (value: string) => new TextEncoder().encode(value).length;

// ---- Sections (docs/PAGES.md "Sections") ----
// A section is a block of cells on a page's grid with a title, an icon and a panel. It holds no tiles: every tile of a
// page stands in `page.tiles`, and belongs to the section whose block it lies in (model/page-tiles.ts sectionOf). The
// same rules as the add-on's page_layout (sections_of, section_of, _section).
export const SECTIONS_MAX = 16;
export const SECTION_TITLE_BYTES = 48;
/** A page without sections has no `sections` key at all, so a document from before sections is unchanged. A tile needs
 * no moving: it is its section's by where it stands. */
export function rehomeSections(layout: PageLayout) {
  for (const page of layout.pages) if (page.sections && !page.sections.length) delete page.sections;
  return layout;
}
/** A layout for a screen whose board draws no sections: its sections go, its tiles stay where they stand. The layout
 * itself when it has none (page_layout.without_sections says the same for the add-on). */
export function withoutSections(layout: PageLayout): PageLayout {
  if (!layout.pages.some((page) => page.sections?.length)) return layout;
  return { ...layout, pages: layout.pages.map(({ sections: _gone, ...page }) => page) };
}
/** The sections of a layout as the slot view sees them. */
export const sectionBlocks = (layout: PageLayout): SectionBlock[] => layout.pages.flatMap((page, index) => sectionsOf(page).map((section) => blockOfSection(section, index)));
/** A section's own fields as the document keeps them: what is off or empty is left out, and its tiles follow the
 * contrast only beside the contrast itself. The one place that says which fields a section has besides its block. */
function ownFields<T extends Partial<Section>>(fields: T): T {
  const kept = Object.fromEntries(Object.entries(fields).filter(([, value]) => value !== undefined && value !== false && value !== "")) as T;
  if (!kept.contrast) delete kept.contrastTiles;
  return kept;
}
/** A section of the document as the slot view has it, and back. Every field goes both ways without being named here. */
export function blockOfSection(section: Section, page: number): SectionBlock {
  const { placement, ...own } = section;
  return { title: "", ...ownFields(own), page, ...placement };
}
export function sectionOfBlock(block: SectionBlock): Section {
  const { page: _page, row, column, columns, rows, ...own } = block;
  return { ...ownFields(own), placement: { row, column, columns, rows } };
}

export function emptyPage(bar?: Page["topbar"]): Page {
  return {
    id: instanceId(), navigation: { excludeFromPagination: false }, tiles: [],
    topbar: bar ? copyBar(bar) : {
      leading: [{ id: instanceId(), kind: "home" }], title: { source: "screen" },
      trailing: [{ id: instanceId(), type: "clock" }],
    },
  };
}
export function emptyLayout(title: string): PageLayout {
  const page = emptyPage();
  return { title, homePageId: page.id, pages: [page] };
}
export function copyBar(bar: Page["topbar"]): Page["topbar"] {
  return { title: clone(bar.title), leading: bar.leading.map((item) => ({ ...item, id: instanceId() })),
    trailing: bar.trailing.map((item) => ({ ...clone(item), id: instanceId() })) };
}
export const destination = (layout: PageLayout, target: PageTarget) => target.kind === "home" ? layout.homePageId : target.pageId;
export const titleOf = (layout: PageLayout, page: Page) => page.topbar.title.source === "text" ? page.topbar.title.text : layout.title;
export const pagination = (layout: PageLayout) => layout.pages.filter((page) => !page.navigation.excludeFromPagination).map((page) => page.id);
export function sequentialTarget(layout: PageLayout, current: string, direction: -1 | 1, loop = false) {
  const sequence = pagination(layout), index = sequence.indexOf(current);
  if (index < 0) return current;
  return loop ? sequence[(index + direction + sequence.length) % sequence.length] : sequence[index + direction] ?? current;
}

export type NavigationSettings = { pageButtons: boolean; swipe: boolean; homeButton: boolean; loop?: boolean; dock?: boolean };
/** What stands under the tiles of every page: the page bar, the Dock that always stands (which takes its place,
 * once there are two pages in it: screen_state_lvgl.h), or nothing. */
export type Foot = "bar" | "dock" | null;
export type NavigationIntent = { kind: "home" | "back" } | { kind: "tile"; tileId: string }
  | { kind: "previous" | "next" | "swipe-previous" | "swipe-next" };
/** What the reachability check follows. Explicit links are independent
 * of the filtered sequence; excluded pages never acquire a sequential neighbour.
 */
export function navigationTarget(layout: PageLayout, current: string, intent: NavigationIntent, settings: NavigationSettings) {
  const page = layout.pages.find((page) => page.id === current);
  if (!page) return layout.homePageId;
  if (intent.kind === "back") return page.navigation.excludeFromPagination ? layout.homePageId : current;
  if (intent.kind === "home") return settings.homeButton && page.topbar.leading.some((item) => item.kind === "home") ? layout.homePageId : current;
  if (intent.kind === "tile") {
    const tile = allTiles(page).find((tile) => tile.id === intent.tileId);
    return tile?.content.kind === "navigation" ? destination(layout, tile.content.target) : current;
  }
  const allowed = intent.kind.startsWith("swipe-") ? settings.swipe : navigationFoot(layout, settings) === "bar";
  return allowed ? sequentialTarget(layout, current, intent.kind.endsWith("previous") ? -1 : 1, settings.loop) : current;
}
export const navigationFoot = (layout: PageLayout, settings: NavigationSettings): Foot =>
  layout.pages.length < 2 ? null : settings.dock && layout.pages.filter(inDock).length > 1 ? "dock" : settings.pageButtons ? "bar" : null;
export function reachability(layout: PageLayout, settings: NavigationSettings) {
  const edges = new Map(layout.pages.map((page) => [page.id, new Set<string>()]));
  for (const page of layout.pages) {
    const intents: NavigationIntent[] = [{ kind: "home" }, { kind: "back" }, { kind: "previous" }, { kind: "next" }, { kind: "swipe-previous" }, { kind: "swipe-next" }];
    for (const intent of intents) edges.get(page.id)!.add(navigationTarget(layout, page.id, intent, settings));
    // A Dock that always stands leads from every page to each page in it.
    if (navigationFoot(layout, settings) === "dock") for (const target of layout.pages) if (inDock(target)) edges.get(page.id)!.add(target.id);
    // Go home and Go back on a tap or a hold: back walks the way the page was reached, which began at Home.
    for (const { interaction: { button } } of allTiles(page)) for (const press of [button?.tap, button?.hold])
      if (press?.local === "home" || press?.local === "back") edges.get(page.id)!.add(layout.homePageId);
  }
  // Every tile that goes to a page, by the one list the map draws: a Go to page tile, and any tap or hold (GitHub #627).
  for (const { from, to } of connections(layout)) edges.get(from)?.add(to);
  function visit(reverse: boolean) {
    const seen = new Set([layout.homePageId]), queue = [layout.homePageId];
    for (let i = 0; i < queue.length; i++) {
      const next = reverse ? [...edges].filter(([, targets]) => targets.has(queue[i])).map(([id]) => id) : [...edges.get(queue[i])!];
      for (const id of next) if (!seen.has(id)) { seen.add(id); queue.push(id); }
    }
    return seen;
  }
  const reachable = visit(false), returns = visit(true);
  return { unreachable: layout.pages.filter((page) => !reachable.has(page.id)).map((page) => page.id),
    noWayHome: layout.pages.filter((page) => reachable.has(page.id) && !returns.has(page.id)).map((page) => page.id) };
}

export function footprintSize(tile: PageTile, grid: PageGrid): Size {
  const { columns, rows } = tile.placement;
  const presentation = tile.appearance.presentation;
  if (presentation) {
    // A span is its own rectangle, one the grid takes (app 0.4.32).
    const span = spanOf(presentation);
    if (span) {
      if (span.columns !== columns || span.rows !== rows || !spanOffered(columns, rows, grid)) throw new Error(t("addon.errors.pages.footprint"));
      return presentation;
    }
    const sizes: Partial<Record<Size, [number, number]>> = { single: [1, 1], wide: [Math.min(2, grid.columns), 1], tall: [1, 2], square: [2, 2], full: [grid.columns, grid.rows] };
    const size = sizes[presentation];
    if (!size || size[0] !== columns || size[1] !== rows) throw new Error(t("addon.errors.pages.footprint"));
    return presentation;
  }
  if (columns === 1 && rows === 1) return "single";
  if (columns === Math.min(2, grid.columns) && rows === 1) return "wide";
  if (columns === grid.columns && rows === grid.rows) return "full";
  if (columns === 1 && rows === 2) return "tall";
  if (columns === 2 && rows === 2) return "square";
  if (spanOffered(columns, rows, grid)) return `${columns}x${rows}` as Size;
  throw new Error(t("addon.errors.pages.footprint"));
}
export function entityOf(layout: PageLayout, tile: PageTile): string {
  const content = tile.content;
  if (content.kind === "entity") return content.entityId;
  if (content.kind === "builtin") return `screen.${content.name}`;
  if (content.kind === "plugin") return pluginTileId(content.plugin, content.tile);
  const index = layout.pages.findIndex((page) => page.id === destination(layout, content.target));
  if (index < 0) throw new Error(t("addon.errors.pages.page_missing"));
  return `screen.page_${index + 1}`;
}
/** A bedside clock's key (app 0.4.12) as the tile it is, and back as the child its clock keeps in the document. */
export function keyTile(child: ChildTile, holder: string, key: number): Tile {
  const options = clone(keyOptionsOf(child));
  return { id: child.id, entity: child.content.entityId, name: child.appearance.label, slot: -1, in: holder, key,
    ...(Object.keys(options).length ? { options } : {}) };
}
export function childOf(tile: Tile, id: string): ChildTile {
  const options = clone(tile.options || {});
  return { id, content: { kind: "entity", entityId: tile.entity }, appearance: { label: tile.name ?? "", ...keyLookOf(options) }, interaction: keyPressOf(options) as ChildTile["interaction"] };
}
/** A render view, never a second saved or editable layout. */
export function projectLayout(layout: PageLayout, grid: PageGrid): Layout {
  const titles = layout.pages.map((page) => page.topbar.title.source === "text" ? page.topbar.title.text : "");
  while (titles.length && !titles.at(-1)) titles.pop();
  return {
    title: layout.title, pages: layout.pages.length,
    ...(titles.length ? { page_titles: titles } : {}),
    ...(layout.pages.some((page) => page.sections?.length) ? { sections: sectionBlocks(layout) } : {}),
    tiles: layout.pages.flatMap((page, index) => placedTiles(page).map(({ tile, row, column }): Tile => {
      const options = clone(optionsOf(tile)), size = footprintSize(tile, grid);
      if (size !== "single") options.size = size;
      if (tile.content.kind === "plugin" && tile.content.options) options.plugin = clone(tile.content.options);
      // A plugin tile that belongs to an entity (its manifest's `entity`): the entity travels beside its options.
      if (tile.content.kind === "plugin" && tile.content.entityId) options.plugin_entity = tile.content.entityId;
      return { id: tile.id, entity: entityOf(layout, tile), name: tile.appearance.label,
        slot: index * grid.columns * grid.rows + row * grid.columns + column,
        ...(Object.keys(options).length ? { options } : {}) };
    })).sort((a, b) => a.slot - b.slot).concat(layout.pages.flatMap((page) => placedTiles(page).flatMap(({ tile }) =>
      (tile.children || []).map((child, key) => keyTile(child, entityOf(layout, tile), key))))),
  };
}

// `before`: the document an edit starts from. A tile it already had, unchanged, is not refused over its options: the
// add-on checked it when it was saved, so an edit elsewhere on the screen, or deleting it, never waits on it. A tile
// that is refused is named, with its page.
export function validatePages(layout: PageLayout, grid: PageGrid, before?: PageLayout): PageLayout {
  const kept = new Map((before?.pages ?? []).flatMap((page) => allTiles(page).map((tile) => [tile.id, JSON.stringify(tile)] as const)));
  validatePageShape(layout, grid.plugins === true);
  if (![grid.columns, grid.rows].every((n) => Number.isInteger(n) && n > 0) || grid.columns * grid.rows > 64)
    throw new Error(t("editor.pages.wait_grid"));
  if (!layout.pages.length || layout.pages.length > pageLimit(grid)) throw new Error(t("addon.errors.pages.pages_full"));
  if (!layout.pages.some((page) => page.id === layout.homePageId)) throw new Error(t("addon.errors.pages.home_invalid"));
  const ids = new Set<string>(), entities = new Set<string>();
  const identity = (id: string, page = false) => {
    if (typeof id !== 'string' || id.match(page ? /^[0-9a-f]{16}$/ : /^[a-zA-Z0-9_-]{1,64}$/)?.[0] !== id || ids.has(id)) throw new Error(t("addon.errors.pages.identity"));
    ids.add(id);
  };
  for (const page of layout.pages) identity(page.id, true);
  for (const page of layout.pages) {
    const bar = page.topbar;
    if (typeof page.navigation.excludeFromPagination !== "boolean" || !["boolean", "undefined"].includes(typeof page.navigation.showInDock))
      throw new Error(t("addon.errors.pages.navigation"));
    if (bar.leading.length > 1 || bar.trailing.length > barLimit(grid)) throw new Error(t("addon.errors.top_bar.full", barLimit(grid)));
    if (bar.title.source !== "screen" && (bar.title.source !== "text" || !bar.title.text.trim() || byteLength(bar.title.text) > 96))
      throw new Error(t("addon.errors.layout.page_title"));
    for (const item of bar.leading) {
      identity(item.id);
      if (item.kind !== "home") throw new Error(t("addon.errors.top_bar.unknown_item"));
    }
    for (const item of bar.trailing) identity(item.id);
    const occupied = new Set<number>(), blocked = new Set<number>();
    if (page.sections !== undefined) {
      if (!Array.isArray(page.sections) || page.sections.length > SECTIONS_MAX) throw new Error(t("addon.errors.pages.sections_full"));
      for (const section of page.sections) {
        identity(section.id);
        if (section.place === undefined && (typeof section.title !== "string" || !section.title.trim() || byteLength(section.title) > SECTION_TITLE_BYTES))
          throw new Error(t("addon.errors.pages.section_title"));
        if (section.contrast !== undefined && typeof section.contrast !== "boolean") throw new Error(t("addon.errors.pages.fields"));
        if (section.contrastTiles !== undefined && (typeof section.contrastTiles !== "boolean" || !section.contrast))
          throw new Error(t("addon.errors.pages.fields"));
        const { row, column, columns, rows } = section.placement;
        if (![row, column, columns, rows].every(Number.isInteger) || row < 0 || column < 0 || columns < 1 || rows < 1 ||
            row + rows > grid.rows || column + columns > grid.columns) throw new Error(t("addon.errors.layout.position"));
        // The column stands at the left over the whole height, the console at the top up to the right edge, each once.
        if (section.place === "widgets" ? row || column || rows !== grid.rows || columns === grid.columns
          : section.place === "console" && (row || column + columns !== grid.columns || rows === grid.rows)) throw new Error(t("addon.errors.layout.position"));
        if (section.place && page.sections.some((other) => other !== section && other.place === section.place)) throw new Error(t("addon.errors.pages.fields"));
        for (let y = row; y < row + rows; y++) for (let x = column; x < column + columns; x++) {
          if (blocked.has(y * grid.columns + x)) throw new Error(t("addon.errors.pages.section_overlap"));
          blocked.add(y * grid.columns + x);
        }
      }
      // A tile stands wholly in one section's block or wholly outside every block, never across an edge; and a tile
      // that fills its page stands in none.
      for (const tile of page.tiles) {
        const { row, column, columns, rows } = tile.placement;
        if (![row, column, columns, rows].every(Number.isInteger)) continue;   // refused below, with the other tiles
        if (sectionOf(page, tile)) {
          if (tile.appearance.presentation === "full") throw new Error(t("addon.errors.pages.section_tiles"));
          continue;
        }
        for (let y = row; y < row + rows; y++) for (let x = column; x < column + columns; x++)
          if (blocked.has(y * grid.columns + x)) throw new Error(t("addon.errors.pages.section_overlap"));
      }
    }
    for (const { tile, row, column } of placedTiles(page)) {
      identity(tile.id);
      const { columns, rows } = tile.placement;
      if (![row, column, columns, rows].every(Number.isInteger) || row < 0 || column < 0 || columns < 1 || rows < 1 ||
          row + rows > grid.rows || column + columns > grid.columns) throw new Error(t("addon.errors.layout.position"));
      footprintSize(tile, grid);
      for (let y = row; y < row + rows; y++) for (let x = column; x < column + columns; x++) {
        const cell = y * grid.columns + x;
        if (occupied.has(cell)) throw new Error(t("addon.errors.layout.same_spot"));
        occupied.add(cell);
      }
      const entity = entityOf(layout, tile);
      try {
        validateCardOptions(tile, entity, footprintSize(tile, grid));
        // The bedside clock fills its page, always (page_layout.validate_document, GitHub #475).
        if (entity === "screen.nightstand" && footprintSize(tile, grid) !== "full") throw new Error(t("addon.errors.pages.bedside_full"));
      }
      catch (error: any) {
        if (kept.get(tile.id) !== JSON.stringify(tile))
          throw new Error(t("addon.errors.pages.on_tile", { page: layout.pages.indexOf(page) + 1,
            tile: tile.appearance.label || entity, problem: error.message }), { cause: error });
      }
      // Any entity may stand on several tiles (firmware 0.16.0+; the add-on asks an older screen to update first), but
      // a clock with keys: its keys name it by its entity.
      if (entity in rules.keyHolders) {
        if (entities.has(entity)) throw new Error(t("addon.errors.layout.once"));
        entities.add(entity);
      }
      // A key is a tile on the screen too, with its own id (app 0.4.12).
      for (const child of tile.children || []) identity(child.id);
    }
  }
  return layout;
}

// What the editor takes out of a tile whose options do not pass, instead of refusing the edit (0.4.92): first what it
// can put in its own form (a light's presets, a name without spaces at its ends), then the one option that does not
// fit, then as many as it takes; a tile that still does not pass leaves its page. One note per tile, in the person's
// words. A name too long for the screen is the person's to shorten: that tile stays and its edit is refused.
export function repairPages(layout: PageLayout, grid: PageGrid): string[] {
  const notes: string[] = [];
  const tooLong = t("addon.errors.layout.tile_name");
  layout.pages.forEach((page, index) => {
    keepTiles(page, (tile) => {
      const entity = entityOf(layout, tile);
      let footprint: string | null = null;
      try { footprint = footprintSize(tile, grid); } catch { /* a footprint is no option: validatePages names it */ }
      if (footprint === null) return true;
      const size: string = footprint;
      const problem = () => { try { validateCardOptions(tile, entity, size); return null; } catch (error: any) { return String(error.message); } };
      const first = problem();
      if (first === null || first === tooLong || !tile.appearance || !tile.interaction) return true;
      const name = (typeof tile.appearance.label === "string" && tile.appearance.label.trim()) || entity;
      if (typeof tile.appearance.label === "string") tile.appearance.label = tile.appearance.label.trim();
      const gone: string[] = [];
      if (Array.isArray(tile.interaction.presets)) {
        const kept = tile.interaction.presets.map(cleanPreset).filter((item): item is Preset => item !== null).slice(0, PRESETS_MAX);
        if (kept.length) tile.interaction.presets = kept;
        else { delete tile.interaction.presets; gone.push("presets"); }
      }
      const parts = [tile.interaction, tile.appearance] as Record<string, unknown>[];
      const options = parts.flatMap((part) => Object.keys(part).filter((key) => part !== tile.appearance || key !== "label")
        .map((key) => [part, key] as const));
      for (const [part, key] of options) {
        if (problem() === null) break;
        const value = part[key];
        delete part[key];
        if (problem() === null) gone.push(key);
        else part[key] = value;
      }
      for (const [part, key] of options) {
        if (problem() === null) break;
        if (key in part) { delete part[key]; gone.push(key); }
      }
      if (problem() !== null) { notes.push(t("editor.pages.repaired_tile", { page: index + 1, tile: name })); return false; }
      if (gone.length) notes.push(t("editor.pages.repaired", { page: index + 1, tile: name, what: gone.join(", ") }));
      return true;
    });
  });
  return notes;
}
/** The draft after `apply`, checked; with `repairs`, a tile that does not pass is put right first (repairPages), and
 * what was taken out is said in `repairs`. */
export function changePages(layout: PageLayout, grid: PageGrid, apply: (draft: PageLayout) => void, repairs?: string[]): PageLayout {
  const draft = clone(layout);
  apply(draft);
  rehomeSections(draft);
  if (repairs) repairs.push(...repairPages(draft, grid));
  return validatePages(draft, grid, layout);
}
export function reorderPage(layout: PageLayout, grid: PageGrid, pageId: string, to: number) {
  return changePages(layout, grid, (draft) => {
    const from = draft.pages.findIndex((page) => page.id === pageId);
    if (from < 0 || !Number.isInteger(to) || to < 0 || to >= draft.pages.length) throw new Error(t("addon.errors.pages.order"));
    draft.pages.splice(to, 0, ...draft.pages.splice(from, 1));
  });
}
export function deletePage(layout: PageLayout, grid: PageGrid, pageId: string) {
  return changePages(layout, grid, (draft) => {
    if (draft.pages.length === 1 || !draft.pages.some((page) => page.id === pageId)) throw new Error(t("addon.errors.pages.delete"));
    draft.pages = draft.pages.filter((page) => page.id !== pageId);
    if (draft.homePageId === pageId) draft.homePageId = draft.pages[0].id;
    for (const page of draft.pages) keepTiles(page, (tile) => tile.content.kind !== "navigation" ||
      tile.content.target.kind !== "page" || tile.content.target.pageId !== pageId);
  });
}
export function duplicatePage(layout: PageLayout, grid: PageGrid, pageId: string, empty = false) {
  return changePages(layout, grid, (draft) => {
    const index = draft.pages.findIndex((page) => page.id === pageId);
    if (index < 0) throw new Error(t("addon.errors.pages.page_missing"));
    const source = draft.pages[index], copy = emptyPage(source.topbar);
    if (!empty) {
      copy.navigation = clone(source.navigation);
      const copied = (tile: PageTile) => {
        const next = { ...clone(tile), id: instanceId() };
        // A key under a copied tile is a new key too: every tile and key has an id of its own.
        if (next.children) next.children = next.children.map((child) => ({ ...child, id: instanceId() }));
        if (next.content.kind === "navigation" && next.content.target.kind === "page" && next.content.target.pageId === pageId)
          next.content.target.pageId = copy.id;
        return next;
      };
      copy.tiles = source.tiles.map(copied);
      if (source.sections?.length)
        copy.sections = source.sections.map((section) => ({ ...clone(section), id: instanceId() }));
    }
    draft.pages.splice(index + 1, 0, copy);
  });
}
export function replaceBar(layout: PageLayout, grid: PageGrid, source: string, targets: string[], whole = true) {
  return changePages(layout, grid, (draft) => {
    const bar = draft.pages.find((page) => page.id === source)?.topbar;
    if (!bar) throw new Error(t("addon.errors.pages.page_missing"));
    for (const id of targets) {
      const page = draft.pages.find((item) => item.id === id);
      if (!page) throw new Error(t("addon.errors.pages.page_missing"));
      if (id !== source) {
        const copy = copyBar(bar);
        if (whole) page.topbar = copy;
        else page.topbar.trailing = copy.trailing;
      }
    }
  });
}

/** Apply existing card-placement calculations as one document operation.
 * Instance IDs, not entity names or array indexes, identify existing tiles.
 */
export function arrangeTiles(layout: PageLayout, grid: PageGrid, entries: { tile: Tile; slot: number }[], blocks?: SectionBlock[]) {
  return changePages(layout, grid, (draft) => {
    const cells = grid.columns * grid.rows, existing = new Map(draft.pages.flatMap((page) => allTiles(page).map((tile) => [tile.id, tile] as const)));
    // Keys have no cell: they go back under their clock below. A holder whose keys are not among the entries keeps them.
    const keys = entries.filter(({ tile }) => tile.in !== undefined).map(({ tile }) => tile);
    entries = entries.filter(({ tile }) => tile.in === undefined);
    const returned = new Set(entries.map(({ tile }) => tile.id).filter(Boolean));
    if ([...existing.keys()].some((id) => !returned.has(id))) throw new Error(t("addon.errors.pages.arrangement"));
    const required = Math.max(draft.pages.length, ...entries.map(({ slot }) => Math.floor(slot / cells) + 1));
    if (required > pageLimit(grid)) throw new Error(t("addon.errors.pages.pages_full"));
    while (draft.pages.length < required) draft.pages.push(emptyPage(draft.pages.at(-1)!.topbar));
    // The sections keep their blocks, or take the ones given (a section moved, made, made wider or taken away). The
    // tiles come back from the entries below, at their cells: each is its section's by where it stands.
    if (blocks) for (const page of draft.pages) delete page.sections;
    for (const block of blocks ?? []) {
      const page = draft.pages[block.page];
      if (!page) throw new Error(t("addon.errors.pages.page_missing"));
      (page.sections ??= []).push(sectionOfBlock(block));
    }
    for (const page of draft.pages) page.tiles = [];
    for (const { tile, slot } of entries) {
      if (!Number.isInteger(slot) || slot < 0) throw new Error(t("addon.errors.layout.position"));
      const old = tile.id ? existing.get(tile.id) : undefined, options = tile.options || {};
      if (tile.id && !old) throw new Error(t("addon.errors.pages.tile_missing"));
      const target = /^screen\.page_([1-9][0-9]?)$/.exec(tile.entity);
      let content: PageTile["content"];
      if (target) {
        const page = draft.pages[Number(target[1]) - 1];
        if (!page) throw new Error(t("addon.errors.pages.page_missing"));
        content = old?.content.kind === "navigation" && old.content.target.kind === "home" && entityOf(layout, old) === tile.entity
          ? clone(old.content) : { kind: "navigation", target: { kind: "page", pageId: page.id } };
      } else if (BUILTIN_CARDS.includes(tile.entity)) {
        content = { kind: "builtin", name: tile.entity.slice(7) as BuiltinName };
      } else if (PLUGIN_TILE.test(tile.entity)) {
        const [, plugin, kind] = PLUGIN_TILE.exec(tile.entity)!;
        content = { kind: "plugin", plugin, tile: kind, ...(options.plugin_entity ? { entityId: options.plugin_entity } : {}),
          ...(options.plugin ? { options: clone(options.plugin) } : {}) };
      } else content = { kind: "entity", entityId: tile.entity };
      const size = options.size ?? "single";
      if (!isSize(size)) throw new Error(t("addon.errors.pages.size"));
      const appearance: PageTile["appearance"] = { label: tile.name, ...(size !== "single" ? { presentation: size as Size } : {}), ...clone(lookOfOptions(options)) };
      const interaction = clone(pressOfOptions(options));
      // A key keeps its id: an edit of one key is not a new key.
      const mine = keys.filter((key) => key.in === tile.entity).sort((a, b) => (a.key ?? 0) - (b.key ?? 0));
      const children = mine.length ? mine.map((key) => childOf(key, key.id || instanceId())) : old?.children;
      draft.pages[Math.floor(slot / cells)].tiles.push({ id: old?.id || instanceId(), content, appearance, interaction,
        ...(children?.length ? { children: clone(children) } : {}),
        placement: { row: Math.floor((slot % cells) / grid.columns), column: slot % grid.columns,
          ...dimensions(size as Size, grid) } });
    }
  });
}

/** A section taken away (docs/PAGES.md "Sections"): its tiles stay where they stand, loose, or go with it. */
export function removeSection(layout: PageLayout, grid: PageGrid, id: string, withTiles = false) {
  return changePages(layout, grid, (draft) => {
    const page = draft.pages.find((item) => item.sections?.some((section) => section.id === id));
    const section = page?.sections?.find((item) => item.id === id);
    if (!page || !section) throw new Error(t("addon.errors.pages.fields"));
    if (withTiles) page.tiles = page.tiles.filter((tile) => !inside(tile.placement, section.placement));
    page.sections = page.sections!.filter((item) => item !== section);
  });
}
export function remapLayout(layout: PageLayout, grid: PageGrid) {
  const result = clone(layout), ids = new Map(result.pages.map((page) => [page.id, instanceId()]));
  result.homePageId = ids.get(result.homePageId)!;
  for (const page of result.pages) {
    page.id = ids.get(page.id)!;
    page.topbar = copyBar(page.topbar);
    for (const section of sectionsOf(page)) section.id = instanceId();
    for (const tile of allTiles(page)) {
      tile.id = instanceId();
      for (const child of tile.children || []) child.id = instanceId();
      if (tile.content.kind === "navigation" && tile.content.target.kind === "page") {
        const id = ids.get(tile.content.target.pageId);
        if (!id) throw new Error(t("addon.errors.pages.page_missing"));
        tile.content.target.pageId = id;
      }
      // A button's pages, by their ids (docs/BUTTON.md).
      for (const press of [tile.interaction.button?.tap, tile.interaction.button?.hold]) if (press?.page !== undefined) {
        const id = ids.get(press.page);
        if (!id) throw new Error(t("addon.errors.pages.page_missing"));
        press.page = id;
      }
    }
  }
  return validatePages(result, grid);
}

export type PageConnection = { tileId: string; from: string; to: string; home: boolean };
export function connections(layout: PageLayout): PageConnection[] {
  return layout.pages.flatMap((page) => allTiles(page).flatMap((tile): PageConnection[] => tile.content.kind === "navigation"
    ? [{ tileId: tile.id, from: page.id, to: destination(layout, tile.content.target), home: tile.content.target.kind === "home" }]
    // A button that goes to a page (docs/BUTTON.md) is a way there too, by its tap or its hold.
    : [...new Set([tile.interaction.button?.tap?.page, tile.interaction.button?.hold?.page].filter((to): to is string => Boolean(to)))]
      .map((to) => ({ tileId: tile.id, from: page.id, to, home: false }))));
}
export function initialPositions(layout: PageLayout): Record<string, { x: number; y: number }> {
  const routes = connections(layout), levels = new Map([[layout.homePageId, 0]]), queue = [layout.homePageId];
  for (let i = 0; i < queue.length; i++) {
    const id = queue[i];
    for (const route of routes.filter((route) => route.from === id)) if (!levels.has(route.to)) {
      levels.set(route.to, levels.get(id)! + 1); queue.push(route.to);
    }
  }
  const orphanRow = Math.max(...levels.values()) + 1, columns = new Map<number, number>();
  return Object.fromEntries([layout.pages.find((page) => page.id === layout.homePageId)!, ...layout.pages.filter((page) => page.id !== layout.homePageId)]
    .map((page) => {
      const y = levels.get(page.id) ?? orphanRow, x = columns.get(y) ?? 0;
      columns.set(y, x + 1);
      return [page.id, { x, y }];
    }));
}

/** Shared top-bar edit while old firmware is connected, still independent copies. */
export function setBarItems(layout: PageLayout, grid: PageGrid, pageId: string, items: HeaderItem[], allPages = false) {
  return changePages(layout, grid, (draft) => {
    for (const page of draft.pages) if (allPages || page.id === pageId) {
      const owned = new Set(page.topbar.trailing.map((item) => item.id));
      page.topbar.trailing = items.map((item) => ({ ...clone(item), id: item.id && owned.has(item.id) ? item.id : instanceId() }));
    }
  });
}
