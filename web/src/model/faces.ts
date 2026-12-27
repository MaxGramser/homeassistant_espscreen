// What the editor asks the firmware to draw for a tile (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards").
// Every card the editor shows is the card the screen's own firmware draws, cut from the editor's firmware preview
// (stores/faces.ts, components/GlassFaces.vue): one drawing of every card, the screen's, in the editor and on the glass.
// This file is the one place that says what such a question holds; components/TileFace.vue asks it.
import { t } from "../i18n";
import { isPluginTile } from "./plugins";
import rules from "./page-rules.json";
import { keysOf } from "./layout";
import { ringOf } from "./places";
import type { FaceAsk } from "../stores/faces";
import type { Layout, Tile } from "../types";
import { FIRMWARE_MARK } from "../wasm/load";

/** How many keys a tile can hold under it (a bedside clock's), 0 for any other tile (page-rules.json). */
export const keyRoom = (entity: string): number => (rules.keyHolders as Record<string, number>)[entity] || 0;

const TEMPLATE_TILE = "screen.text";
const firstTemplate = () => `# ${t("editor.tile.text.examples.now")}\n{{ now().strftime('%H:%M') }}`;

/** Whether a card is drawn with its page alone: an instrument of a console is as wide as the others on it leave it, so it
 * has no drawing apart from the draft. */
export const withPageOnly = (ask: Pick<FaceAsk, "within">) => Boolean(ask.within?.ring);
/** The question for a tile's card at its cells, or null for a plugin's tile whose code the preview does not have.
 * `pluginBy`: what draws a plugin's tile, the plugin's own code in the preview (stores/plugin-code.ts drawnBy). A plugin
 * without it (one that brings hardware or makes entities of its own runs on a screen only) has no card here: the
 * firmware alone would draw it as missing, which on the screen it is not. A plugin's tile on no page shows the plugin's
 * own example; any other tile shows what it reads now.
 * `cells`: the cells of a page where the card stands on one, so a page with sections is drawn as it is laid out; 0 for
 * a card shown by itself (the library, the inspector's head). */
export function faceOf(tile: Tile, columns: number, rows: number, layout: Layout | null | undefined, pluginBy: string | null, cells = 0): FaceAsk | null {
  const plugin = isPluginTile(tile.entity);
  if (plugin && !pluginBy) return null;
  // A template tile without a template yet has nothing to draw, on the screen neither: it shows a first one, the time.
  if (tile.entity === TEMPLATE_TILE && !String(tile.options?.template ?? "").trim()) tile = { ...tile, options: { ...tile.options, template: firstTemplate() } };
  const page = cells && tile.id && tile.slot >= 0 ? Math.floor(tile.slot / cells) : -1;
  const sections = (layout?.sections ?? []).filter((block) => block.page === page);
  const ring = sections.length ? ringOf(layout!, tile, cells) : null;
  const keys = keyRoom(tile.entity) ? keysOf(layout, tile).map((key) => ({ ...key })) : [];
  return { tile, columns, rows, example: plugin && !tile.id, by: pluginBy && plugin ? pluginBy : `firmware:${FIRMWARE_MARK}`,
    ...(keys.length ? { keys } : {}), ...(sections.length ? { within: { page: sections[0]!.id, at: tile.slot % cells, sections, ...(ring ? { ring } : {}) } } : {}) };
}
