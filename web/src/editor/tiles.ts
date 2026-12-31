// Editing the draft's tiles (stores/document.ts): a tile added from the library, placed, moved to another page, sized,
// given its options, its action and its name, taken off, and a bedside clock's keys moved between the clock and the grid.
// Plain functions over the stores, as the draft's pages are (editor/pages.ts): each asks for the stores when it is called.
// What a tile may become (its sizes, the handles' choices) is read here as the mockup and the drawer draw it.
import { t } from "../i18n";
import { askConfirm } from "../composables/useConfirm";
import { dimensions, effectiveControls, entriesOf, isFull, isWide, newTile, pageTarget, sizeOf, type Size } from "../model/layout";
import { wideDisplay } from "../model/catalogue";
import { memoryCrossing } from "../model/memory";
import { validateCardOptions } from "../model/page-validation";
import * as pages from "../model/pages";
import { isTallSize, sizeColumns, sizesOn, spanOf, spanOffered } from "../model/sizes";
import { canonicalOptions, coupledOptions, growthOf, withoutTap, type TilePanel } from "../model/tile-options";
import { isPluginTile, PLUGIN_TILE_OPTIONS } from "../model/plugins";
import { startLook } from "../model/sensor-look";
import { energyFits } from "../model/ui-scale";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useInspectorStore } from "../stores/inspector";
import { useInventoryStore } from "../stores/inventory";
import { usePluginsStore } from "../stores/plugins";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import { commitArrangement, commitLayout } from "./arrange";
import { addPage } from "./pages";
import { homeless, landing, placeOfTile, placeOn, placeTakes, putIn, resizeWidget, setPlace, sizesInPlace, placeOffered } from "./places";
import type { Place } from "../model/places";
import type { ChildTile, Layout, Tile } from "../types";

const toast = (message: string) => useUiStore().toast(message);
// The tile as the draft has it now: a tile from an older drawing of the mockup is found again by its id.
const currentView = (tile: Tile, layout: Layout | null = useDocumentStore().layout) =>
  tile.id ? layout?.tiles.find((item) => item.id === tile.id) : tile;
export const liveEntries = () => { const layout = useDocumentStore().layout; return layout ? entriesOf(layout) : []; };

// Whether a new tile of this entity goes on, as a library click or drag makes it (its own action and line come later, in
// its settings). Past nine tenths of the screen's memory for tiles, and past all of it, the editor asks first. A warning,
// not a rule (app 0.4.61): a screen measured far less room than the screens it was priced on (GitHub #157), and a screen
// protects itself when it runs short, so whoever wants to try may. True at once when there is nothing to ask, else the
// answer to the question (useConfirm).
export function confirmMemory(entity: string): true | Promise<boolean> {
  const scr = useScreenStore(), doc = useDocumentStore(), memory = scr.screenMemory;
  if (!memory || scr.memoryMeasuring || !doc.layout) return true;
  const crossing = memoryCrossing(doc.layout.tiles, { entity }, memory, doc.document?.pages || [], usePluginsStore().pluginTileOf);
  if (!crossing) return true;
  return askConfirm(t(`editor.memory.confirm_${crossing.line}`, { n: Math.min(999, Math.round(crossing.share * 100)) }), { confirm: t("editor.confirm.add_anyway") });
}

// ---- Placing tiles ----
export function placeTile(tile: Tile, target: number) {
  const doc = useDocumentStore(), entities = useEntitiesStore();
  if (!doc.layout) return false;
  entities.loadCapabilities([tile.entity]);
  const moving = currentView(tile) || tile, edit = landing(moving, target);
  if ("refused" in edit && edit.refused.startsWith("editor.places.")) toast(t(edit.refused));
  const placed = "refused" in edit ? false : commitArrangement(edit.entries, { blocks: edit.blocks });
  if (placed && !entities.liveStates[tile.entity]) doc.loadStates();
  return placed;
}
/** A new tile from the picker or a drag: its default options, and for the energy card the smallest size its diagram fits
 * on this glass (app 0.4.77), since a 2 x 2 card is too low for it on some. */
export function startTile(id: string): Tile {
  const tile = newTile(id, useScreenStore().coversByDefault);
  // A sensor whose state is a number starts as a meter, its look and range fitting what it measures (model/sensor-look.ts),
  // and LookTip offers the others once it landed.
  if (id.startsWith("sensor.")) {
    const look = startLook(id, useEntitiesStore().liveStates[id], useScreenStore().supports);
    return look ? { ...tile, options: canonicalOptions(id, { ...tile.options, ...look }, false) } : tile;
  }
  // A calendar card shows more as it gets more room (firmware 0.56.0): it starts 2 x 2 where the screen takes that size,
  // else double width, else in one cell.
  if (id.startsWith("calendar.")) {
    const sizes = tileSizeChoices(tile), size = ["square", "wide"].find((choice) => sizes.includes(choice as Size));
    return size ? { ...tile, options: { ...tile.options, size } } : tile;
  }
  // A plugin's tile starts at the smallest size its manifest takes: a tile of 2 x 2 and up never stands in one cell.
  if (usePluginsStore().pluginTileOf(id)) {
    const size = smallestPluginSize(tile);
    return size && size !== "single" ? { ...tile, options: { ...tile.options, size } } : tile;
  }
  if (id !== "screen.energy") return tile;
  const fitting = sizesUp(tile);
  return { ...tile, options: { ...tile.options, size: fitting.includes("square") ? "square" : fitting[0] ?? "full" } };
}
/** Whether one more tile of this entity may stand on the screen: only so many tiles, and most entities once. */
function takesAnother(id: string) {
  const doc = useDocumentStore(), tiles = doc.layout?.tiles;
  return Boolean(tiles && tiles.length < doc.tileLimit && (useScreenStore().repeatable(id) || !tiles.some((tile) => tile.entity === id)));
}
/** A click in the picker: the marked empty cell or key place, else the selected page's first free cell; what the library
 * shows for a page's console or column, and a widget that lives there alone, goes in there. Never silently spilled onto
 * another page. `ready`: the tile as the library's Tiles view showed it (a size and its controls); a new one otherwise. */
export async function addTile(id: string, ready?: Tile) {
  const doc = useDocumentStore(), insp = useInspectorStore(), entities = useEntitiesStore();
  if (!takesAnother(id)) return;
  // Past the screen's memory the tile waits for the answer; otherwise it goes on at once.
  const allowed = confirmMemory(id);
  if (allowed !== true && !(await allowed)) return;
  if (insp.insert?.kind === "key") return addKey(id, insp.insert);
  // A sensor's look follows what Home Assistant says of it: read it first when the library has not yet.
  if (id.startsWith("sensor.") && !entities.liveStates[id]) await entities.reloadState(id);
  if (!doc.layout) return;
  const tile = ready ?? startTile(id), page = Math.max(0, doc.document!.pages.findIndex((one) => one.id === doc.selectedPageId));
  const place = useUiStore().place || (homeless(id) ? (placeTakes("widgets", id) ? "widgets" : "console") : "");
  if (place && placeTakes(place, id) && (insp.insertAt < 0 || homeless(id))) addToPlace(place, page, tile, ready);
  else addToGrid(page, tile, ready);
}
/** A new key on the key place marked under a bedside clock. */
function addKey(id: string, { holder, key }: { holder: string; key: number }) {
  const doc = useDocumentStore(), insp = useInspectorStore(), clock = doc.layout?.tiles.find((item) => item.id === holder);
  insp.insert = null;
  if (!clock || !placeKey(newTile(id), clock, key)) return;
  // The key in the place it was put in: the same entity may stand under the clock twice (firmware 0.16.0+).
  const keys = doc.layout!.tiles.filter((item) => item.entity === id && item.in === clock.entity);
  const added = keys.find((item) => item.key === key) ?? keys[0];
  if (added) insp.openTile(added);
}
/** A new tile in the page's console or widget column. A page without one offers to turn it on. */
function addToPlace(place: Place, page: number, tile: Tile, ready?: Tile) {
  const before = tileIds();
  if (!placeOn(page, place)) {
    const turnOn = { label: t(`editor.places.turn_on_${place}`), run: () => { if (setPlace(page, place, true)) void addTile(tile.entity, ready); } };
    return useUiStore().toast(t("editor.places.only_widgets"), placeOffered(place) ? turnOn : undefined);
  }
  // Refused, the cell stays the chosen one: the next try goes there too. So it does on the grid (addToGrid).
  if (!putIn(place, page, tile)) return;
  useInspectorStore().insert = null;
  useEntitiesStore().loadCapabilities([tile.entity]);
  const added = addedSince(before, tile.entity);
  if (added && useUiStore().phone) useDocumentStore().markAdded(added);
}
/** A new tile on the marked cell, else on the first free one of the page. */
function addToGrid(page: number, tile: Tile, ready?: Tile) {
  const doc = useDocumentStore(), insp = useInspectorStore(), ui = useUiStore(), { grid, firstFree, occupied } = doc.editorLayout;
  const free = firstFree(occupied(liveEntries()), sizeOf(tile), page * grid.slots);
  const slot = insp.insertAt >= 0 ? insp.insertAt : free < (page + 1) * grid.slots ? free : -1;
  if (slot < 0) {
    // A full page takes nothing silently from elsewhere; the person may put the tile on a new page of its own instead.
    const onNewPage = { label: t("editor.pages.place_on_new_page"), run: () => { if (addPage()) void addTile(tile.entity, ready); } };
    return ui.toast(t("editor.pages.selected_full"), doc.document!.pages.length < grid.pages ? onNewPage : undefined);
  }
  const before = tileIds();
  if (!placeTile(tile, slot)) return;
  insp.insert = null;
  const added = addedSince(before, tile.entity);
  if (added && ui.phone) doc.markAdded(added);
  else if (added) insp.openTile(added);
  offerLook(tile.entity, before);
}
/** The ids of the open layout's tiles now, to tell a tile just added from those that were there. */
export const tileIds = () => new Set((useDocumentStore().layout?.tiles ?? []).map((item) => item.id));
/** The tile of this entity that was not there `before`. */
const addedSince = (before: Set<string | undefined>, entity: string) =>
  useDocumentStore().layout?.tiles.find((item) => item.entity === entity && item.id && !before.has(item.id));
/** A sensor just added as a meter: the tip beside it offers its other looks (LookTip), unless the person put the tips
 * away. */
export function offerLook(entity: string, before: Set<string | undefined>) {
  const ui = useUiStore();
  const added = addedSince(before, entity);
  if (added?.id && added.in === undefined && added.options?.display === "meter" && ui.lookTips && !ui.phone) ui.lookTip = { tileId: added.id };
}
export function removeTile(tile: Tile) {
  if (!tile.id) return;
  const doc = useDocumentStore();
  if (doc.editDocument((draft) => {
    for (const page of draft.pages) {
      pages.keepTiles(page, (item) => item.id !== tile.id);
      // A key goes from under its clock; a clock takes its keys with it.
      for (const item of pages.allTiles(page)) if (item.children) {
        item.children = item.children.filter((child) => child.id !== tile.id);
        if (!item.children.length) delete item.children;
      }
    }
  }))
    doc.undoToast(t("editor.layout.removed", { name: tile.name || useEntitiesStore().entityName(tile.entity) }));
}
// Moving a tile without dragging it (app 0.2.78), for a finger on a phone and for anyone who can't drag: the first free
// cell of that page, else its first cell, where the tile in the way swaps places as it does for a drop or an arrow key.
// `page` counts from 0; the page after the last one starts a new page.
export function moveTileToPage(tile: Tile, page: number) {
  const doc = useDocumentStore(), layout = doc.layout, { grid, firstFree, occupied, pageOf } = doc.editorLayout;
  tile = currentView(tile) || tile;
  if (!layout || !Number.isInteger(page) || page < 0 || page >= grid.pages || page === pageOf(tile.slot)) return false;
  const slot = firstFree(occupied(entriesOf(layout).filter((e) => e.tile !== tile)), sizeOf(tile), page * grid.slots);
  const moved = placeTile(tile, slot >= 0 && pageOf(slot) === page ? slot : page * grid.slots);
  if (!moved) toast(t("editor.layout.no_room", { page: page + 1 }));
  return moved;
}
/** The pages a tile can be moved to, by name: every page but its own. None for a key, which stands on its clock's page. */
export function otherPages(tile: Tile) {
  const doc = useDocumentStore(), { pageOf } = doc.editorLayout;
  if (tile.in !== undefined || tile.entity === "screen.nightstand" || !doc.document) return [];
  // The page's number always, and its title after it: pages often share a title (the screen's name), and the number is
  // what tells them apart.
  return doc.document.pages.map((page, index) => {
    const number = t("editor.page.label", { page: index + 1 }), title = pages.titleOf(doc.document!, page);
    return { index, name: title && title !== number ? `${number} · ${title}` : number };
  })
    .filter((page) => page.index !== pageOf(tile.slot));
}
/** Moves a tile to the first free cell of another page, and the editor goes there with it. */
export function moveTileAndFollow(tile: Tile, page: number) {
  const doc = useDocumentStore(), id = doc.document?.pages[page]?.id;
  const moved = moveTileToPage(tile, page);
  if (moved && id) doc.selectedPageId = id;
  return moved;
}

// ---- Sizes ----
/** The sizes the screen takes on the draft's grid: one given its grid with the layout (firmware 0.53.0+) every size of
 * that grid, an older one those it named for the grid it was built with. */
function screenSizes(): string[] {
  const screen = useScreenStore().currentScreen;
  return screen?.grids ? sizesOn(useDocumentStore().editorLayout.grid) : screen?.tile_sizes || [];
}
export function tileSizeChoices(tile: Tile): Size[] {
  const doc = useDocumentStore(), { grid } = doc.editorLayout, taller = useInventoryStore().tallerTilesEnabled;
  // The bedside clock fills its page, always (docs/BEDSIDE.md): the screen draws its time and keys only over the whole
  // page, and the add-on refuses a smaller one (GitHub #475), so no handle makes it smaller.
  if (tile.entity === "screen.nightstand") return ["full"];
  const choices: Size[] = ["single", "wide"];
  const said = screenSizes();
  // A forecast or the sun's path needs width: nothing one column wide and taller than a row.
  const narrow = wideDisplay(tile.entity.split(".")[0], tile.options?.display);
  if (taller) for (const size of ["tall", "square"] as const) {
    if (!said.includes(size) || grid.rows < 2 || (size === "square" && grid.columns < 2)) continue;
    if (size === "tall" && narrow) continue;
    choices.push(size);
  }
  // Every other rectangle the screen said its grid takes (firmware 0.19.0, app 0.4.32): 3 x 2, 2 x 3 and the rest.
  for (const size of said) {
    const span = spanOf(size);
    if (!span || !spanOffered(span.columns, span.rows, grid) || (span.rows > 1 && !taller) || (span.columns === 1 && narrow)) continue;
    choices.push(size as Size);
  }
  const plugin = usePluginsStore().pluginTileOf(tile.entity);
  if (!pageTarget(tile.entity) && !plugin) choices.push("full");
  if (plugin) return pluginSizes(plugin.tile, choices, grid);
  // The energy card's diagram takes a size it fits (app 0.4.77): on a small glass a page of its own, never a single cell.
  if (tile.entity === "screen.energy") return choices.filter((size) => {
    const { columns, rows } = dimensions(size, grid);
    return energyFits(doc.screenShape, grid.columns, grid.rows, columns, rows, useCanvasStore().foot ?? "bar");
  });
  return choices;
}
/** The sizes a tile may have, the smallest first. */
function sizesUp(tile: Tile): Size[] {
  const { grid } = useDocumentStore().editorLayout;
  const area = (size: Size) => { const d = dimensions(size, grid); return d.columns * d.rows; };
  return tileSizeChoices(tile).sort((a, b) => area(a) - area(b));
}
/** A plugin's tile takes the rectangles between its manifest's `min` and `max`, and the whole page with `full: true` or
 * where its `max` reaches the grid (a 3 x 3 tile on a grid of 3 x 3 is the whole page; plugin API 0.25). */
function pluginSizes(tile: { min: string | null; max: string | null; full?: boolean }, choices: Size[], grid: { columns: number; rows: number }): Size[] {
  if (!tile.min || !tile.max) return tile.full ? ["full"] : [];
  const least = dimensions(tile.min as Size, grid), most = dimensions(tile.max as Size, grid);
  const sizes = choices.filter((size) => { const d = dimensions(size, grid);
    return d.columns >= least.columns && d.rows >= least.rows && d.columns <= most.columns && d.rows <= most.rows; });
  const reaches = most.columns >= grid.columns && most.rows >= grid.rows && least.columns <= grid.columns && least.rows <= grid.rows;
  return tile.full || reaches ? [...sizes, "full"] : sizes;
}
/** The smallest size a plugin's tile takes on this screen, for a new tile and for leaving the whole page. */
const smallestPluginSize = (tile: Tile): Size | null => sizesUp(tile)[0] ?? null;
/** Edge resizing keeps the anchor and every neighbouring tile in place. */
export function resizeChoices(tile: Tile, axis: "columns" | "rows"): Size[] {
  const doc = useDocumentStore(), current = currentView(tile), { grid, fits, occupied } = doc.editorLayout;
  const placed = current && sizesInPlace(current, axis);
  if (placed) return placed;
  if (!current || !doc.layout || (axis === "rows" && !useInventoryStore().tallerTilesEnabled)) return [];
  const before = dimensions(sizeOf(current), grid), other = axis === "columns" ? "rows" : "columns";
  const taken = occupied(entriesOf(doc.layout).filter((entry) => entry.tile.id !== current.id));
  const owned = doc.document?.pages.flatMap(pages.allTiles).find((item) => item.id === current.id);
  return tileSizeChoices(current).filter((size) => {
    // The handles are the only way to size a tile (app 0.4.32), the whole page too: it keeps its top left corner, so a
    // tile there grows into the page and a page shrinks back into a tile.
    const start = size === "full" ? current.slot - (current.slot % grid.slots) : current.slot;
    if (!owned || dimensions(size, grid)[other] !== before[other] || start !== current.slot || !fits(taken, current.slot, size)) return false;
    try { validateCardOptions(owned, current.entity, size); return true; }
    catch { return false; }
  });
}
/** What a tile's choices are worked out from (model/tile-options.ts): what Home Assistant says the entity can do, the
 * screen's firmware and board, the domain's control sets and what the entity reports now. The inspector's and the tip's. */
export function tilePanel(tile: Tile): TilePanel {
  const inv = useInventoryStore(), scr = useScreenStore(), entities = useEntitiesStore();
  return { caps: entities.capabilities[tile.entity], supports: scr.supports, pictures: scr.pictures, catalogue: inv.inventory.controls?.[tile.entity.split(".")[0]],
    columns: useDocumentStore().editorLayout.grid.columns, attributes: entities.liveOf(tile.entity)?.a || {}, rangeless: scr.currentScreen?.climate_range === false,
    vacuumTile: scr.currentScreen ? scr.currentScreen.vacuum_tile !== false : undefined,
    vacuumFloor: scr.currentScreen ? scr.currentScreen.vacuum_floor !== false : undefined,
    lightPresets: scr.currentScreen ? scr.currentScreen.light_presets === true : undefined,
    sceneTiles: scr.currentScreen ? scr.currentScreen.scene_tiles === true : undefined, place: placeOfTile(tile)?.place };
}
/** What a tile's size brings with it: the richest control set that keeps what it drew, where it grew (growthOf), and the
 * control it had written down where its room now offers others. The tile at that size as the page will hold it, and what
 * it grew by. resizeTile writes exactly this, and the page shows it while the edge is still held (TileResize.vue). */
export function sizedTile(tile: Tile, size: Size): { tile: Tile; growth: ReturnType<typeof growthOf>; upgrade: string | null } {
  const doc = useDocumentStore(), { grid } = doc.editorLayout, before = sizeOf(tile), from = dimensions(before, grid), to = dimensions(size, grid);
  const growth = to.columns * to.rows > from.columns * from.rows ? growthOf(tile, tilePanel(tile), before, size) : null;
  const upgrade = growth?.suggested && growth.suggested !== growth.drawn ? growth.suggested : null;
  const options = { ...tile.options } as NonNullable<Tile["options"]>;
  if (usePluginsStore().pluginTileOf(tile.entity) || isPluginTile(tile.entity)) {
    for (const key of Object.keys(options)) if (!PLUGIN_TILE_OPTIONS.includes(key)) delete options[key];
  } else if (from.rows === 1 && to.rows > 1 && options.controls === undefined && !pageTarget(tile.entity)) {
    // Gaining height exposes choices, it never opts into a default control. A tile without controls keeps none: the
    // add-on refuses a stored one (a Go to page tile, the map, the energy card).
    const controls = effectiveControls(tile, useInventoryStore().inventory) || "none";
    if (canonicalOptions(tile.entity, { ...options, controls }).controls !== undefined) options.controls = controls;
  }
  // Direct controls take the standard face without the small slider (tile-options.ts coupledOptions).
  if (upgrade && !tile.entity.startsWith("screen.")) { options.controls = upgrade; delete options.inline; }
  if (size === "single") delete options.size; else options.size = size;
  return { tile: { ...tile, options }, growth, upgrade };
}
export function resizeTile(tile: Tile, size: Size, axis: "columns" | "rows") {
  const current = currentView(tile);
  if (!current || size === sizeOf(current) || !resizeChoices(current, axis).includes(size)) return false;
  if (placeOfTile(current)) return resizeWidget(current, size);
  const doc = useDocumentStore(), { grid } = doc.editorLayout, before = sizeOf(current);
  // A tile that grows shows what its room adds (app 0.4.89), written with the size as one step of undo, and the tip beside
  // it asks whether that is wanted (components/GrowTip.vue).
  const { tile: { options: after = {} }, growth, upgrade } = sizedTile(current, size);
  const done = doc.editDocument((draft) => {
    const owned = draft.pages.flatMap(pages.allTiles).find((item) => item.id === current.id)!;
    // Its interaction as the size leaves it (sizedTile): a plugin's tile keeps only PLUGIN_TILE_OPTIONS (GitHub #224), so
    // one that got a control before saves again; any other has the control its room asks for.
    if (owned.content.kind === "plugin")
      for (const key of Object.keys(owned.interaction)) { if (!PLUGIN_TILE_OPTIONS.includes(key)) delete owned.interaction[key as keyof typeof owned.interaction]; }
    else if (after.controls !== undefined) {
      owned.interaction.controls = after.controls;
      if (after.inline === undefined) delete owned.interaction.inline;
    }
    Object.assign(owned.placement, dimensions(size, grid));
    if (size === "single") delete owned.appearance.presentation;
    else owned.appearance.presentation = size;
  });
  const ui = useUiStore();
  ui.growTip = done && growth && (growth.gained || upgrade) && current.id ? { tileId: current.id, before, size, applied: upgrade } : null;
  return done;
}

// ---- A tile's options, action and name ----
/** The tile as one choice leaves it: the choice with what goes along with it (a control takes the standard face, an action
 * its tap), in the form the add-on stores. The one answer to "what does this do to the tile": a click writes it
 * (setTileOption) and the pointer resting on the choice shows it (stores/inspector.ts previewed). */
export function withOption(tile: Tile, key: string, value: unknown): Tile {
  const domain = tile.entity.split(".")[0], wide = key === "display" && wideDisplay(domain, value) && !isWide(tile);
  const coupled = coupledOptions(tile.options, key, value, Boolean(useInventoryStore().inventory.controls?.[domain]));
  return { ...tile, options: canonicalOptions(tile.entity, { ...coupled, ...(wide ? { size: "wide" } : {}) }, tile.in !== undefined) };
}
/** The same for several choices at once (setTileOptions). */
export const withOptions = (tile: Tile, changes: Record<string, unknown>): Tile =>
  ({ ...tile, options: canonicalOptions(tile.entity, { ...tile.options, ...changes }, tile.in !== undefined) });
/** Room for a tile whose size was just changed in `layout`, a copy of the draft's. False when the edit is off, which is said. */
function madeRoom(tile: Tile, layout: Layout): boolean {
  const { firstFree, fits, nearestFree, occupied, pageOf, startOf } = useDocumentStore().editorLayout, size = sizeOf(tile);
  const taken = occupied(entriesOf(layout).filter((e) => e.tile !== tile));
  if (isFull(tile)) {
    if (clearedPage(tile, layout)) return true;
    const slot = firstFree(taken, "full");
    if (slot >= 0) { tile.slot = slot; return true; }
    toast(t("editor.layout.no_free_page"));
    return false;
  }
  const own = startOf(tile.slot, size), slot = fits(taken, own, size) ? own : nearestFree(taken, size, own);
  if (slot >= 0) { tile.slot = slot; return true; }
  toast(t("editor.layout.no_room", { page: pageOf(tile.slot) + 1 }));
  return false;
}
/** A card that grows to the whole page keeps its page: the other tiles there move to the first free cells after it. False,
 * and nothing moved, with no room for them all. */
function clearedPage(tile: Tile, layout: Layout): boolean {
  const { grid, cellsOf, firstFree, occupied, pageOf } = useDocumentStore().editorLayout, page = pageOf(tile.slot);
  const others = layout.tiles.filter((one) => one !== tile && pageOf(one.slot) === page);
  const taken = occupied(entriesOf(layout).filter((e) => e.tile !== tile && !others.includes(e.tile)));
  const moved: [Tile, number][] = [];
  for (const other of others) {
    const slot = firstFree(taken, sizeOf(other), (page + 1) * grid.slots);
    if (slot < 0) return false;
    moved.push([other, slot]);
    for (const cell of cellsOf(slot, sizeOf(other))) taken.add(cell);
  }
  for (const [other, slot] of moved) other.slot = slot;
  tile.slot = page * grid.slots;
  return true;
}
// Inspector resizing may find the nearest fitting rectangle. Edge handles above keep the anchor fixed so that dragging an
// edge never moves the tile.
export function setTileOption(tile: Tile, key: string, value: unknown, field?: string) {
  const doc = useDocumentStore(), inv = useInventoryStore();
  if (!doc.layout) return;
  const { grid, normalize } = doc.editorLayout;
  const layout = pages.clone(doc.layout);
  tile = currentView(tile, layout) || tile;
  const domain = tile.entity.split(".")[0], caps = useEntitiesStore().capabilities[tile.entity], wasSize = sizeOf(tile);
  // Beyond single, wide and the whole page, a size is one the screen said it takes (tall and square 0.3.1, spans 0.19.0).
  if (key === "size" && !["single", "wide", "full"].includes(String(value)) && ((isTallSize(value) && !inv.tallerTilesEnabled) || !screenSizes().includes(String(value)))) return;
  if (key === "size" && isTallSize(value) && sizeColumns(value) === 1 && wideDisplay(domain, tile.options?.display)) return;
  // Perform action is a choice with a second step (app 0.4.0, GitHub #47): nothing is stored until an action is chosen,
  // which comes here as `action` and brings the tap choice with it.
  if (key === "tap" && value === "action" && !tile.options?.action) return;
  const previousControls = effectiveControls(tile, inv.inventory);
  // Direct controls need the standard layout without a mini slider, and vice versa (tile-options.ts).
  tile.options = coupledOptions(tile.options, key, value, Boolean(inv.inventory.controls?.[domain]));
  if (key === "size" && isTallSize(value) && dimensions(wasSize, grid).rows === 1 && !("controls" in tile.options))
    tile.options.controls = previousControls || "none";
  if (key === "display" && wideDisplay(domain, value) && !isWide(tile) && !placeOfTile(tile)) tile.options.size = "wide";
  // A card that becomes wide gets the first direct control Home Assistant offers when the usual one isn't there.
  const catalogue = inv.inventory.controls?.[domain];
  if (key === "size" && value !== "full" && sizeColumns(value) > 1 && caps && catalogue && !("controls" in tile.options) && !caps.controls.includes(catalogue.default))
    tile.options.controls = catalogue.choices.find((c) => c.key !== "none" && caps.controls.includes(c.key))?.key || "none";
  if (sizeOf(tile) !== wasSize && !madeRoom(tile, layout)) return;
  // What the add-on would still change is never stored (its canonical form): a default, a stale action or picture setting.
  tile.options = canonicalOptions(tile.entity, tile.options, tile.in !== undefined);
  normalize(layout);
  commitLayout(layout, field);
}
/** Several choices of a tile at once, as one step of undo: a preset that sets more than one (the calendar card's Free or
 * busy also turns Starts soon on). Only for choices that leave the tile's size, face and controls alone. */
export function setTileOptions(tile: Tile, changes: Record<string, unknown>) {
  const doc = useDocumentStore();
  if (!doc.layout) return;
  const layout = pages.clone(doc.layout);
  tile = currentView(tile, layout) || tile;
  tile.options = withOptions(tile, changes).options;
  doc.editorLayout.normalize(layout);
  commitLayout(layout);
}
// A navigation tile goes to another page: its entity changes (screen.page_<n>). One tile per page it goes to, unless the
// firmware takes several (0.2.65). The page after the last one becomes a new, empty page to fill (app 0.2.78).
export function retargetPageTile(tile: Tile, page: number) {
  const doc = useDocumentStore();
  if (!tile.id || !Number.isInteger(page) || page < 1 || page > doc.editorLayout.grid.pages) return false;
  if (!useScreenStore().pageTilesRepeat && doc.layout?.tiles.some((other) => other.id !== tile.id && pageTarget(other.entity) === page)) {
    toast(t("editor.layout.page_taken", { page })); return false;
  }
  return doc.editDocument((draft) => {
    while (draft.pages.length < page) draft.pages.push(pages.emptyPage(draft.pages.at(-1)!.topbar));
    const source = draft.pages.flatMap(pages.allTiles).find((item) => item.id === tile.id);
    if (!source || source.content.kind !== "navigation") throw new Error(t("addon.errors.pages.tile_missing"));
    // A link that follows Home stays one when the page it is sent to is the home page (app 0.4.2): it keeps following Home
    // when another page becomes it, instead of turning into a fixed link to this page.
    if (source.content.target.kind === "home" && draft.pages[page - 1].id === draft.homePageId) return;
    source.content.target = { kind: "page", pageId: draft.pages[page - 1].id };
  });
}
// Perform action with its action (app 0.4.0, GitHub #47): the tap choice and the action go into the document together, and
// typing in one of the action's fields is one step of undo, as typing a name is.
export function setTileAction(tile: Tile, action: { action: string; data?: Record<string, unknown> }, field?: string) {
  return useDocumentStore().editDocument((draft) => {
    const found = draft.pages.flatMap(pages.allTiles).find((item) => item.id === tile.id);
    if (!found) throw new Error(t("addon.errors.pages.tile_missing"));
    found.interaction.tap = "action";
    found.interaction.action = pages.clone(action);
    // In the place of a tap of another choice (docs/BUTTON.md).
    if (found.interaction.button?.tap) {
      const button = withoutTap(found.interaction.button);
      if (button) found.interaction.button = button; else delete found.interaction.button;
    }
  }, field);
}
export function setTileName(tile: Tile, value: string) {
  useDocumentStore().editDocument((draft) => {
    const tiles = draft.pages.flatMap(pages.allTiles);
    const found = tiles.find((item) => item.id === tile.id) || tiles.flatMap((item) => item.children || []).find((child) => child.id === tile.id);
    if (found) found.appearance.label = value;
  }, `tile:${tile.id}`);
}

// ---- A bedside clock's keys (app 0.4.12) ----
/** A key dragged onto an empty cell becomes a tile there, the same tile: its id, name, icon and tap go along. */
export function keyToCell(tile: Tile, slot: number) {
  const doc = useDocumentStore(), grid = doc.documentGrid;
  if (!tile.id || !grid) return false;
  const cells = grid.columns * grid.rows, columns = grid.columns;
  return doc.editDocument((draft) => {
    let child: ChildTile | undefined;
    for (const page of draft.pages) for (const item of pages.allTiles(page)) if (item.children) {
      const found = item.children.find((c) => c.id === tile.id);
      if (found) { child = found; item.children = item.children.filter((c) => c !== found); if (!item.children.length) delete item.children; }
    }
    const page = draft.pages[Math.floor(slot / cells)];
    if (!child || !page) return;
    page.tiles.push({ id: child.id, content: child.content, appearance: { ...child.appearance }, interaction: { ...child.interaction },
      placement: { row: Math.floor((slot % cells) / columns), column: slot % columns, columns: 1, rows: 1 } });
  });
}
/** Put a tile on a key place under a bedside clock: a new entity takes the place, a key from another place trades places
 * with what stands there, and a tile from the grid moves off its cell to become that key. Only what a key keeps of a tile
 * goes along: its name, icon and tap. */
export function placeKey(tile: Tile, holder: Tile, key: number) {
  return useDocumentStore().editDocument((draft) => {
    const tiles = draft.pages.flatMap(pages.allTiles), clock = tiles.find((item) => item.id === holder.id);
    if (!clock) return;
    const children = clock.children || [];
    const from = tile.id ? children.findIndex((child) => child.id === tile.id) : -1;
    if (from >= 0) {
      const to = Math.min(key, children.length - 1);
      [children[from], children[to]] = [children[to], children[from]];
    } else {
      if (tile.id) for (const page of draft.pages) {
        pages.keepTiles(page, (item) => item.id !== tile.id);
        for (const item of pages.allTiles(page)) if (item !== clock && item.children) item.children = item.children.filter((child) => child.id !== tile.id);
      }
      const child = pages.childOf(tile, tile.id || pages.instanceId());
      if (key < children.length) children[key] = child; else children.push(child);
    }
    clock.children = children;
  });
}
