// The question for a tile's card on the open screen (model/faces.ts faceOf), from the stores that answer its parts: the
// cells it covers, the draft's sections and keys, and what draws a plugin's tile. One place, so a card, a choice drawn
// ahead and the firmware's own layout ask the very same question and share one picture.
import { faceOf } from "../model/faces";
import { dimensions, sizeOf } from "../model/layout";
import { useDocumentStore } from "../stores/document";
import type { FaceAsk } from "../stores/faces";
import { usePluginCodeStore } from "../stores/plugin-code";
import { useScreenStore } from "../stores/screen";
import type { Tile } from "../types";

export function useTileAsk() {
  const doc = useDocumentStore(), code = usePluginCodeStore(), scr = useScreenStore();
  /** `placed`: a card at its place on a page, not one shown by itself (the library, the drawer's head). */
  return (tile: Tile, placed: boolean): FaceAsk | null => {
    const { grid } = doc.editorLayout, { columns, rows } = dimensions(sizeOf(tile), grid);
    return faceOf(tile, columns, rows, doc.layout, code.drawnBy(scr.currentScreen, tile.entity), placed ? grid.slots : 0);
  };
}
