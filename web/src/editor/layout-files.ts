// A layout taken along or brought in (app 0.2.73): copied from another screen, exported to a file and imported from one.
// Whatever comes in becomes the draft as one step of undo (editor/grid.ts takeLayout). Plain functions over the stores, as
// the draft's tiles are (editor/tiles.ts).
import { send } from "../api";
import { askConfirm } from "../composables/useConfirm";
import { t } from "../i18n";
import { label } from "../model/change-label";
import * as pages from "../model/pages";
import { slug } from "../model/slug";
import { useDocumentStore } from "../stores/document";
import { useInventoryStore } from "../stores/inventory";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import type { PageDocument } from "../types";
import { takeLayout } from "./grid";

const toast = (message: string) => useUiStore().toast(message);

export function copyLayoutFrom(id: string) {
  const other = useInventoryStore().inventory.screens.find((screen) => screen.id === id);
  if (other?.page_document?.format !== "pages-v2") { toast(t("editor.layout.copy_needs_migration")); return; }
  const copy = pages.clone(other.page_document);
  copy.layout.title = useDocumentStore().document?.title || copy.layout.title;
  // The lock is the other screen's, not its layout's: its pages come along open, and that is said.
  const open = other.lock?.code && copy.layout.pages.some((page) => other.lock!.pages.includes(page.id));
  takeLayout(copy, t(open ? "editor.pages.lock.copied_open" : "editor.layout.copied", { name: other.name }), label("layout_copied", { name: other.name }));
}

/** The draft as the file holds it; empty while no draft is open. */
export function layoutJson() {
  const doc = useDocumentStore();
  if (!doc.document || !doc.documentGrid) return "";
  return JSON.stringify({ esp_screens_layout: 2, sourceGrid: doc.documentGrid, layout: doc.document,
    editor: { positions: doc.workspacePositions() } }, null, 2);
}
/** The draft as a file, and on the clipboard. */
export function exportLayout() {
  const text = layoutJson();
  if (!text) return;
  const url = URL.createObjectURL(new Blob([text], { type: "application/json" }));
  const a = document.createElement("a");
  a.href = url;
  a.download = `${slug(useScreenStore().currentScreen?.name || "screen", { trim: false })}.layout.json`;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 5000);
  void useUiStore().copyText(text, undefined, "layout_json");
}

/** A file's text as the draft. The add-on reads it, so one of an older editor comes in as well; a file that does not say
 * its grid is taken for this screen's, which is asked first. An answer for a screen no longer open is dropped. */
export async function importLayout(text: string) {
  const doc = useDocumentStore(), scr = useScreenStore();
  let data: any;
  try { data = JSON.parse(text); } catch { toast(t("editor.layout.not_json")); return; }
  const screen = scr.selected, still = doc.stillSelected();
  if (!screen || !doc.documentGrid) return;
  const { columns, rows } = doc.documentGrid;
  if (data?.esp_screens_layout !== 2 && !(await askConfirm(t("addon.errors.pages.import_grid", { columns, rows }), { confirm: t("editor.confirm.import") }))) return;
  try {
    const path = scr.currentScreen?.virtual ? "firmware-preview/import" : `screens/${encodeURIComponent(screen)}/import`;
    const record = await send<PageDocument>(path, "POST", { document: data, sourceGrid: data?.sourceGrid || doc.documentGrid });
    if (scr.selected === screen && still()) takeLayout(record, t("editor.layout.imported"), label("layout_imported"));
  } catch (error: any) { toast(error.message); }
}
