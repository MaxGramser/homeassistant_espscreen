// The right mouse button on the page (docs/PAGES.md, "Menus"): one menu for the whole page, with the items of what is
// under the pointer (PageContextItems.vue). A tile gets its own, the ones behind its inspector's ···, and is chosen first,
// as a file manager does: one of the tiles chosen together keeps them all and gets what goes for all of them. An empty cell
// offers to be filled, from the library or with what was copied; it shows as marked while its menu is open and is marked
// only by what is chosen there, since a marked cell opens the library's search (Library.vue), which would take the menu's
// focus. Anywhere else the page gets its own menu, its ···, and its settings open.
import { computed, ref, shallowRef } from "vue";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import type { Tile } from "../types";

export type MenuTarget = { kind: "tile"; tile: Tile; several: boolean } | { kind: "cell"; slot: number } | { kind: "section"; id: string } | { kind: "page" };

export function usePageMenu(pageId: () => string | undefined) {
  const doc = useDocumentStore(), insp = useInspectorStore();
  const open = ref(false), target = shallowRef<MenuTarget>({ kind: "page" });
  /** What the pointer is on, before the menu opens there. */
  function aim(event: MouseEvent) {
    const under = event.target as HTMLElement;
    const card = under.closest<HTMLElement>("[data-tile-id]:not(.placeholder)");
    const tile = card ? doc.layout?.tiles.find((item) => item.id === card.dataset.tileId) : undefined;
    const cell = under.closest<HTMLElement>(".cell[data-slot]"), section = under.closest<HTMLElement>("[data-section-id]")?.dataset.sectionId;
    target.value = tile ? { kind: "tile", tile, several: insp.isPicked(tile) && insp.chosenTiles.length > 1 }
      : cell ? { kind: "cell", slot: Number(cell.dataset.slot) } : section ? { kind: "section", id: section } : { kind: "page" };
  }
  function opened(on: boolean) {
    const aimed = target.value, page = pageId();
    if (!on || !page) return;
    if (aimed.kind === "tile" && !aimed.several && !doc.isSelected(aimed.tile)) insp.openTile(aimed.tile);
    else if (aimed.kind === "section") insp.openSection(aimed.id);
    else if (aimed.kind === "page") insp.openPage(page);
  }
  /** The cell whose menu is open, -1 without one. */
  const cell = computed(() => (open.value && target.value.kind === "cell" ? target.value.slot : -1));
  return { open, target, cell, aim, opened };
}
