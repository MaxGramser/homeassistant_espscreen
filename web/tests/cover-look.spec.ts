// How a cover is drawn, in the editor (docs/COVERS.md): what a tile does by itself, what the inspector offers for its
// kind and its screen, and that a default is never stored.
import { flushPromises, mount } from "@vue/test-utils";
import { readFileSync } from "node:fs";
import { beforeEach, describe, expect, it, vi } from "vitest";
import { loadLayout, screenFixture } from "./helpers/fixtures";
import CoverSection from "../src/components/inspector/CoverSection.vue";
import { coverCloses, coverDrawn, coverKind, coverLook, usualLook } from "../src/model/cover-look";
import { canonicalOptions } from "../src/model/tile-options";
import { useDocumentStore } from "../src/stores/document";
import { useEntitiesStore } from "../src/stores/entities";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import type { Inventory } from "../src/types";

const SHAPES = JSON.parse(readFileSync("../screen_manager/app/boards.json", "utf8"));

describe("what a cover does by itself", () => {
  it("follows Home Assistant's device class, and a curtain closes from both sides", () => {
    expect([coverKind(undefined, "curtain"), coverKind(undefined, "door"), coverKind(undefined, undefined)]).toEqual(["curtain", "panel", "panel"]);
    expect([coverKind(undefined, "window"), coverCloses(undefined, "window"), coverKind({ cover_kind: "panel" }, "window")]).toEqual(["window", "top", "panel"]);
    expect([coverCloses(undefined, "curtain"), coverCloses(undefined, "gate"), coverCloses(undefined, "blind")]).toEqual(["sides", "left", "top"]);
  });
  it("takes the tile's own choice, where its kind has that side", () => {
    expect(coverCloses({ closes: "right" }, "curtain")).toBe("right");
    expect(coverCloses({ closes: "right" }, "blind")).toBe("top");
    expect(coverCloses({ closes: "sides" }, "window")).toBe("sides");
    expect(coverCloses({ cover_kind: "curtain", closes: "left" }, "blind")).toBe("left");
  });
  it("starts flat without windows and with a window elsewhere; almost real is only a choice", () => {
    expect([usualLook(false), usualLook(true)]).toEqual(["flat", "window"]);
    expect([coverLook({ cover_look: "flat" }, true), coverLook({ cover_look: "real" }, false), coverLook({ cover_look: "real" }, true)]).toEqual(["flat", "flat", "real"]);
  });
  it("draws a cover that has a position or opens and closes, the slats of one that only turns them, else its keys", () => {
    expect([coverDrawn(undefined), coverDrawn({}), coverDrawn({ supported_features: 15 }), coverDrawn({ supported_features: 3 | 240 })]).toEqual(["cover", "cover", "cover", "cover"]);
    expect([coverDrawn({ supported_features: 240 }), coverDrawn({ supported_features: 128 }), coverDrawn({ supported_features: 1 | 128 })]).toEqual(["slats", "slats", "slats"]);
    expect([coverDrawn({ supported_features: 16 | 32 | 64 }), coverDrawn({ supported_features: 8 })]).toEqual(["", ""]);
  });
  it("is never stored, and no other tile keeps a cover's choices", () => {
    expect(canonicalOptions("cover.a", { cover_kind: "auto", closes: "left", cover_look: "auto", fabric: "blue" })).toEqual({ closes: "left", fabric: "blue" });
    expect(canonicalOptions("light.a", { cover_look: "flat" })).toEqual({});
  });
});

function open(windows: boolean, options: Record<string, unknown> = {}, attributes: Record<string, unknown> = { device_class: "curtain" }) {
  vi.stubGlobal("fetch", vi.fn(() => Promise.reject(new Error("offline"))));
  useInventoryStore().inventory = {
    csrf: "t", connected: true,
    screens: [{ id: "living", name: "Living room", online: true, firmware: "0.77.0", board: "guition", cover_window: windows,
      shape: { width: 480, height: 480, columns: 2, rows: 3, dpi: SHAPES.guition.dpi, fonts: SHAPES.guition.fonts, catalog: SHAPES.guition.catalog },
      layout: { title: "Living room", tiles: [] } } as any].map(screenFixture),
    entities: [{ id: "cover.curtains", name: "Curtains", state: "open", area: "Living", device_class: "curtain" }],
    builtin: [], icons: { groups: [], weather: {}, sun: {}, defaults: { cover: "F0029" }, fallback: "F0029", builtin: {}, controls: {} },
    backgrounds: { auto: { label: "Default" }, blue: { label: "Blue" } }, controls: {},
  } as unknown as Inventory;
  useScreenStore().selected = "living";
  loadLayout({ title: "Living room", tiles: [{ entity: "cover.curtains", name: "Curtains", slot: 0, options }] } as any);
  useEntitiesStore().liveStates = { "cover.curtains": { state: "open", word: null, a: attributes } } as any;
  const tile = () => useDocumentStore().layout!.tiles[0]!;
  return { tile, view: () => mount(CoverSection, { props: { tile: tile() }, attachTo: document.body }) };
}
const labels = (view: ReturnType<typeof mount>) => view.findAll(".prop-row, .row, [class*=prop]").map((row) => row.text()).join("\n");

describe("the inspector's Cover section", () => {
  beforeEach(() => { document.body.innerHTML = ""; });

  it("offers the kind, the side, the style and the cloth on a screen that draws windows", async () => {
    const view = open(true).view();
    await flushPromises();
    expect(view.text()).toContain("Automatic (Both sides)");
    for (const word of ["What it is", "Closes from", "Style", "Colour of the cloth"]) expect(labels(view)).toContain(word);
  });
  it("offers no style and no cloth where every cover is flat, and no cloth on a flat tile", async () => {
    const lite = open(false).view();
    await flushPromises();
    expect(lite.text()).toContain("Closes from");
    expect(lite.text()).not.toContain("Style");
    expect(lite.text()).not.toContain("Colour of the cloth");
    const flat = open(true, { cover_look: "flat" }).view();
    await flushPromises();
    expect(flat.text()).toContain("Style");
    expect(flat.text()).not.toContain("Colour of the cloth");
  });
  it("offers a blind that only turns its slats their style and cloth, and nothing it is or closes from", async () => {
    const view = open(true, {}, { device_class: "blind", supported_features: 240 }).view();
    await flushPromises();
    for (const word of ["Style", "Colour of the cloth"]) expect(labels(view)).toContain(word);
    for (const word of ["What it is", "Closes from"]) expect(view.text()).not.toContain(word);
  });
  it("offers nothing to a cover drawn as its keys alone", async () => {
    const view = open(true, {}, { device_class: "blind", supported_features: 16 | 32 | 64 }).view();
    await flushPromises();
    expect(view.find(".cover-section").exists()).toBe(false);
  });
  it("offers no side to a kind that has one", async () => {
    const view = open(true, { cover_kind: "garage" }).view();
    await flushPromises();
    expect(view.text()).not.toContain("Closes from");
  });
  it("stores a cloth, and nothing once it is the style's own again", async () => {
    const { tile, view } = open(true), section = view();
    await flushPromises();
    const cloths = () => section.findAll(".fabrics button");
    await cloths().find((b) => b.attributes("title") === "Blue")!.trigger("click");
    expect(tile().options?.fabric).toBe("blue");
    await section.setProps({ tile: tile() });
    await cloths()[0]!.trigger("click");
    expect(tile().options?.fabric).toBeUndefined();
  });
});
