// The page bar under a page (docs/PAGES.md "The page bar"): a click on it on the canvas opens how you go from page to page,
// this page's place and Dock first, then the screen's own settings for every page.
import { mount } from "@vue/test-utils";
import { nextTick } from "vue";
import { beforeEach, describe, expect, it, vi } from "vitest";
import DevicePage from "../src/components/DevicePage.vue";
import PageGear from "../src/components/PageGear.vue";
import PageInspector from "../src/components/PageInspector.vue";
import PagerInspector from "../src/components/PagerInspector.vue";
import { useCanvasStore } from "../src/stores/canvas";
import { useDocumentStore } from "../src/stores/document";
import { useInspectorStore } from "../src/stores/inspector";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useSettingsStore } from "../src/stores/settings";
import { useUiStore } from "../src/stores/ui";
import type { Inventory } from "../src/types";
import { loadLayout } from "./helpers/fixtures";

const values = { page_buttons: true, swipe_pages: true, loop_pages: false };
beforeEach(() => {
  vi.stubGlobal("fetch", vi.fn(() => Promise.reject(new Error("offline"))));
  useInventoryStore().inventory = { csrf: "t", connected: true, entities: [], screens: [{ id: "living", name: "Living", online: true, firmware: "0.77.0", dock: true, page_capability: "ready", shape: { width: 480, height: 480 },
    settings: { owner: "screen", keys: Object.keys(values), values, unavailable: [] }, layout: { title: "Living", tiles: [] } }] } as unknown as Inventory;
  useScreenStore().selected = "living";
  loadLayout({ title: "Living", pages: 2, tiles: [] });
});
const page = (at: number) => mount(DevicePage, { props: { page: at, entries: [], pages: 2, moving: null } });

describe("the page bar on the canvas", () => {
  it("opens its own settings, and shows a cog as the top bar does", async () => {
    const view = page(1), id = useDocumentStore().document!.pages[1].id;
    expect(view.find(".foot-wrap .edit-mark").exists()).toBe(true);
    // The top bar's own cog went into the page's gear, on the corner of the glass.
    expect(view.find(".bar-wrap .edit-mark").exists()).toBe(false);
    expect(view.find(".page-gear").exists()).toBe(true);
    await view.find(".foot-wrap").trigger("click");
    expect(useInspectorStore().inspector).toEqual({ kind: "pager", id });
    expect(view.find(".foot-wrap").classes()).toContain("selected");
    expect(page(0).find(".foot-wrap").classes()).not.toContain("selected");
  });
  it("is named in the page's menu after what the board has: the Dock too, or the page bar only", async () => {
    // The menu's own parts (reka) draw in the body and take jsdom long, so what it holds is drawn in its place.
    const menu = { global: { stubs: { UiMenu: { template: "<div><slot /></div>" }, UiMenuItem: { template: "<div><slot /></div>" }, UiMenuSeparator: true, UiMenuCheck: true } } };
    const view = mount(PageGear, { props: { id: useDocumentStore().document!.pages[1].id, page: 1 }, ...menu });
    expect(view.find(".gear-pager").text()).toBe("Dock and pages");
    Object.assign(useInventoryStore().inventory.screens[0], { dock: false });
    await nextTick();
    expect(view.find(".gear-pager").text()).toBe("Page bar");
  });
  it("is not there on a screen of one page, which draws no page bar", () => {
    loadLayout({ title: "Living", pages: 1, tiles: [] });
    expect(page(0).find(".foot-wrap").exists()).toBe(false);
  });
});

describe("the page bar's settings", () => {
  it("hold this page's place, the Dock and the screen's own settings, and lead to the rest of them", async () => {
    const doc = useDocumentStore(), id = doc.document!.pages[0].id;
    const view = mount(PagerInspector, { props: { id } });
    expect(view.findAll("#page-dock .mini-page[aria-current]")).toHaveLength(1);
    expect(view.findAll("[data-setting]").map((row) => row.attributes("data-setting"))).toEqual(["page_buttons", "swipe_pages", "loop_pages"]);
    await view.find(".page-check [role='switch']").trigger("click");
    expect(doc.document!.pages[0].navigation.excludeFromPagination).toBe(true);
    // A page no swipe reaches is never in the Dock.
    expect(view.find("#page-dock").exists()).toBe(false);
    await view.find("#pager-all").trigger("click");
    expect(useUiStore().tab).toBe("settings");
    expect(useInspectorStore().inspector).toBeNull();
  });
  it("ask as one choice what stands at the bottom, where the Dock can always stand there", async () => {
    const doc = useDocumentStore(), settings = useSettingsStore(), screen = useInventoryStore().inventory.screens[0]!;
    const own = { ...values, dock_standing: false };
    screen.settings = { owner: "screen", keys: Object.keys(own), values: own, unavailable: [] } as unknown as typeof screen.settings;
    const view = mount(PagerInspector, { props: { id: doc.document!.pages[0].id } });
    const choices = () => view.findAll(".page-foot .seg button");
    const on = () => choices().map((button) => button.attributes("aria-pressed"));
    expect(view.findAll("[data-setting]").map((row) => row.attributes("data-setting"))).toEqual(["swipe_pages", "loop_pages"]);
    expect(on()).toEqual(["true", "false", "false"]);
    // The Dock takes the place of the page buttons, which stay as they were for when it goes.
    await choices()[1].trigger("click");
    expect(on()).toEqual(["false", "true", "false"]);
    expect(settings.settingValues()).toMatchObject({ dock_standing: true, page_buttons: true });
    expect(useCanvasStore().foot).toBe("dock");
    await choices()[2].trigger("click");
    expect(settings.settingValues()).toMatchObject({ dock_standing: false, page_buttons: false });
    expect(useCanvasStore().foot).toBeNull();
    await choices()[0].trigger("click");
    expect(useCanvasStore().foot).toBe("bar");
  });
  it("offer the Dock that always stands in the page's settings too, on a screen that has it", () => {
    const id = useDocumentStore().document!.pages[0].id, screen = useInventoryStore().inventory.screens[0]!;
    const rows = () => mount(PageInspector, { props: { id } }).findAll("#page-dock [data-setting]").map((row) => row.attributes("data-setting"));
    expect(rows()).toEqual([]);
    screen.settings!.keys.push("dock_standing");
    expect(rows()).toEqual(["dock_standing"]);
  });
});
