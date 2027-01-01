// The plugins' own code for the firmware preview (docs/EMULATOR_ARCHITECTURE.md, "Plugins"): for each screen, the
// modules of the plugins it runs that the add-on has for this preview (api/plugins/modules), fetched once and shared by
// every preview of that screen on the page. A plugin without a module is no error: the preview draws its tile as a
// screen without that plugin does, and the page's own mockup keeps its placeholder.
import { defineStore } from "pinia";
import { shallowReactive } from "vue";
import { api, getJson } from "../api";
import { nodeOf, pluginOfTile } from "../model/plugins";
import { answered } from "../model/within";
import type { Screen } from "../types";
import type { PluginCode } from "../wasm/load";
import { PREVIEW_NUMBER } from "../wasm/plugin-abi";
import { usePluginsStore } from "./plugins";

// The app answers in a moment. What takes longer than this is not waited for: the pages are drawn without the plugins' code,
// whose tiles stand with their names, and once more with it when it comes after all.
const PATIENCE = 15000;

export const usePluginCodeStore = defineStore("plugin-code", () => {
  const plugins = usePluginsStore();
  const kept = new Map<string, Promise<PluginCode[]>>();
  const bytes = new Map<string, Promise<Uint8Array | null>>();
  // Per screen, the plugins whose code the preview has, each with its version: known once the add-on has answered.
  const coded = shallowReactive(new Map<string, Map<string, string>>());

  // What the screen runs, as one word: another version of a plugin is other code. The add-on lists what is installed
  // under the key every part of the editor reads it by (model/plugins.ts nodeOf), never under a name of this file's own.
  const runs = (screen: Screen) => (plugins.installed[nodeOf(screen)] || [])
    .filter((item) => item.state !== "failed").map((item) => `${item.id}@${item.version}`).sort().join(",");
  // A preview screen runs no plugin, and nothing is asked while plugins are off or this editor's preview takes none.
  const takes = (screen: Screen | undefined | null): screen is Screen =>
    Boolean(screen && !screen.virtual && plugins.pluginsEnabled && PREVIEW_NUMBER);

  /** What a screen's preview is loaded with, as one word: "" for a screen that takes no plugin's code, and until the
   * add-on's plugins are in. Whoever keeps a preview running follows it (GlassFaces.vue), so a plugin that was added
   * or updated, or that is only now known, gives that preview its code. */
  const runsOn = (screen: Screen | undefined | null) => (takes(screen) ? runs(screen) + "+".repeat(late.get(screen.id) ?? 0) : "");
  // The screens whose code is no longer waited for, and how often it came after that: each time is other code to load.
  const overdue = new Set<string>(), late = shallowReactive(new Map<string, number>());

  async function read(screen: Screen): Promise<PluginCode[]> {
    const listed = await getJson<{ id: string; version: string; url: string }[]>(
      `plugins/modules?abi=${PREVIEW_NUMBER}&screen=${encodeURIComponent(screen.id)}`);
    const found = await Promise.all(listed.map(async (item) => {
      const url = item.url.replace(/^api\//, "");
      if (!bytes.has(url)) bytes.set(url, api(url).then(async (response) => new Uint8Array(await response.arrayBuffer())).catch(() => null));
      const body = await bytes.get(url)!;
      // Which drawing of that version it is, for a plugin that is being made or was drawn here: the address says so.
      const mark = new URLSearchParams(url.split("?")[1]).get("v") || item.version;
      return body ? { id: item.id, version: mark, bytes: body } : null;
    }));
    const have = found.filter((item) => item !== null);
    coded.set(screen.id, new Map(have.map((item) => [item.id, item.version])));
    return have.map(({ id, bytes: body }) => ({ id, bytes: body }));
  }

  // The modules for a screen's preview; none for a preview screen (it runs no plugin) or while plugins are off. What a
  // screen runs is known once the add-on's plugins are in, so a preview that starts with the page waits for them here
  // instead of starting without its plugins' code.
  async function codeFor(screen: Screen | undefined | null): Promise<PluginCode[]> {
    if (!takes(screen)) return [];
    const { id } = screen, whole = codeOf(screen);
    try { return await answered(overdue.has(id) ? 0 : PATIENCE, () => whole); } catch {
      if (!overdue.has(id)) {
        overdue.add(id);
        void whole.then((found) => { overdue.delete(id); if (found.length) late.set(id, (late.get(id) ?? 0) + 1); });
      }
      return [];
    }
  }
  async function codeOf(screen: Screen): Promise<PluginCode[]> {
    await plugins.loadPlugins();
    const what = runs(screen);
    if (!what) return [];
    const key = `${screen.id}|${what}`;
    if (!kept.has(key)) kept.set(key, read(screen).catch(() => { kept.delete(key); return []; }));
    return kept.get(key)!;
  }

  /** A plugin of this screen was drawn on the add-on's machine (stores/drawings.ts): its preview takes its code. */
  function drawnNow(screen: Screen) {
    for (const key of [...kept.keys()]) if (key.startsWith(`${screen.id}|`)) kept.delete(key);
    late.set(screen.id, (late.get(screen.id) ?? 0) + 1);
  }

  /** Whether the editor's firmware draws this tile's card, and with what: the one place that decides which tiles take
   * a firmware-drawn face (stores/faces.ts). Today a plugin's tile whose plugin has code in this screen's preview; the
   * answer names that code (the plugin, its version, the preview's own number), so a card drawn by another version is
   * another card. Null for a tile the editor draws itself, and until the add-on has said which plugins have code. */
  function drawnBy(screen: Screen | undefined | null, entity: string): string | null {
    const plugin = pluginOfTile(entity), version = plugin && screen ? coded.get(screen.id)?.get(plugin) : undefined;
    return version ? `${plugin}@${version}#${PREVIEW_NUMBER}` : null;
  }

  return { codeFor, drawnBy, drawnNow, runsOn };
});
