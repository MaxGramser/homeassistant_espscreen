// Whoever makes a canvas lets go of it (src/model/canvas-room.ts): of every canvas a component made, only what is on the
// page still has pixels. The editor as a whole is held to it in a real browser (tests/test_editor_endurance.py); here are
// the parts that trial does not open.
import { readdirSync, readFileSync } from "node:fs";
import { flushPromises, mount } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { h } from "vue";
import { inSight } from "./helpers/browser";
import { glassWith } from "./helpers/firmware";

const { drawSaver } = vi.hoisted(() => ({ drawSaver: vi.fn() }));
vi.mock("../src/wasm/saver", () => ({ drawSaver }));
vi.mock("../src/composables/useScreenGlass", async () => { const { ref } = await import("vue"); return { useScreenGlass: () => ref(glass) }; });
const glass = glassWith({ pluginsOf: { id: "hall" } as any });

import CanvasPicture from "../src/components/CanvasPicture.vue";
import LayoutPictures from "../src/components/LayoutPictures.vue";
import SaverPicture from "../src/components/SaverPicture.vue";
import type { PageLayout } from "../src/types";

let made: HTMLCanvasElement[] = [];
/** The canvases that still take room, a while after what was done. */
async function standing() {
  await flushPromises();
  await vi.advanceTimersByTimeAsync(1000);
  return made.filter((canvas) => canvas.width && canvas.height);
}

beforeEach(() => {
  vi.useFakeTimers();
  inSight();
  made = [];
  const make = document.createElement.bind(document);
  vi.spyOn(document, "createElement").mockImplementation(((name: string, options?: ElementCreationOptions) => {
    const element = make(name, options);
    if (name === "canvas") made.push(element as HTMLCanvasElement);
    return element;
  }) as typeof document.createElement);
});
afterEach(() => { vi.useRealTimers(); });

describe("a canvas that is no longer shown", () => {
  it("is empty once its picture left the page, and the picture it showed is its maker's", async () => {
    const source = Object.assign(document.createElement("canvas"), { width: 60, height: 40 });
    const shown = mount(CanvasPicture, { props: { source, stamp: 1, width: 60, height: 40 }, attachTo: document.body });
    expect(await standing()).toHaveLength(2);
    shown.unmount();
    expect(await standing()).toEqual([source]);
  });

  it("is one of the screensaver's, which draws each second on a new one", async () => {
    drawSaver.mockImplementation(async (_room, _packet, _now, into: HTMLCanvasElement) => { into.width = 480; into.height = 480; return true; });
    const shown = mount(SaverPicture, { props: { packet: { op: "saver", k: "clock" } as any, live: true }, attachTo: document.body });
    for (let second = 0; second < 20; second++) await vi.advanceTimersByTimeAsync(1000);
    expect(drawSaver.mock.calls.length).toBeGreaterThan(15);
    // The one that shows, its copy on the page, and one that is just let go of.
    expect((await standing()).length).toBeLessThanOrEqual(3);
    shown.unmount();
    expect(await standing()).toEqual([]);
  });

  it("is a page of a proposed layout, which a next proposal replaces", async () => {
    const frame = { data: new Uint8ClampedArray(4), width: 480, height: 480 } as ImageData;
    const FirmwarePreview = { name: "FirmwarePreview", emits: ["synced"], setup: (_: unknown, { expose }: any) => { expose({ capture: () => ({ cards: [], glass: () => 1, frame: () => frame }) }); return () => h("i"); } };
    const layout = (...ids: string[]) => ({ title: "Hall", homePageId: ids[0], pages: ids.map((id) => ({ id, tiles: [] })) }) as unknown as PageLayout;
    const shown = mount(LayoutPictures, { props: { layout: layout("a", "b", "c") }, global: { stubs: { FirmwarePreview } }, attachTo: document.body });
    const drawn = () => (shown.findComponent({ name: "FirmwarePreview" }) as any).vm.$emit("synced");
    drawn();
    expect(await standing()).toHaveLength(3);
    await shown.setProps({ layout: layout("d") });
    expect(await standing()).toHaveLength(0);
    drawn();
    expect(await standing()).toHaveLength(1);
    shown.unmount();
    expect(await standing()).toEqual([]);
  });

  it("is let go of by every file that makes one", () => {
    // Who makes one and keeps it: the one the top bar's words are measured on, for as long as the page is open; and
    // unfold, which hands its canvas to who asked for it.
    const keeps = ["model/topbar.ts", "model/pixels.ts"];
    const files = readdirSync("src", { recursive: true }).map((file) => String(file).replaceAll("\\", "/")).filter((file) => /\.(vue|ts)$/.test(file) && !file.startsWith("wasm/firmware_preview"));
    const makers = files.filter((file) => /createElement\("canvas"\)|\bunfold\(\w+!?\)|cloneNode\(true\)/.test(readFileSync(`src/${file}`, "utf8")) && !keeps.includes(file) && file !== "components/Library.vue");
    expect(makers).toContain("stores/faces.ts");
    for (const file of makers) expect(readFileSync(`src/${file}`, "utf8"), `${file} makes a canvas and never lets go of it: letGo() in model/canvas-room.ts`).toContain("letGo(");
  });
});
