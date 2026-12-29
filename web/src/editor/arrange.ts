// Where the draft's tiles stand, changed: an arrangement (model/layout.ts, model/sections.ts, model/places.ts) shown on the
// mockup, and put in the draft as one step of undo. Every edit that moves tiles ends here: a drop, a click in the library,
// a section, a page's console or widget column. Plain functions over the stores.
import { t } from "../i18n";
import { pageTarget } from "../model/layout";
import { suggestedPageTitle } from "../model/page-naming";
import * as pages from "../model/pages";
import type { SectionEdit } from "../model/sections";
import { useDocumentStore } from "../stores/document";
import { useDragStore } from "../stores/drag";
import { useInventoryStore } from "../stores/inventory";
import { useUiStore } from "../stores/ui";
import type { Layout, SectionBlock, Tile } from "../types";

type Entry = { tile: Tile; slot: number };
/** An edit that can be made: not one its page or its place refused. */
export type Arranged = Exclude<SectionEdit, { refused: string }>;

/** The tiles at these slots, and with `blocks` the sections and places of every page; a new tile joins the draft. True when
 * anything changed. `field`: typing in one field is one step of undo (app 0.4.2), as with editDocument. */
export function commitArrangement(entries: Entry[], { blocks, field }: { blocks?: SectionBlock[]; field?: string } = {}) {
  const doc = useDocumentStore();
  if (!doc.document || !doc.draftGrid) return false;
  try {
    // Adding a numbered destination from the library explicitly creates that page, in the same undo operation as its
    // navigation tile.
    const draft = pages.clone(doc.document);
    const count = Math.max(draft.pages.length, ...entries.filter(({ tile }) => !tile.id).map(({ tile }) => pageTarget(tile.entity)));
    if (count > doc.editorLayout.grid.pages) throw new Error(t("addon.errors.pages.pages_full"));
    while (draft.pages.length < count) draft.pages.push(pages.emptyPage(draft.pages.at(-1)!.topbar));
    const arranged = pages.arrangeTiles(draft, doc.draftGrid, entries, blocks);
    const existing = new Set(doc.document.pages.map((page) => page.id));
    for (const page of arranged.pages) if (!existing.has(page.id)) {
      const title = suggestedPageTitle(page, useInventoryStore().inventory.entities);
      page.topbar.title = title ? { source: "text", text: title } : { source: "screen" };
    }
    return doc.applyEdit(arranged, field);
  }
  catch (error: any) { useUiStore().toast(error.message); return false; }
}
/** The tiles of a changed copy of the layout, each at the slot it has there. */
export const commitLayout = (layout: Layout, field?: string) => commitArrangement(layout.tiles.map((tile) => ({ tile, slot: tile.slot })), { field });

/** What an edit would give, drawn on the mockup until it is applied or left (the drag store's preview); a drag keeps its own. */
export function showEdit(edit: SectionEdit | null) {
  const dragging = useDragStore();
  if (dragging.active) return;
  const shown = edit && !("refused" in edit) ? edit : null;
  dragging.preview = shown?.entries ?? null;
  dragging.previewBlocks = shown?.blocks ?? null;
}
/** An edit put in the draft; a refused one is said, and changes nothing. */
export function applyEdit(edit: SectionEdit, then?: (done: Arranged) => void) {
  showEdit(null);
  if ("refused" in edit) { useUiStore().toast(t(edit.refused)); return false; }
  const done = commitArrangement(edit.entries, { blocks: edit.blocks });
  if (done) then?.(edit);
  return done;
}
