// Where what is carried over the mockup lands, and what letting it go there does to the draft (drag/index.ts follows the
// pointer). A tile goes by the rules of what is under it: a page's console or widget column (editor/places.ts), a section
// (model/sections.ts), or the page's own cells (model/layout.ts arrange). The mockup shows the landing as it is asked, and
// the drop puts exactly that in the draft. Plain functions over the stores, as the draft's tiles are (editor/tiles.ts).
import { t } from "../i18n";
import { sizeOf } from "../model/layout";
import { placeAt } from "../model/places";
import { blockOf, insertIntoSection, movedSection, type SectionEdit } from "../model/sections";
import { useDocumentStore } from "../stores/document";
import type { KeyPlace, Landing } from "../stores/drag";
import { useEntitiesStore } from "../stores/entities";
import { useUiStore } from "../stores/ui";
import type { Tile } from "../types";
import { commitArrangement } from "./arrange";
import { homeless, landing, placeOfTile } from "./places";
import { confirmMemory, keyToCell, offerLook, placeKey, tileIds } from "./tiles";

/** Nothing shown: off the mockup, or on a key place, which says so itself. */
export const NOWHERE: Landing = { preview: null, blocks: null, refused: null, reason: "" };
const landingOf = (edit: SectionEdit | null, page: number): Landing => (!edit ? { ...NOWHERE, refused: page }
  : "refused" in edit ? { ...NOWHERE, refused: page, reason: edit.refused.startsWith("editor.places.") ? edit.refused : "" }
    : { ...NOWHERE, preview: edit.entries, blocks: edit.blocks });

/** Where the pointer aims: the cell under it (`pointed`) and the one the tile's first cell would take (`slot`), -1 off the
 * mockup; `after`: on the right half of the card there; `section`: the section carried, its tiles with it. */
type Aim = { pointed: number; slot: number; after: boolean; section: string | null };
export function dropAt(moving: Tile, { pointed, slot, after, section }: Aim): Landing {
  const doc = useDocumentStore(), layout = doc.layout, grid = doc.draftGrid, { arrange, pageOf } = doc.editorLayout;
  // A key leaves its clock for an empty cell only: the drop shows nothing moving aside.
  if (!layout || !grid || moving.in !== undefined) return NOWHERE;
  if (section) {
    if (slot < 0) return NOWHERE;
    // The page without the section's own tiles makes room for its block, and its tiles go along.
    const own = new Set(layout.tiles.filter((tile) => blockOf(layout, tile, grid)?.id === section));
    const arranged = arrange(layout.tiles.filter((tile) => !own.has(tile)), moving, slot);
    return { ...landingOf(arranged && movedSection(layout, grid, section, arranged), pageOf(slot)), reason: "" };
  }
  // A page's console or widget column goes by the cell under the pointer itself, whatever the tile's size, and so does a
  // tile that comes out of one or belongs in one alone.
  if (pointed >= 0 && (placeAt(layout.sections, pointed, grid) || homeless(moving.entity) || placeOfTile(moving)))
    return landingOf(landing(moving, pointed, slot, after), pageOf(pointed));
  if (slot < 0) return NOWHERE;
  const inSection = intoSection(moving, slot);
  if (inSection) return landingOf(inSection, pageOf(slot));
  // A page the tile can't land on says so as a whole, instead of showing nothing: a page-filling tile over a page that has
  // tiles, a large one where the tiles around it have nowhere to go.
  const preview = arrange(layout.tiles, moving, slot);
  return { ...NOWHERE, preview, refused: preview ? null : pageOf(slot) };
}
/** Into a section (docs/PAGES.md "Sections"), as an app goes into a folder: on a tile of the block, or where the block is
 * full, the tile takes that place in the section's reading order, the tiles after it move on and the section grows by rows
 * when it must. Null on the block's free cells, where it lands as on the page's own, and outside any section. */
function intoSection(moving: Tile, slot: number): SectionEdit | null {
  const doc = useDocumentStore(), layout = doc.layout!, { arrange, cellsOf, regionOf, startOf } = doc.editorLayout;
  const size = sizeOf(moving), start = startOf(slot, size), region = regionOf(start, size);
  if (!region || !layout.sections?.some((block) => block.id === region)) return null;
  const others = layout.tiles.filter((tile) => tile !== moving && !(moving.id && tile.id === moving.id) && tile.slot >= 0);
  const taken = new Set(others.flatMap((tile) => cellsOf(tile.slot, sizeOf(tile))));
  if (cellsOf(start, size).every((cell) => !taken.has(cell)) && arrange(layout.tiles, moving, slot)) return null;
  return insertIntoSection(layout, doc.draftGrid!, moving, region, start);
}

// ---- Let go ----
/** A section lands where the page showed it, its tiles with it; one let go where it fits nowhere stays where it was. */
export function dropSection({ preview, blocks, refused }: Landing) {
  if (preview && blocks) commitArrangement(preview, { blocks });
  else if (refused !== null) useUiStore().toast(t("editor.sections.no_room_page", { page: refused + 1 }));
}
/** A tile let go: under a bedside clock (`key`), off its clock to an empty cell, or into the place the drag showed.
 * `fresh`: from the library, not moved on the grid; past the screen's memory it asks first, as a click there does. */
export async function dropTile(moving: Tile, { key, slot, fresh, ...shown }: Landing & { key: KeyPlace | null; slot: number; fresh: boolean }) {
  if (fresh && (key || shown.preview)) {
    const allowed = confirmMemory(moving.entity);
    if (allowed !== true && !(await allowed)) return;
  }
  const before = tileIds();
  if (key) { if (!ontoKey(moving, key)) return; }
  else if (moving.in !== undefined) { if (slot < 0 || !keyToCell(moving, slot)) return; }
  else if (!shown.preview) return sayRefused(shown);
  else if (!commitArrangement(shown.preview, { blocks: shown.blocks ?? undefined })) return;
  useEntitiesStore().loadCapabilities([moving.entity]);
  // A sensor that came as a meter offers its other looks (LookTip).
  if (!moving.id && !key) offerLook(moving.entity, before);
}
function ontoKey(moving: Tile, { holder, key }: KeyPlace) {
  const clock = useDocumentStore().layout?.tiles.find((tile) => tile.id === holder);
  return Boolean(clock && moving.entity !== clock.entity && placeKey(moving, clock, key));
}
function sayRefused({ refused, reason }: Landing) {
  if (refused === null) return;
  const ui = useUiStore();
  ui.toast(reason ? t(reason) : t("editor.layout.no_room", { page: refused + 1 }));
  // What does not belong in a place: the library shows what does.
  if (reason === "editor.places.not_in_console") ui.place = "console";
  else if (reason === "editor.places.not_in_widgets") ui.place = "widgets";
}
