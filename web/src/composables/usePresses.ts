// The presses of a tile, for the inspector (docs/BUTTON.md): a button's and, in the same option, the tap and the hold
// someone chose for any other tile. The pages a press goes to, and storing one with the rest of the option kept, in the
// form the add-on keeps (button.validate, button.validate_tile).
import { computed } from "vue";
import { t } from "../i18n";
import { cleanPresses } from "../model/button";
import type { ButtonOptions, ButtonPress, Tile } from "../types";
import { setTileOption } from "../editor/tiles";
import { useDocumentStore } from "../stores/document";

export type Which = "tap" | "hold";

export function usePresses(tile: () => Tile) {
  const doc = useDocumentStore();
  /** Every page of this screen, by its title or its number. */
  const pages = computed(() => (doc.document?.pages ?? []).map((page, i) => [page.id,
    page.topbar.title.source === "text" && page.topbar.title.text ? `${t("editor.tile.button.page_n", { n: i + 1 })} · ${page.topbar.title.text}` : t("editor.tile.button.page_n", { n: i + 1 })] as [string, string]));
  const store = (next: ButtonOptions) => setTileOption(tile(), "button", cleanPresses(tile().entity, next));
  /** One press set, or taken away with `undefined`. */
  function setPress(which: Which, press: ButtonPress | undefined) { store({ ...tile().options?.button, [which]: press }); }
  return { pages, store, setPress };
}
