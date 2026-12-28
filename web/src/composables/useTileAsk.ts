// The question for a tile's card on the open screen (model/faces.ts faceOf), from the stores that answer its parts: the
// cells it covers, the draft's sections and keys, and what draws a plugin's tile. One place, so a card, a choice drawn
// ahead and the firmware's own layout ask the very same question and share one picture.
import type { Own } from "../model/face-layout";
import { faceOf } from "../model/faces";
import { dimensions, sizeOf } from "../model/layout";
import { useDocumentStore } from "../stores/document";
import { useFacesStore, type FaceAsk } from "../stores/faces";
import { usePluginCodeStore } from "../stores/plugin-code";
import { useScreenStore } from "../stores/screen";
import type { SectionBlock, Tile } from "../types";

export function useTileAsk() {
  const doc = useDocumentStore(), code = usePluginCodeStore(), scr = useScreenStore();
  /** `placed`: a card at its place on a page, not one shown by itself (the library, the drawer's head). */
  // `block`: the place of a page it is offered for, whose card it is drawn as (editor/library-tiles.ts).
  return (tile: Tile, placed: boolean, block?: SectionBlock): FaceAsk | null => {
    const { grid } = doc.editorLayout, { columns, rows } = dimensions(sizeOf(tile), grid);
    const ask = faceOf(tile, columns, rows, doc.layout, code.drawnBy(scr.currentScreen, tile.entity), placed ? grid.slots : 0);
    return ask && block ? { ...ask, within: { page: block.id, at: block.row * grid.columns + block.column, sections: [block], alone: true } } : ask;
  };
}
/** The draft's own cards, each with the key of its picture: what a layout of the draft is drawn for. A tile asked for
 * otherwise than the draft has it (a template still to be written) is drawn by itself. */
export function useOwnCards(): () => Own[] {
  const doc = useDocumentStore(), faces = useFacesStore(), askOf = useTileAsk();
  return () => (doc.layout?.tiles ?? []).filter((tile) => tile.in === undefined).flatMap((tile) => {
    const ask = askOf(tile, true);
    return ask && ask.tile === tile ? [{ key: faces.keyOf(ask), tile, keys: ask.keys ?? [] }] : [];
  });
}
