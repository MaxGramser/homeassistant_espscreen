// Another grid for the draft, or another way of hanging (app 0.4.85): the draft laid out on it at once, with a page's
// console and widget column as large as that grid has them (model/places.ts adaptPlaces), and what no longer fits on a new
// page after its own. A layout from elsewhere on a grid of its own is shown on the draft's before it is taken
// (GridReview.vue). Plain functions over the stores, as the draft's tiles are (editor/tiles.ts); the screen gets the grid
// with the next save, and undo takes it back.
import { t } from "../i18n";
import { label, type ChangeLabel } from "../model/change-label";
import * as pages from "../model/pages";
import { adaptPlaces } from "../model/place-edits";
import { useDocumentStore } from "../stores/document";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import type { PageDocument, PageGrid, PageLayout } from "../types";
import { placeRules } from "./places";

const toast = (message: string) => useUiStore().toast(message);
const onGrid = (layout: PageLayout, source: PageGrid, target: PageGrid) => {
  const doc = useDocumentStore();
  return adaptPlaces(layout, doc.heldTo(source), doc.screenGridOf(target), placeRules(doc.screenGridOf(target)));
};

/** The draft on another grid, and hung another way when `upright` says so; a grid that does not hold it throws. */
function layOut(target: PageGrid, turned?: { upright: boolean; said: ChangeLabel }) {
  const doc = useDocumentStore(), before = doc.document!;
  const adapted = onGrid(before, doc.documentGrid!, target), added = adapted.pages.length - before.pages.length;
  doc.applyDocument(adapted, { grid: target, ...turned });
  if (added > 0) toast(t("editor.grid.pages_added", { n: added }, added));
}

/** Another grid for the open screen, chosen beside the mockup. */
export function chooseGrid(columns: number, rows: number) {
  const doc = useDocumentStore(), target = { columns, rows };
  if (!doc.document || !doc.documentGrid || pages.sameGrid(target, doc.documentGrid) || !doc.takesGrid(target)) return;
  try { layOut(target); }
  catch (error: any) { toast(error.message); }
}

/** The grids of a way of hanging, the nearest to the one the screen keeps for it first. */
function gridsOf(way: { columns: number; rows: number; min: number[]; max: number[] }): PageGrid[] {
  const grids: PageGrid[] = [], cells = way.columns * way.rows;
  for (let columns = way.min[0]; columns <= way.max[0]; columns++)
    for (let rows = way.min[1]; rows <= way.max[1]; rows++) grids.push({ columns, rows });
  return grids.sort((a, b) => Number(!pages.sameGrid(a, way)) - Number(!pages.sameGrid(b, way))
    || Math.abs(a.columns * a.rows - cells) - Math.abs(b.columns * b.rows - cells) || Math.abs(a.columns - way.columns) - Math.abs(b.columns - way.columns));
}
/** Stand the open screen up or lay it down (on glass that turns): the draft goes on the grid the screen keeps for that way,
 * or where its tiles need more pages than the screen takes there, on the nearest grid of that way that holds them. The
 * screen turns and starts again with the next save. */
export function chooseHang(upright: boolean) {
  const doc = useDocumentStore(), grids = useScreenStore().currentScreen?.grids;
  if (!doc.document || !doc.documentGrid || !grids || doc.documentUpright === null || doc.documentUpright === upright) return;
  let first = "";
  for (const target of gridsOf(grids[upright ? "portrait" : "landscape"])) {
    try { return layOut(target, { upright, said: label(upright ? "stood_up" : "laid_down") }); }
    catch (error: any) { first ||= error.message; }
  }
  if (first) toast(first);
}

// ---- Shown before it is taken ----
function reviewGrid(record: PageDocument, target: PageGrid, copy: boolean, message = "", said?: ChangeLabel) {
  const doc = useDocumentStore();
  try {
    if (record.layout.pages.length > doc.editorLayout.grid.pages) throw new Error(t("addon.errors.pages.adapt_pages"));
    doc.gridReview = { record: pages.clone(record), layout: onGrid(record.layout, record.sourceGrid, target),
      target: { columns: target.columns, rows: target.rows }, copy, message, said };
  } catch (error: any) { toast(error.message); }
}
/** The draft on the grid the screen says it has now, where it cannot take the draft's. */
export function reviewScreenGrid() {
  const doc = useDocumentStore(), shape = useScreenStore().currentScreen?.shape;
  if (!doc.document || !doc.documentGrid || !shape) return;
  reviewGrid({ format: "pages-v2", layout: doc.document, sourceGrid: doc.documentGrid, revision: doc.documentRevision || "" }, shape, false);
}
export function acceptGridReview() {
  const doc = useDocumentStore(), review = doc.gridReview;
  if (!review) return;
  doc.gridReview = null;
  if (review.copy) takeLayout({ ...review.record, layout: review.layout, sourceGrid: review.target }, review.message, review.said);
  else doc.applyDocument(review.layout, { grid: review.target });
}
/** Another layout becomes the draft, with new ids for its pages, as one step of undo; on another grid it is shown first. */
export function takeLayout(record: PageDocument, message: string, said?: ChangeLabel) {
  const doc = useDocumentStore();
  if (!doc.documentGrid) return;
  if (!pages.sameGrid(record.sourceGrid, doc.documentGrid)) return reviewGrid(record, doc.documentGrid, true, message, said);
  try {
    const copied = pages.remapLayout(record.layout, doc.heldTo(doc.documentGrid));
    const idMap = new Map(record.layout.pages.map((page, index) => [page.id, copied.pages[index].id]));
    doc.replaceDocument(copied, Object.fromEntries(Object.entries(record.workspace?.positions || {}).map(([id, point]) => [idMap.get(id)!, pages.clone(point)])), said);
    toast(message);
  } catch (error: any) { toast(error.message); }
}
