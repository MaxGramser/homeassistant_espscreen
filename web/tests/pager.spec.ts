// The page bar under a page (docs/PAGES.md "The page bar"): a click on it on the canvas opens how you go from page to page,
// this page's place and Dock first, then the screen's own settings for every page.
import { mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import DevicePage from "../src/components/DevicePage.vue";
import PagerInspector from "../src/components/PagerInspector.vue";
import { useDocumentStore } from "../src/stores/document";
import { useInspectorStore } from "../src/stores/inspector";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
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
  it("is not there on a screen of one page, which draws no page bar", () => {
    loadLayout({ title: "Living", pages: 1, tiles: [] });
    expect(page(0).find(".foot-wrap").exists()).toBe(false);
  });
});

describe("the page bar's settings", () => {
  it("hold this page's place, the Dock and the screen's own settings, and lead to the rest of them", async () => {
    const doc = useDocumentStore(), id = doc.document!.pages[0].id;
    const view = mount(PagerInspector, { props: { id } });
    expect(view.findAll("#page-dock .dock-chip.me")).toHaveLength(1);
    expect(view.findAll("[data-setting]").map((row) => row.attributes("data-setting"))).toEqual(["page_buttons", "swipe_pages", "loop_pages"]);
    await view.find(".page-check [role='switch']").trigger("click");
    expect(doc.document!.pages[0].navigation.excludeFromPagination).toBe(true);
    // A page no swipe reaches is never in the Dock.
    expect(view.find("#page-dock").exists()).toBe(false);
    await view.find("#pager-all").trigger("click");
    expect(useUiStore().tab).toBe("settings");
    expect(useInspectorStore().inspector).toBeNull();
  });
});
