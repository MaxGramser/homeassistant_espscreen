// What the editor asks the firmware to draw for a tile (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards").
// Every card the editor shows is the card the screen's own firmware draws, cut from the editor's firmware preview
// (stores/faces.ts, components/GlassFaces.vue): one drawing of every card, the screen's, in the editor and on the glass.
// This file is the one place that says what such a question holds; components/TileFace.vue asks it.
import { isPluginTile } from "./plugins";
import rules from "./page-rules.json";
import { keysOf } from "./layout";
import { arrangeTiles, emptyLayout, emptyPage } from "./pages";
import type { FaceAsk } from "../stores/faces";
import type { Layout, PageGrid, PageLayout, Tile } from "../types";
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

/** A tile as the hidden firmware is handed it. That firmware's pages are its own, so a button that goes to a page of the
 * draft would name one it does not have, and nobody presses a key there: its press goes home, which draws the same. */
function drawable(tile: Tile): Tile {
  const button = tile.options?.button;
  if (!button) return tile;
  const { hold: _hold, ...look } = button;
  return { ...tile, options: { ...tile.options, button: { ...look, tap: { local: "home" } } } };
}

/** The layout the hidden firmware draws the asked faces from (components/GlassFaces.vue): each tile at the place it was
 * given, a bedside clock's keys under it. A key names its clock by the clock's entity, and stands at its place. A tile
 * the pages refuse is left out and its card waits with its name; the others are drawn all the same. */
export function facesLayout(title: string, grid: PageGrid, asked: { tile: Tile; slot: number; keys: Tile[] }[]): PageLayout {
  // As many pages as a tile that goes to one counts (an older screen's Go to page tile names its page by number).
  const most = Math.max(1, ...asked.flatMap(({ tile, keys }) => [tile, ...keys]).map((tile) => Number(/^screen\.page_([1-9][0-9]?)$/.exec(tile.entity)?.[1] ?? 1)));
  const draw = (items: typeof asked) => {
    const layout = emptyLayout(title);
    while (layout.pages.length < most) layout.pages.push(emptyPage());
    return arrangeTiles(layout, grid, items.flatMap(({ tile, slot, keys }) => [{ tile: { ...drawable(tile), id: undefined, slot }, slot },
      ...keys.map((key) => ({ tile: { ...drawable(key), id: undefined, in: tile.entity }, slot }))]));
  };
  try { return draw(asked); } catch {
    return draw(asked.filter((item) => { try { draw([item]); return true; } catch { return false; } }));
  }
}
