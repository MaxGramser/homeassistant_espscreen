// A screen takes as many plugins as fit and one theme: another theme replaces the one it has or was about to get, and
// taking it back leaves the screen as it was (docs/PLUGINS.md, "A theme").
import { flushPromises, mount } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { Installed, Plugin } from "../src/model/plugins";
import { usePluginsStore } from "../src/stores/plugins";
import PluginDetail from "../src/components/PluginDetail.vue";
import ScreenPluginsTab from "../src/components/ScreenPluginsTab.vue";
import type { Screen } from "../src/types";
import { useScreenStore } from "../src/stores/screen";
import { useInventoryStore } from "../src/stores/inventory";

const plugin = (id: string, type: Plugin["type"]): Plugin => ({
  id, name: { en: id }, summary: { en: "" }, icon: "F00E7", maintainer: "x", tessera: true, version: "1.0.0", repo: "", license: "MIT", type,
  boards: "any", requires: {}, flash_kb: 1, permissions: { home_assistant: [], network: [] }, readme: { en: "" }, languages: ["en"], attributes: [], source: "index",
});
const hall = { id: "text.hall_tile_settings", name: "Hall", node: "hall", online: true, board: "guition", firmware: "0.52.0",
  pictures: true, layout: {}, update: { profile: "hall.yaml" } } as unknown as Screen;
const installed = (id: string): Installed => ({ id, version: "1.0.0", source: "index", state: "active" });

let plugins: ReturnType<typeof usePluginsStore>;
const byId = (id: string) => plugins.index.find((p) => p.id === id)!;
const tray = () => plugins.tray.items.map((item) => `${item.remove ? "-" : "+"}${item.plugin}`);
beforeEach(() => {
  plugins = usePluginsStore();
  vi.stubGlobal("fetch", vi.fn(async (url: string) => new Response(JSON.stringify(String(url).includes("plugins/plan") ? { error: null, add: [] }
    : { plugins: plugins.index, installed: plugins.installed, secrets: {}, building: {}, folders: { path: "", errors: {} } }), { status: 200, headers: { "Content-Type": "application/json" } })));
  useInventoryStore().inventory.screens = [hall];
  useInventoryStore().inventory.builds = {};
  useScreenStore().selected = hall.id;
  plugins.loaded = true;
  plugins.index = [plugin("bus", "tiles"), plugin("waste", "tiles"), plugin("tap", "functions"), plugin("synth", "themes"), plugin("paper", "themes"), plugin("neon", "themes")];
  plugins.installed = {};
  plugins.tray.items = [];
});
afterEach(() => vi.unstubAllGlobals());

describe("one theme on a screen", () => {
  it("takes the place of another that was set aside, beside as many other plugins as wanted", () => {
    for (const id of ["bus", "waste", "tap", "synth", "paper"]) plugins.setAside(hall, byId(id));
    expect(tray()).toEqual(["+bus", "+waste", "+tap", "+paper"]);
  });

  it("replaces the one the screen wears, and taking it back keeps that one", () => {
    plugins.installed = { [hall.id]: [installed("synth"), installed("bus")] };
    plugins.toggleSetAside(hall, byId("paper"));
    expect(tray()).toEqual(["-synth", "+paper"]);
    plugins.toggleSetAside(hall, byId("neon"));
    expect(tray()).toEqual(["-synth", "+neon"]);
    plugins.toggleSetAside(hall, byId("neon"));
    expect(tray()).toEqual([]);
  });

  it("stands apart on the screen's Plugins tab, which says so", async () => {
    plugins.installed = { [hall.id]: [installed("synth"), installed("bus")] };
    const view = mount(ScreenPluginsTab);
    await flushPromises();
    const themes = view.get("#screen-themes");
    expect(themes.text()).toContain("A screen has one theme");
    expect(themes.findAll(".plugin-card").map((card) => card.attributes("data-plugin"))).toEqual(["synth", "paper", "neon"]);
    expect(view.findAll("[data-plugin='synth']").length).toBe(1);
    await themes.get("[data-plugin='paper'] .plugin-get").trigger("click");
    expect(tray()).toEqual(["-synth", "+paper"]);
  });

  it("says of a theme whether it brings code", async () => {
    const said = async (changes: Partial<Plugin>) => {
      const view = mount(PluginDetail, { props: { plugin: { ...plugin("paper", "themes"), ...changes } } });
      await flushPromises();
      const line = view.find("#plugin-theme-code");
      return line.exists() ? line.text() : null;
    };
    expect(await said({})).toContain("brings no code");
    expect(await said({ draws: true })).toContain("runs on the screen");
    expect(await said({ type: "tiles" })).toBeNull();
  });
});
