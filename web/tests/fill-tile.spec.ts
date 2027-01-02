// The large tile an installation fills (components/install/FillTile.vue), and the first layout that goes onto a new screen
// with one key (components/AutoLayoutDialog.vue).
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import AutoLayoutDialog from "../src/components/AutoLayoutDialog.vue";
import FillTile from "../src/components/install/FillTile.vue";
import { t } from "../src/i18n";
import { useDocumentStore } from "../src/stores/document";
import { useScreenStore } from "../src/stores/screen";

const glue = vi.hoisted(() => ({ empty: true, apply: vi.fn(() => true) }));
vi.mock("../src/editor/auto-layout", () => ({
  draftEmpty: () => glue.empty, applyLayout: glue.apply,
  proposeLayout: () => Promise.resolve({ layout: { title: "", homePageId: "a", pages: [] }, tiles: 4, sections: 0, rooms: 1, leftOut: 0 }),
}));

describe("The tile that fills", () => {
  const tile = (props: any) => mount(FillTile, { props: { label: "Guition", percent: 42, counted: true, state: "busy", ...props }, slots: { default: "<h1>x</h1>" } });
  it("is the bar itself, and breathes only while nothing can be counted", () => {
    expect(tile({}).find("[role=progressbar]").attributes("aria-valuenow")).toBe("42");
    expect(tile({}).find("i").attributes("style")).toContain("scaleX(0.42)");
    expect(tile({}).classes()).not.toContain("breathing");
    expect(tile({ counted: false }).classes()).toContain("breathing");
    for (const state of ["still", "failed", "done"]) expect(tile({ counted: false, state }).classes()).not.toContain("breathing");
  });
  it("names no percentage before there is one", () => {
    expect(tile({ percent: 0, counted: false }).text()).not.toContain("%");
    expect(tile({ percent: 1 }).text()).toContain("1 %");
  });
  it("is full with a check once it is done", () => {
    const done = tile({ state: "done" });
    expect(done.find("i").attributes("style")).toContain("scaleX(1)");
    expect(done.find(".fill-tile-check").exists()).toBe(true);
    expect(done.text()).not.toContain("%");
  });
});

describe("The first layout", () => {
  let save: ReturnType<typeof vi.fn>;
  beforeEach(() => {
    HTMLDialogElement.prototype.showModal ||= () => {};
    glue.apply.mockClear(); glue.empty = true;
    save = vi.fn(() => Promise.resolve());
    useDocumentStore().save = save as any;
  });
  const open = async () => { const view = mount(AutoLayoutDialog, { global: { stubs: { LayoutPictures: true } } }); await flushPromises(); return view; };
  it("goes onto an empty screen with one key, or is left for choosing yourself", async () => {
    const view = await open();
    expect(view.find("#auto-layout-make").text()).toContain(t("editor.auto.send"));
    await view.find("#auto-layout-own").trigger("click");
    expect(view.emitted("own")).toHaveLength(1);
    expect(save).not.toHaveBeenCalled();
    await view.find("#auto-layout-make").trigger("click");
    expect(glue.apply).toHaveBeenCalledOnce();
    expect(save).toHaveBeenCalledOnce();
    expect(view.emitted("close")).toHaveLength(1);
  });
  it("stays a draft on a screen that has tiles, and on one that is only tried out", async () => {
    glue.empty = false;
    let view = await open();
    expect(view.find("#auto-layout-make").text()).toContain(t("editor.auto.make"));
    await view.find("#auto-layout-make").trigger("click");
    glue.empty = true;
    Object.defineProperty(useScreenStore(), "currentScreen", { value: { virtual: true }, configurable: true });
    view = await open();
    await view.find("#auto-layout-make").trigger("click");
    expect(save).not.toHaveBeenCalled();
  });
});
