// A plugin's item in the top bar (docs/EMULATOR_ARCHITECTURE.md, "A top bar item"). What it says now only the screen
// knows: the editor shows its example, in the bar at the head of the inspector and on the page, and says that it is one.
import { mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import { nextTick } from "vue";
import BarStrip from "../src/components/BarStrip.vue";
import TopbarInspector from "../src/components/TopbarInspector.vue";
import { nodeOf } from "../src/model/plugins";
import { useInspectorStore } from "../src/stores/inspector";
import { useInventoryStore } from "../src/stores/inventory";
import { usePluginCodeStore } from "../src/stores/plugin-code";
import { usePluginsStore } from "../src/stores/plugins";
import { useScreenStore } from "../src/stores/screen";
import { useTopbarStore } from "../src/stores/topbar";
import type { HeaderItem, Inventory } from "../src/types";
import { loadLayout } from "./helpers/fixtures";

const rain: HeaderItem = { type: "plugin", item: "plugin:rain.next" };
const text = (en: string, nl: string) => ({ en, nl });
beforeEach(() => {
  vi.stubGlobal("fetch", vi.fn(() => Promise.reject(new Error("offline"))));
  useInventoryStore().inventory = { screens: [{ id: "living", name: "Living", shape: { width: 480, height: 480 } }], entities: [], builtin: [],
    icons: { groups: [{ label: "Time", icons: [{ name: "clock-outline", label: "Clock", cp: "F0150" }, { name: "calendar", label: "Calendar", cp: "F00ED" }] }], weather: {}, sun: {}, defaults: {}, fallback: "F0335", builtin: {}, controls: {} },
    header: { max_items: 12, builtin: [{ type: "clock", label: "Clock" }], plugin_contents: [{ key: "all", label: "Icon and words" }, { key: "icon", label: "Icon" }] } } as unknown as Inventory;
  useScreenStore().selected = "living";
  const plugins = usePluginsStore();
  plugins.index = [{ id: "rain", name: text("Rain", "Regen"), version: "1.0.0", tiles: [],
    bar_items: [{ id: "next", label: text("Rain", "Regen"), icon: "F0596", example: text("Dry until 14:05", "Droog tot 14:05") }] }] as any;
  plugins.installed = { [nodeOf(useScreenStore().currentScreen!)]: [{ id: "rain", version: "1.0.0", state: "active" }] } as any;
  plugins.received = true;
  loadLayout({ title: "", pages: 2, tiles: [], header: { items: [rain, { type: "clock" }] } } as any);
});
const strip = (items: HeaderItem[]) => mount(BarStrip, { props: { items, selected: "", overflow: new Set<number>(), title: "", home: true, full: false, max: 12, dragging: -1 } });

describe("a plugin's item in the top bar", () => {
  it("stands in the strip with its icon, also alone, and is marked as an example", () => {
    const all = strip([rain]).find(".strip-item");
    expect(all.find(".mdi").text()).toBe(String.fromCodePoint(0xf0596));
    expect(all.find(".strip-text").text()).toBe("Dry until 14:05");
    expect(all.classes()).toContain("is-example");
    const icon = strip([{ ...rain, content: "icon" } as HeaderItem]).find(".strip-item");
    expect(icon.find(".mdi").exists()).toBe(true);
    expect(icon.find(".strip-text").exists()).toBe(false);
  });
  it("stands by its example on the page only where the plugin's code is not in the preview", () => {
    const topbar = useTopbarStore();
    expect(topbar.stoodIn(rain)).toBe(true);
    expect(topbar.stoodIn({ type: "clock" })).toBe(false);
    usePluginCodeStore().drawnBy = () => "rain@1.0.0#abi";
    expect(topbar.stoodIn({ ...rain, id: "again" } as HeaderItem)).toBe(false);
  });
  it("is hidden, with why, on a screen that does not have the plugin", async () => {
    usePluginsStore().installed = {};
    await nextTick();
    const insp = useInspectorStore();
    insp.openBar(0, 0);
    const view = mount(TopbarInspector, { props: { index: 0 } });
    expect(useTopbarStore().stoodIn(rain)).toBe(false);
    expect(view.find(".strip-item").classes()).toContain("is-hidden");
    expect(view.find("#topbar-live small").text()).toBe("The plugin is not on this screen");
    expect(view.find("#topbar-plugin").exists()).toBe(false);
  });
  it("says in the inspector that it is an example", () => {
    useInspectorStore().openBar(0, 0);
    const view = mount(TopbarInspector, { props: { index: 0 } });
    expect(view.find("#topbar-plugin").text()).toContain("“Dry until 14:05” is an example.");
  });
});

describe("the strip shows the bar as the glass does", () => {
  it("has no title where the page has none, and the time without an icon", () => {
    useInspectorStore().openBar(-1, 0);
    const view = mount(TopbarInspector, { props: { index: -1 } });
    expect(view.find(".strip-title").text()).toBe("");
    const clock = view.findAll(".strip-item")[1];
    expect(clock.find(".mdi").exists()).toBe(false);
    expect(clock.find(".strip-text").exists()).toBe(true);
  });
});
