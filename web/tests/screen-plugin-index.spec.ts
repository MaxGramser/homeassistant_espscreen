// A screen's Plugins tab has the Plugins page's own index under what the screen runs (PluginIndex.vue): the search, the
// tabs and the fold for what does not fit, all for that one screen.
import { flushPromises, mount } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { Installed, Plugin } from "../src/model/plugins";
import ScreenPluginsTab from "../src/components/ScreenPluginsTab.vue";
import { useInventoryStore } from "../src/stores/inventory";
import { usePluginsStore } from "../src/stores/plugins";
import { useScreenStore } from "../src/stores/screen";
import type { Screen } from "../src/types";

const plugin = (id: string, type: Plugin["type"], boards: Plugin["boards"] = "any"): Plugin => ({
  id, name: { en: id[0].toUpperCase() + id.slice(1) }, summary: { en: "" }, icon: "F00E7", maintainer: "x", tessera: true,
  version: "1.0.0", repo: "", license: "MIT", type, boards, requires: {}, flash_kb: 1,
  permissions: { home_assistant: [], network: [] }, readme: { en: "" }, languages: ["en"], attributes: [], source: "index",
});
const screen = (name: string) => ({ id: `text.${name}_tile_settings`, name, node: name, online: true, board: "guition",
  firmware: "0.52.0", pictures: true, layout: {}, update: { profile: `${name}.yaml` } }) as unknown as Screen;
const hall = screen("hall"), attic = screen("attic");

let plugins: ReturnType<typeof usePluginsStore>;
beforeEach(() => {
  plugins = usePluginsStore();
  vi.stubGlobal("fetch", vi.fn(async (url: string) => new Response(JSON.stringify(String(url).includes("plugins/plan") ? { error: null, add: [] }
    : { plugins: plugins.index, installed: plugins.installed, secrets: {}, building: {}, folders: { path: "", errors: {} } }),
  { status: 200, headers: { "Content-Type": "application/json" } })));
  // Two screens: on the Plugins page Add would have to ask which, here it is this one.
  useInventoryStore().inventory.screens = [hall, attic];
  useInventoryStore().inventory.builds = {};
  useScreenStore().selected = hall.id;
  plugins.loaded = true;
  plugins.index = [plugin("voice", "functions"), plugin("rain", "tiles"), plugin("clock", "screensavers"), plugin("relays", "hardware", ["other-board"])];
  plugins.installed = { [hall.id]: [{ id: "voice", version: "1.0.0", source: "index", state: "active" } as Installed] };
  plugins.tray.items = [];
});
afterEach(() => vi.unstubAllGlobals());

async function open() {
  const view = mount(ScreenPluginsTab);
  await flushPromises();
  const ids = (root: string) => view.findAll(`${root} .plugin-card`).map((card) => card.attributes("data-plugin")).sort();
  return { view, ids, search: (text: string) => view.get("#plugin-search").setValue(text) };
}

describe("the index on a screen's Plugins tab", () => {
  it("has what the screen does not run, narrowed by a tab or a search", async () => {
    const { view, ids, search } = await open();
    expect(ids("#screen-plugin-add")).toEqual(["clock", "rain"]);
    expect(view.findAll("#plugin-tabs [data-tab]").map((tab) => tab.attributes("data-tab"))).toEqual(["all", "tiles", "screensavers", "functions", "hardware"]);
    await view.get("#plugin-tabs [data-tab='tiles']").trigger("click");
    expect(ids("#screen-plugin-add")).toEqual(["rain"]);
    await view.get("#plugin-tabs [data-tab='all']").trigger("click");
    await search("clo");
    expect(ids("#screen-plugin-add")).toEqual(["clock"]);
    await search("nothing like it");
    expect(view.get("#screen-plugin-add .pick-none").text()).toContain("nothing like it");
  });

  it("finds a plugin the screen already runs, and one that does not fit it", async () => {
    const { view, ids, search } = await open();
    await search("voice");
    expect(ids("#screen-plugin-add")).toEqual(["voice"]);
    await search("relays");
    expect(ids("#plugin-misfits")).toEqual(["relays"]);
    expect(view.find("#screen-plugin-add .pick-none").exists()).toBe(false);
    await view.get(".plugin-misfits-head").trigger("click");
    expect(ids("#plugin-misfits")).toEqual([]);
  });

  it("searches every language a maker wrote, and puts a name that answers first", async () => {
    plugins.index[1] = { ...plugins.index[1], summary: { en: "Music in the hall", nl: "Muziek in de gang" }, likes: 9 };
    plugins.index[2] = { ...plugins.index[2], name: { en: "Muziek" } };
    const { view, search } = await open();
    await search("muziek");
    expect(view.findAll("#screen-plugin-add .plugin-card").map((card) => card.attributes("data-plugin"))).toEqual(["clock", "rain"]);
  });

  it("adds for this screen, and offers no Add on what it runs or what does not fit", async () => {
    const { view, search } = await open();
    await view.get("#screen-plugin-add [data-plugin='rain'] .plugin-get").trigger("click");
    expect(plugins.tray.items).toEqual([{ screen: hall.id, plugin: "rain" }]);
    expect(view.find("[data-plugin='voice'] .plugin-get").exists()).toBe(false);
    await search("relays");
    expect(view.find("[data-plugin='relays'] .plugin-get").exists()).toBe(false);
  });
});
