// A choice shown on its tile before it is picked: the one road for whoever offers choices of a tile (a list, a row of
// looks, the icons, a tip beside a tile that grew, a plugin's options). It says how the tile would be with the choice
// (editor/tiles.ts withOption and withOptions: the very tile a click makes), the pages and the drawer's head draw that tile
// (stores/inspector.ts previewed), and the firmware behind the editor draws its card.
//
//   const look = useTilePreview(() => props.tile);
//   look.show(withOption(tile, "icon", "lamp"));   // the pointer rests on it; null takes it back
//   look.offer(() => keys.map((key) => withOption(tile, "meter", key)));
//
// `offer` names the choices in sight, so the firmware draws them ahead and the pointer finds each one ready
// (stores/faces.ts, the rank "ahead"). For a handful of choices: of a list of hundreds (the icons) the part that is near.
import { onScopeDispose, watch } from "vue";
import type { Tile } from "../types";
import { useFacesStore } from "../stores/faces";
import { useInspectorStore } from "../stores/inspector";
import { useTileAsk } from "./useTileAsk";

const MOST = 40;

export function useTilePreview(tile: () => Tile | null | undefined) {
  const insp = useInspectorStore(), faces = useFacesStore(), askOf = useTileAsk();
  // What this one showed, so it never takes back what another offers.
  let mine: unknown = null;
  function show(next: Tile | null) {
    const id = tile()?.id;
    if (next && id) { insp.optionPreview = { tileId: id, tile: next }; mine = insp.optionPreview; return; }
    if (mine && insp.optionPreview === mine) insp.optionPreview = null;
    mine = null;
  }
  let held: (() => void)[] = [];
  const letGo = () => { for (const release of held) release(); held = []; };
  function offer(choices: () => readonly Tile[]) {
    watch(() => (tile()?.id ? choices().slice(0, MOST) : []).flatMap((choice) => [askOf(choice, true), askOf(choice, false)]).filter((ask) => ask !== null), (asks) => {
      const before = held;
      held = asks.map((ask) => faces.ask(ask, true).release);
      for (const release of before) release();
    }, { immediate: true });
  }
  onScopeDispose(() => { show(null); letGo(); });
  return { show, offer };
}
