// What the editor asks the firmware to draw for a tile (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards").
// Every card the editor shows is the card the screen's own firmware draws, cut from the editor's firmware preview
// (stores/faces.ts, components/GlassFaces.vue): one drawing of every card, the screen's, in the editor and on the glass.
// This file is the one place that says what such a question holds; components/TileFace.vue asks it.
import { isPluginTile } from "./plugins";
import rules from "./page-rules.json";
import { keysOf } from "./layout";
import type { FaceAsk } from "../stores/faces";
import type { Layout, Tile } from "../types";
import { FIRMWARE_MARK } from "../wasm/load";

/** How many keys a tile can hold under it (a bedside clock's), 0 for any other tile (page-rules.json). */
export const keyRoom = (entity: string): number => (rules.keyHolders as Record<string, number>)[entity] || 0;

/** The question for a tile's card at its cells. `pluginBy`: what draws a plugin's tile, the plugin's own code in the
 * preview (stores/plugin-code.ts drawnBy), or null where the preview has none and draws the card of a screen without
 * that plugin. A plugin's tile on no page shows the plugin's own example; any other tile shows what it reads now. */
export function faceOf(tile: Tile, columns: number, rows: number, layout: Layout | null | undefined, pluginBy: string | null): FaceAsk {
  const plugin = isPluginTile(tile.entity);
  const keys = keyRoom(tile.entity) ? keysOf(layout, tile).map((key) => ({ ...key })) : [];
  return { tile, columns, rows, example: plugin && !tile.id, by: plugin && pluginBy ? pluginBy : `firmware:${FIRMWARE_MARK}`,
    ...(keys.length ? { keys } : {}) };
}
