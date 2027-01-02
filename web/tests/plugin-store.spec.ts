// The store itself (PluginIndex.vue and what stands around it): a search in everyday words of any language, the shelves
// while someone looks around, why a plugin suits this home, the room a screen has, and rights in plain words.
import { flushPromises, mount } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { nextTick } from "vue";
import PluginCard from "../src/components/PluginCard.vue";
import PluginDetail from "../src/components/PluginDetail.vue";
import PluginWindow from "../src/components/plugins/PluginWindow.vue";
import ScreenPluginsTab from "../src/components/ScreenPluginsTab.vue";
import { t } from "../src/i18n";
import { rights, roomOn, suited } from "../src/model/plugin-store";
import { meansAlso, says } from "../src/model/plugin-words";
import type { Installed, Plugin } from "../src/model/plugins";
import { useInventoryStore } from "../src/stores/inventory";
import { usePluginsStore } from "../src/stores/plugins";
import { useScreenStore } from "../src/stores/screen";
import type { Screen } from "../src/types";

const plugin = (id: string, more: Partial<Plugin> = {}): Plugin => ({
  id, name: { en: id[0].toUpperCase() + id.slice(1) }, summary: { en: "" }, icon: "F00E7", maintainer: "x", tessera: true,
  version: "1.0.0", repo: "", license: "MIT", type: "tiles", boards: "any", requires: {}, flash_kb: 1,
  permissions: { home_assistant: [], network: [] }, readme: { en: "" }, languages: ["en"], attributes: [], source: "index", ...more,
});
const hall = { id: "text.hall_tile_settings", name: "Hall", node: "hall", online: true, board: "guition", firmware: "0.52.0",
  pictures: true, layout: {}, update: { profile: "hall.yaml" } } as unknown as Screen;
const cyd = { ...hall, board: "cyd", firmware_image: { size: 1_900_000, slot: 2_031_616 } } as unknown as Screen;

let plugins: ReturnType<typeof usePluginsStore>;
beforeEach(() => {
  plugins = usePluginsStore();
  vi.stubGlobal("fetch", vi.fn(async (url: string) => new Response(JSON.stringify(String(url).includes("plugins/plan") ? { error: null, add: [] }
    : { plugins: plugins.index, installed: plugins.installed, suits: plugins.suits, secrets: {}, folders: { path: "", errors: {} } }),
  { status: 200, headers: { "Content-Type": "application/json" } })));
  useInventoryStore().inventory.screens = [hall];
  useInventoryStore().inventory.builds = {};
  useScreenStore().selected = hall.id;
  plugins.loaded = true;
  plugins.index = [
    plugin("waste", { summary: { en: "When which bin goes out: garbage, paper" }, homes: 9, rating: 4.6, ratings: 5 }),
    plugin("departures", { summary: { en: "The next trains and buses" }, homes: 30, topics: ["travel"] }),
    plugin("voice", { homes: 50 }),
    ...Array.from({ length: 12 }, (_, i) => plugin(`other${i}`, { topics: ["home"], date: `2026-12-${10 + i}` })),
  ];
  plugins.installed = { [hall.id]: [{ id: "voice", version: "1.0.0", source: "index", state: "active" } as Installed] };
  plugins.suits = {};
  plugins.tray.items = [];
});
afterEach(() => vi.unstubAllGlobals());

async function open() {
  const view = mount(ScreenPluginsTab);
  await flushPromises();
  return { view, cards: () => view.findAll(".plugin-card").map((card) => card.attributes("data-plugin")), search: (text: string) => view.get("#plugin-search").setValue(text) };
}

describe("a search in everyday words", () => {
  it("finds a plugin by another word for the same thing, in any language", async () => {
    const { cards, search } = await open();
    for (const [typed, found] of [["vuilnis", "waste"], ["Müll", "waste"], ["poubelle", "waste"], ["trein", "departures"], ["поезд", "departures"]]) {
      await search(typed);
      expect(cards(), typed).toEqual([found]);
    }
  });

  it("puts what says the word itself before what only means it", async () => {
    plugins.index.push(plugin("vuilnisman"));
    const { cards, search } = await open();
    await search("vuilnis");
    expect(cards()).toEqual(["vuilnisman", "waste"]);
  });

  it("offers words to try and the wish list when nothing answers", async () => {
    const { view, cards, search } = await open();
    await search("xylophone");
    expect(cards()).toEqual([]);
    await view.get(".store-tries button").trigger("click");
    expect((view.get("#plugin-search").element as HTMLInputElement).value).toBe(t("editor.plugins.store.examples").split(",")[0]);
  });

  it("takes a short word only whole, and none for a letter or two", () => {
    expect(meansAlso("po")).toEqual([]);
    expect(says("Busy evenings", ["bus"])).toBe(false);
    expect(says("The next bus, live", ["bus"])).toBe(true);
    expect(says("Abfallkalender", ["abfall"])).toBe(true);
  });
});

describe("the shelves", () => {
  it("stand there while someone looks around, without what the screen runs already", async () => {
    plugins.suits = { waste: { kind: "domain", name: "calendar" }, departures: { kind: "country", name: "NL" }, other1: { kind: "device", name: "P1S" }, voice: { kind: "device", name: "Speaker" } };
    plugins.index[3].homes = 2;
    const { view, search } = await open();
    expect(view.findAll("#plugin-suits [data-plugin]").map((card) => card.attributes("data-plugin"))).toEqual(["other1", "departures", "waste"]);
    expect(view.get("#plugin-suits [data-plugin='other1'] .plugin-why").text()).toBe(t("editor.plugins.store.why.device", { name: "P1S" }));
    expect(view.get("#plugin-suits [data-plugin='departures'] .plugin-why").text()).toContain("Netherlands");
    expect(view.findAll("#plugin-ranks [data-rank]").map((row) => row.attributes("data-rank"))).toEqual(["departures", "waste", "other0"]);
    await view.get("#plugin-ranks [data-rank='waste'] .plugin-get").trigger("click");
    expect(plugins.tray.items).toEqual([{ screen: hall.id, plugin: "waste" }]);
    await search("waste");
    expect(view.find("#plugin-suits").exists()).toBe(false);
    expect(view.find("#screen-plugins-here").exists()).toBe(false);
  });

  it("leave a small store to its list", async () => {
    plugins.index = plugins.index.slice(0, 5);
    const { view } = await open();
    expect(view.find(".store-shelf").exists()).toBe(false);
    expect(view.find("#screen-plugins-here [data-plugin='voice']").exists()).toBe(true);
  });

  it("put the strongest reason first", () => {
    const why = { waste: { kind: "domain", name: "calendar" }, departures: { kind: "integration", name: "Ov" } } as const;
    expect(suited(plugins.index, why).map((p) => p.id)).toEqual(["departures", "waste"]);
  });
});

describe("a plugin's pictures", () => {
  it("shows the cover, then the maker's picture, then the icon, as each fails", async () => {
    const card = mount(PluginCard, { props: { plugin: plugin("bus", { cover: { url: "cover", width: 960, height: 540 }, image: "store" }), status: { kind: "", label: "" }, chosen: false } });
    for (const src of ["cover", "store"]) {
      expect(card.get("img").attributes("src")).toBe(src);
      await card.get("img").trigger("error");
    }
    expect(card.find("img").exists()).toBe(false);
  });

  it("has its screens in its details, in place of the one picture", async () => {
    const shots = [{ url: "a", width: 480, height: 480, kind: "tiles", theme: "light" }, { url: "b", width: 480, height: 480, kind: "saver", theme: "dark" }] as Plugin["shots"];
    const view = mount(PluginDetail, { props: { plugin: plugin("bus", { shots, image: "store" }), screen: hall } });
    expect(view.findAll("#plugin-shots img").map((img) => img.attributes("src"))).toEqual(["a", "b"]);
    expect(view.find("#plugin-picture").exists()).toBe(false);
    // None of them could be fetched: the maker's picture after all, and no empty row.
    for (let left = 2; left; left--) await view.get("#plugin-shots img").trigger("error");
    expect(view.find("#plugin-shots").exists()).toBe(false);
    expect(view.get("#plugin-picture").attributes("src")).toBe("store");
  });
});

describe("the window with a plugin's details", () => {
  const row = ["bus", "train", "waste"].map((id) => plugin(id));
  const shown = async (at: number) => {
    const view = mount(PluginWindow, { props: { plugin: row[at], screen: hall, row }, attachTo: document.body });
    await flushPromises();
    return view;
  };
  const key = (id: string) => document.querySelector<HTMLButtonElement>(`#plugin-${id}`)!;

  it("walks through the row it was opened from, and stops at its ends", async () => {
    const view = await shown(1);
    key("before").click(); key("after").click();
    expect(view.emitted("open")!.map(([one]) => (one as Plugin).id)).toEqual(["bus", "waste"]);
    await view.setProps({ plugin: row[2] });
    expect([key("before").disabled, key("after").disabled]).toEqual([false, true]);
    await view.setProps({ row: [] });
    expect(key("before")).toBeNull();
    view.unmount();
  });

  it("gives way to the tray once the plugin is set aside, and not when another one is opened", async () => {
    const view = await shown(0);
    await view.setProps({ plugin: row[1] });
    expect(view.emitted("close")).toBeUndefined();
    usePluginsStore().toggleSetAside(hall, row[1]);
    await nextTick();
    expect(view.emitted("close")).toHaveLength(1);
    view.unmount();
  });
});

describe("room and rights in words", () => {
  it("says what a screen has left, in kilobytes only where those run out", () => {
    expect(roomOn(hall, 1).kind).toBe("plenty");
    expect(roomOn(hall, 3, plugin("bus"))).toMatchObject({ kind: "many", n: 4 });
    expect(roomOn(cyd, 1)).toMatchObject({ kind: "left", kb: 69 });
    expect(roomOn(cyd, 1, plugin("bus"), 50)).toMatchObject({ kind: "tight", kb: 19 });
  });

  it("tells what it operates from what it only asks", () => {
    const of = (...home_assistant: string[]) => rights({ permissions: { home_assistant, network: [] } });
    expect(of("light.toggle", "light.turn_on", "media_player.media_play")).toEqual({ operates: ["light", "media_player"], asks: false });
    expect(of("call_service:calendar.get_events", "history/history_during_period")).toEqual({ operates: [], asks: true });
    expect(of()).toEqual({ operates: [], asks: false });
  });
});
