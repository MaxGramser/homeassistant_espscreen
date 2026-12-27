// The page's console and widget column in the open draft (docs/PAGES.md "The console and the widget column"): putting
// them on a page and taking them off, their tiles, and what the library offers for each. Plain functions over the stores,
// as the draft's tiles are (editor/tiles.ts); the rules are model/places.ts. Every change is one step of undo.
import { t } from "../i18n";
import { newTile, sizeOf } from "../model/layout";
import * as model from "../model/places";
import type { Place, PlaceRules } from "../model/places";
import { arrangeTiles, changePages } from "../model/pages";
import type { SectionEdit } from "../model/sections";
import { sizeRows, type Size } from "../model/sizes";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { useDragStore } from "../stores/drag";
import { useInspectorStore } from "../stores/inspector";
import { useInventoryStore } from "../stores/inventory";
import { usePluginsStore } from "../stores/plugins";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import type { PageGrid, SectionBlock, Tile } from "../types";
import { commitArrangement } from "./tiles";

const gridOf = () => {
  const doc = useDocumentStore();
  return doc.documentGrid ? doc.screenGridOf(doc.documentGrid) : null;
};
const pluginPlaces = (entity: string) => usePluginsStore().pluginTileOf(entity)?.tile.places;

/** What this glass has room for on a grid, and what each place takes there. */
export function placeRules(grid: PageGrid | null = gridOf()): PlaceRules {
  const doc = useDocumentStore();
  return { room: model.placeRoom(doc.screenShape, grid ?? { columns: 1, rows: 1 }, useCanvasStore().pageBarShown),
    takes: (place, tile) => placeTakes(place, tile.entity),
    least: (tile) => { const least = usePluginsStore().pluginTileOf(tile.entity)?.tile.min; return least ? sizeRows(least) : 1; },
    most: (tile) => { const most = usePluginsStore().pluginTileOf(tile.entity)?.tile.max; return most ? sizeRows(most) : 1; } };
}
export const placeTakes = (place: Place, entity: string) => model.takes(place, entity, pluginPlaces(entity));
/** A plugin's widget that has no other home than a place. */
export const homeless = (entity: string) => model.onlyInPlaces(pluginPlaces(entity));

/** Whether this screen draws a place and its glass has room for it: a board with sections, wide and high enough. */
export function placeOffered(place: Place) {
  if (useScreenStore().currentScreen?.sections !== true) return false;
  const { room } = placeRules();
  return (place === "console" ? room.rows : room.columns) > 0;
}
/** A tile as the library shows it for a place (model/places.ts sampleBlock), on the ground the chosen page's console has. */
export function placeSample(place: Place, tile: Tile) {
  const grid = gridOf(), rules = placeRules(grid), doc = useDocumentStore(), page = doc.document?.pages.findIndex((one) => one.id === doc.selectedPageId) ?? 0;
  const shown = grid && model.sampleBlock(place, tile, grid, rules, place === "console" && placeOn(page, place)?.light);
  return shown ? { ...shown, tile: place === "console" ? tile : model.at(model.dressed(tile), shown.columns, shown.rows, grid) } : null;
}
export const placeOn = (page: number, place: Place) => useDocumentStore().layout?.sections?.find((b) => b.page === page && b.place === place);
/** The place a tile stands in. */
export function placeOfTile(tile: Tile) {
  const layout = useDocumentStore().layout, grid = gridOf();
  return layout && grid && tile.in === undefined ? model.placeAt(layout.sections, tile.slot, grid) : undefined;
}

function apply(edit: SectionEdit) {
  const dragging = useDragStore();
  if (!dragging.active) { dragging.preview = null; dragging.previewBlocks = null; }
  if ("refused" in edit) { useUiStore().toast(t(edit.refused)); return false; }
  return commitArrangement(edit.entries, undefined, edit.blocks);
}

/** A place off its page as one step of undo. A widget that lives there alone goes with it, so it leaves the draft first:
 * an arrangement never drops a tile. Without the column the console takes the whole top (model/places.ts widened). */
function takenOff(page: number, standing: SectionBlock, lost: Tile[], grid: PageGrid) {
  const doc = useDocumentStore(), ids = new Set(lost.map((tile) => tile.id)), layout = doc.layout!, count = doc.document!.pages.length;
  try {
    const left = changePages(doc.document!, grid, (draft) => {
      const owner = draft.pages[page]!;
      owner.sections = owner.sections?.filter((section) => section.id !== standing.id);
      if (!owner.sections?.length) delete owner.sections;
      owner.tiles = owner.tiles.filter((tile) => !ids.has(tile.id));
    });
    const rest = { ...layout, tiles: layout.tiles.filter((tile) => !lost.includes(tile)), sections: layout.sections?.filter((block) => block.id !== standing.id) };
    const edit = standing.place === "widgets" ? model.widened(rest, grid, page, placeRules(grid)) : null;
    if (!edit || "refused" in edit) return { done: doc.applyEdit(left), moved: 0 };
    const done = doc.applyEdit(arrangeTiles(left, grid, edit.entries, edit.blocks));
    return { done, moved: done ? model.spilled(edit, count, grid) : 0 };
  }
  catch (error: any) { useUiStore().toast(error.message); return { done: false, moved: 0 }; }
}

/** A place put on a page, or taken off it. On: what the page has for it goes in, and what no longer fits beside it goes
 * to a page of its own, which is said with the way back. */
export function setPlace(page: number, place: Place, on: boolean) {
  const doc = useDocumentStore(), insp = useInspectorStore(), grid = gridOf();
  if (!doc.layout || !grid || !doc.document) return false;
  const standing = placeOn(page, place);
  if (!on) {
    if (!standing) return false;
    const lost = model.tilesOfPlace(doc.layout, standing, grid).filter((tile) => homeless(tile.entity));
    const before = doc.document.pages.length, { done, moved } = takenOff(page, standing, lost, grid);
    if (done && insp.inspector?.kind === "section" && insp.inspector.id === standing.id) insp.openPage(doc.document.pages[page]!.id);
    if (moved) doc.undoToast(t("editor.places.moved_on", { n: moved, page: before + 1 }));
    else if (done && lost.length) doc.undoToast(t("editor.places.off_with_widgets", { n: lost.length }));
    return done;
  }
  const rules = placeRules(grid);
  // The column starts with the time, and with the weather where Home Assistant has one.
  const weather = useInventoryStore().inventory.entities.find((e) => e.id.startsWith("weather."))?.id;
  const more = place === "widgets" ? ["screen.clock", ...(weather ? [weather] : [])]
    .filter((id) => useScreenStore().repeatable(id) || !doc.layout!.tiles.some((tile) => tile.entity === id)).map((id) => newTile(id)) : [];
  const edit = model.addPlace(doc.layout, grid, page, place, rules, more), before = doc.document.pages.length;
  const moved = model.spilled(edit, before, grid);
  if (!apply(edit)) return false;
  const made = placeOn(page, place);
  if (made) insp.openSection(made.id);
  if (moved) doc.undoToast(t("editor.places.moved_on", { n: moved, page: before + 1 }));
  return true;
}
export function setConsoleLight(id: string, light: boolean) {
  return useDocumentStore().editDocument((draft) => {
    const section = draft.pages.flatMap((page) => page.sections ?? []).find((item) => item.id === id);
    if (section?.place !== "console") return;
    if (light) section.light = true;
    else delete section.light;
  });
}

/** Where a tile lands at a cell (a drop, an arrow key, a click in the library): in the place that cell belongs to by the
 * place's own rules, else on the page as tiles always did. `after`: on the right half of what stands there. */
export function landing(moving: Tile, target: number, anchor = target, after = false): SectionEdit {
  const doc = useDocumentStore(), grid = gridOf(), layout = doc.layout;
  if (!layout || !grid) return { refused: "editor.sections.no_room" };
  const place = model.placeAt(layout.sections, target, grid);
  if (place) return model.putIntoPlace(layout, grid, moving, place.id, target, placeRules(grid), after, anchor < 0 ? undefined : Math.floor(anchor / grid.columns) % grid.rows);
  if (homeless(moving.entity)) return { refused: "editor.places.only_widgets" };
  const entries = doc.editorLayout.arrange(layout.tiles, moving, anchor);
  return entries ? { entries, blocks: layout.sections ?? [] } : { refused: "editor.sections.no_room" };
}
/** A tile put into a page's place from the library, at its end; true when it stands there. */
export function putIn(place: Place, page: number, tile: Tile) {
  const doc = useDocumentStore(), grid = gridOf(), block = placeOn(page, place);
  if (!doc.layout || !grid || !block) return false;
  return apply(model.putIntoPlace(doc.layout, grid, tile, block.id, -1, placeRules(grid)));
}
/** The sizes a tile has in its place: an instrument one, a widget the column's width and the heights the others leave. */
export function sizesInPlace(tile: Tile, axis?: "columns" | "rows"): Size[] | null {
  const doc = useDocumentStore(), block = placeOfTile(tile), grid = gridOf();
  if (!block || !grid || !doc.layout) return null;
  if (block.place === "console" || axis === "columns") return axis ? [] : ["single"];
  return model.widgetRows(doc.layout, grid, tile, placeRules(grid)).flatMap((rows) => model.sizeIn(block, rows, grid));
}
export function resizeWidget(tile: Tile, size: Size) {
  const doc = useDocumentStore(), grid = gridOf();
  if (!doc.layout || !grid || sizeOf(tile) === size) return false;
  return apply(model.highWidget(doc.layout, grid, tile, model.rowsOfSize(size, grid), placeRules(grid)));
}
