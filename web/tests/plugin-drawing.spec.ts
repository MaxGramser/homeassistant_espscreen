// A plugin whose tile the editor cannot draw yet is drawn on the add-on's machine when a person asks (PluginDrawing.vue,
// stores/drawings.ts): the key, its turn in the build line, its progress, and why it did not come.
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it } from "vitest";
import BuildIndicator from "../src/components/BuildIndicator.vue";
import BuildList from "../src/components/BuildList.vue";
import PluginDrawing from "../src/components/PluginDrawing.vue";
import { t } from "../src/i18n";
import { usePluginCodeStore } from "../src/stores/plugin-code";
import { useInventoryStore } from "../src/stores/inventory";
import { usePluginsStore } from "../src/stores/plugins";
import { useScreenStore } from "../src/stores/screen";
import { useUiStore } from "../src/stores/ui";
import type { Inventory, LineBuild, Screen } from "../src/types";
import { PREVIEW_NUMBER } from "../src/wasm/plugin-abi";
import { fakeApi, failure } from "./helpers/fake-api";
import { screenFixture } from "./helpers/fixtures";

const KEY = "bus-1234";
const drawing = (more: Partial<LineBuild> = {}) => ({ id: 9, by: "drawing", file: null, action: "draw", state: "queued", place: 2, asked: 1, started: null,
  finished: null, after: "hall.yaml", draws: { plugin: "bus", name: "Bus", version: "1.0.0", key: KEY }, ...more }) as unknown as LineBuild;
function line(...builds: LineBuild[]) { useInventoryStore().inventory = { ...useInventoryStore().inventory, line: builds }; }

let api: ReturnType<typeof fakeApi>, said: Record<string, unknown>;
beforeEach(() => {
  const screen = (id: string, name: string) => screenFixture({ id, inbox: `text.${id}`, name, online: true, layout: { title: name, tiles: [] } } as unknown as Screen);
  useInventoryStore().inventory = { csrf: "t", connected: true, entities: [], features: { plugins: true }, line: [],
    screens: [screen("living", "Living room"), screen("hall", "Hallway")],
    builds: { hall: { id: 7, by: "update", state: "running", stage: "compile", file: "hall.yaml" } } } as unknown as Inventory;
  useScreenStore().selected = "living";
  Object.assign(usePluginsStore(), { loaded: true, installed: { living: [{ id: "bus", version: "1.0.0", state: "active" }], "text.living": [{ id: "bus", version: "1.0.0", state: "active" }] } });
  said = { bus: { key: KEY, state: "can" } };
  api = fakeApi({ "GET plugins/drawings": () => said, inventory: () => useInventoryStore().inventory,
    "POST plugins/:plugin/draw": () => { line(drawing()); return { build: drawing() }; } });
});
async function shown(small = false) {
  const view = mount(PluginDrawing, { props: { plugin: "bus", small } });
  await flushPromises();
  return view;
}

describe("drawing a plugin's tile", () => {
  it("has a key on the tile and in its settings, and asks for this preview", async () => {
    const tile = await shown(true), settings = await shown();
    expect(tile.get(".drawing-go").text()).toBe(t("editor.drawing.go"));
    expect(settings.text()).toContain(t("editor.drawing.about"));
    expect(api.count("GET plugins/drawings")).toBe(1);
    await tile.get(".drawing-go").trigger("click");
    await flushPromises();
    expect(api.asked("POST plugins/:plugin/draw").map((call) => [call.path, call.body])).toEqual([["plugins/bus/draw", { screen: "living", abi: PREVIEW_NUMBER }]]);
    expect(tile.find(".drawing-go").exists()).toBe(false);
  });

  it("says its turn and what runs first, by the name that screen has", async () => {
    line(drawing());
    for (const view of [await shown(true), await shown()]) {
      expect(view.text()).toContain(t("editor.build.waiting_place", 2));
      expect(view.text()).toContain(t("editor.drawing.first_screen", { name: "Hallway" }));
    }
    line(drawing({ place: 1, after: null, after_draws: "Tram" }));
    expect((await shown()).text()).toContain(t("editor.drawing.first_drawing", { name: "Tram" }));
  });

  it("says its step and how far it is", async () => {
    line(drawing({ state: "running", phase: "tools", percent: 12 }));
    const settings = await shown();
    expect(settings.text()).toContain(t("editor.drawing.step.tools"));
    expect(settings.text()).toContain("12 %");
    expect(settings.text()).toContain(t("editor.drawing.tools_once"));
    line(drawing({ state: "running", phase: "build", percent: 60 }));
    await flushPromises();
    expect(settings.text()).toContain(t("editor.drawing.step.build"));
    expect(settings.text()).not.toContain(t("editor.drawing.tools_once"));
  });

  it("stands in the list of builds, with a cross", async () => {
    line(drawing({ state: "running", phase: "build", percent: 60 }));
    useInventoryStore().inventory.builds = {};
    expect(mount(BuildIndicator).html()).toContain(`Bus · ${t("editor.drawing.step.build")}`);
    const row = mount(BuildList).get('[data-drawing="bus"]');
    expect(row.text()).toContain("Bus");
    expect(row.text()).toContain("60 %");
    expect(row.find('[data-action="cancel"]').exists()).toBe(true);
  });

  it("gives the preview the code once it is drawn, and says so", async () => {
    await shown();
    const screen = useInventoryStore().inventory.screens[0], code = usePluginCodeStore();
    const before = code.codeFor(screen);
    line(drawing({ state: "running", phase: "check", percent: 98 }));
    await flushPromises();
    line(drawing({ state: "success" }));
    await flushPromises();
    expect(code.codeFor(screen)).not.toBe(before);
    expect(useUiStore().notice?.message).toBe(t("editor.drawing.ready", { name: "Bus" }));
  });

  it("says why it did not come, with the log and another try", async () => {
    const view = await shown();
    line(drawing({ state: "running" }));
    await flushPromises();
    said = { bus: { key: KEY, state: "failed", reason: "The disk is full.", again: true, log: "k1" } };
    line(drawing({ state: "failed", reason: "The disk is full." }));
    await flushPromises();
    expect(view.text()).toContain("The disk is full.");
    expect(view.get(".drawing-go").text()).toBe(t("editor.drawing.again"));
    expect(view.get("a[download]").attributes("href")).toContain("k1");
    expect((await shown(true)).text()).toContain(t("editor.drawing.failed"));
  });

  it("offers nothing for a plugin only a screen can show, and says why", async () => {
    said = { bus: { key: KEY, state: "never", reason: "It needs a screen." } };
    const view = await shown();
    expect(view.text()).toContain("It needs a screen.");
    expect(view.find("button").exists()).toBe(false);
  });

  it("says a refusal and keeps the key", async () => {
    api.on("POST plugins/:plugin/draw", failure(400, "Reload the page."));
    const view = await shown();
    await view.get(".drawing-go").trigger("click");
    await flushPromises();
    expect(useUiStore().notice?.message).toBe("Reload the page.");
    expect(view.get(".drawing-go").attributes("disabled")).toBeUndefined();
  });
});
