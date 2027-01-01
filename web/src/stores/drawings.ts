// The plugins whose tiles the editor cannot draw yet, and drawing them on the add-on's machine (docs/EMULATOR_ARCHITECTURE.md,
// "Drawing a plugin on this machine"). What the add-on says of each is asked once a tile without a picture shows
// (`ask`), and again when what the screen runs changed or a drawing ended; a drawing on its way is a build of the line
// (stores/builds.ts), so where it stands is as live as any build. One that came gives every preview its code
// (stores/plugin-code.ts drawnNow).
import { defineStore } from "pinia";
import { ref, shallowReactive, watch } from "vue";
import { getJson, send } from "../api";
import { t } from "../i18n";
import { waitsFor, type Undrawn } from "../model/drawing";
import type { LineBuild, Screen } from "../types";
import { PREVIEW_NUMBER } from "../wasm/plugin-abi";
import { useBuildsStore } from "./builds";
import { useInventoryStore } from "./inventory";
import { usePluginCodeStore } from "./plugin-code";
import { useUiStore } from "./ui";

export const useDrawingsStore = defineStore("drawings", () => {
  const builds = useBuildsStore(), code = usePluginCodeStore(), inv = useInventoryStore(), ui = useUiStore();
  const said = shallowReactive(new Map<string, Record<string, Undrawn>>());   // by screen, then plugin
  const asked = new Map<string, string>();                                    // what each screen ran when it was asked
  const asking = ref<string[]>([]);                                           // the keys a click is on its way for

  async function load(screen: Screen) {
    const runs = code.runsOn(screen);
    asked.set(screen.id, runs);
    try {
      said.set(screen.id, await getJson(`plugins/drawings?abi=${PREVIEW_NUMBER}&screen=${encodeURIComponent(screen.id)}`));
    } catch { if (asked.get(screen.id) === runs) asked.delete(screen.id); }
  }
  /** A tile without a picture stands on the page: what the add-on says of its plugin, asked once for the screen. */
  function ask(screen: Screen | null | undefined) {
    if (screen && code.runsOn(screen) && asked.get(screen.id) !== code.runsOn(screen)) void load(screen);
  }
  const of = (screen: Screen | null | undefined, plugin: string | null) => (screen && plugin && said.get(screen.id)?.[plugin]) || null;
  const buildOf = (undrawn: Undrawn | null) => (undrawn && builds.drawings.find((build) => build.draws?.key === undrawn.key)) || null;
  /** What a waiting drawing waits for, by the name the screen has in the sidebar. */
  const first = (build: LineBuild) => waitsFor(build, (file) =>
    inv.inventory.screens.find((screen) => inv.inventory.builds?.[screen.id]?.file === file)?.name ?? file.replace(/\.ya?ml$/, ""));

  async function draw(screen: Screen, plugin: string) {
    const key = of(screen, plugin)?.key;
    if (!key || asking.value.includes(key)) return;
    asking.value = [...asking.value, key];
    try {
      const { build } = await send<{ build: LineBuild | null }>(`plugins/${encodeURIComponent(plugin)}/draw`, "POST", { screen: screen.id, abi: PREVIEW_NUMBER });
      await inv.refresh(false).catch(() => null);
      if (!build) code.drawnNow(screen);   // drawn meanwhile, from another page
    } catch (e: any) { ui.toast(e.message); } finally { asking.value = asking.value.filter((other) => other !== key); }
  }

  // A drawing that ended while this page saw it: the tiles take it, or it says so wherever the person is by now.
  const seen = new Set<number>();
  watch(() => builds.line, (line) => {
    for (const build of line) {
      if (build.by !== "drawing") continue;
      if (!builds.lineEnded(build)) { seen.add(build.id); continue; }
      if (!seen.delete(build.id)) continue;
      for (const screen of inv.inventory.screens) {
        if (!Object.values(said.get(screen.id) || {}).some((undrawn) => undrawn.key === build.draws?.key)) continue;
        if (build.state === "success") code.drawnNow(screen); else void load(screen);
      }
      const name = build.draws?.name || "";
      if (build.state === "success") ui.toast(t("editor.drawing.ready", { name }));
      else if (build.state === "failed") ui.toast(build.reason || t("editor.drawing.failed"));
    }
  }, { immediate: true });

  return { ask, of, buildOf, first, draw, asking };
});
