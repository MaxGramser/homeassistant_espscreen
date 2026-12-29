// A screen's picture on the overview (src/components/ScreenPicture.vue): this browser's keeping, then the app's
// (model/shared-faces.ts), then the firmware.
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import { inSight } from "./helpers/browser";
import { glassWith } from "./helpers/firmware";

vi.mock("../src/model/face-cache", () => ({ keptFaces: vi.fn(() => Promise.resolve([])), keepFace: vi.fn(() => Promise.resolve(null)), storeFaces: vi.fn(() => Promise.resolve()) }));
vi.mock("../src/model/shared-faces", async (actual) => ({ ...(await actual<typeof import("../src/model/shared-faces")>()),
  sharedNames: vi.fn(), sharedFaces: vi.fn(), shareFace: vi.fn(() => Promise.resolve()) }));
vi.mock("../src/wasm/load", () => ({ FIRMWARE_MARK: "firmware_preview-test.bin" }));

import ScreenPicture, { forgetDrawn } from "../src/components/ScreenPicture.vue";
import { keepFace, keptFaces, storeFaces, type KeptFace } from "../src/model/face-cache";
import { faceName, shareFace, sharedFaces, sharedNames } from "../src/model/shared-faces";
import type { PageLayout } from "../src/types";

const stubs = { CanvasPicture: { name: "CanvasPicture", props: ["source", "stamp", "width", "height"], template: "<b class=\"last\" />" }, FirmwarePreview: { name: "FirmwarePreview", template: "<i class=\"firmware-stub\" />", emits: ["ready", "rested", "failed"] } };
const layoutOf = (entityId: string): PageLayout => ({ title: "Hall", homePageId: "p1", pages: [{ id: "p1", navigation: { excludeFromPagination: false },
  topbar: { leading: [], title: { source: "screen" }, trailing: [] }, tiles: [{ id: "t1", content: { kind: "entity", entityId }, placement: { row: 0, column: 0, rowSpan: 1, columnSpan: 1 } }] }] }) as any;
const picture = (layout: PageLayout) => mount(ScreenPicture, { props: { glass: glassWith({ pluginsOf: { id: "text.hall" } as any }), layout }, global: { stubs }, attachTo: document.body });
// The app keeps whatever is asked for.
const everything = () => new Proxy(new Set<string>(), { get: (target, name) => (name === "has" ? () => true : Reflect.get(target, name)) }) as Set<string>;
const theirs = (key: string): KeptFace => ({ key, glass: "overview", blob: new Blob(["png"]), width: 480, height: 480, columns: 0, rows: 0, at: 1 });

beforeEach(() => {
  vi.clearAllMocks();
  forgetDrawn();
  inSight();
  vi.stubGlobal("createImageBitmap", vi.fn(() => Promise.resolve({ close() {} })));
});

describe("a screen's picture on the overview", () => {
  it("keeps round and rectangular pictures under different keys", async () => {
    vi.mocked(sharedNames).mockResolvedValue(new Set());
    const shown = picture(layoutOf("light.lamp"));
    await flushPromises();
    const before = vi.mocked(keptFaces).mock.calls.at(-1)![0];
    await shown.setProps({ glass: { ...shown.props("glass"), form: "round" } });
    await flushPromises();
    expect(vi.mocked(keptFaces).mock.calls.at(-1)![0]).not.toEqual(before);
    shown.unmount();
  });

  it("is the app's when another browser drew it, and no firmware starts while the app's answer is on its way", async () => {
    let known: (names: Set<string>) => void = () => {};
    vi.mocked(sharedNames).mockReturnValue(new Promise((resolve) => { known = resolve; }));
    vi.mocked(sharedFaces).mockImplementation(async (_glass, keys) => keys.map(theirs));
    const shown = picture(layoutOf("light.lamp"));
    await flushPromises();
    // In sight, no picture here, and the app has not said yet what it keeps: nothing is drawn meanwhile.
    expect(shown.find(".firmware-stub").exists()).toBe(false);
    expect(shown.find(".screen-picture.waiting").exists()).toBe(true);
    // It keeps this one.
    known(everything());
    await flushPromises();
    expect(vi.mocked(sharedFaces)).toHaveBeenCalledTimes(1);
    expect(shown.find(".last").exists()).toBe(true);
    // Kept in this browser too, for the next visit.
    expect(vi.mocked(storeFaces)).toHaveBeenCalledWith([expect.objectContaining({ glass: "overview" })]);
    shown.unmount();
  });

  it("stands at once as it was kept, and is drawn again as it is now while it is in sight", async () => {
    // The app's picture is of the day another browser drew it: a lamp that was on then.
    vi.mocked(sharedNames).mockResolvedValue(everything());
    vi.mocked(sharedFaces).mockImplementation(async (_glass, keys) => keys.map(theirs));
    vi.mocked(keepFace).mockImplementation(async (glass: string, key: string) => theirs(key));
    const shown = picture(layoutOf("light.lamp"));
    await vi.waitFor(() => expect(shown.find(".last").exists()).toBe(true));
    const kept = shown.findComponent({ name: "CanvasPicture" }).props("source");
    expect(kept).toBeInstanceOf(HTMLCanvasElement);
    // The firmware starts behind it, and the kept picture stays while it draws its first frames.
    await vi.waitFor(() => expect(shown.find(".firmware-stub").exists()).toBe(true));
    const live = shown.findComponent({ name: "FirmwarePreview" }), fresh = document.createElement("canvas");
    live.vm.$emit("ready", fresh); await flushPromises();
    expect(shown.findComponent({ name: "CanvasPicture" }).props("source")).toBe(kept);
    // The page stands still: the picture is the one of now, kept for the next visit, and the firmware is let go of.
    live.vm.$emit("rested"); await flushPromises();
    expect(shown.findComponent({ name: "CanvasPicture" }).props("source")).toBe(fresh);
    expect(vi.mocked(keepFace)).toHaveBeenCalledTimes(1);
    expect(shown.find(".firmware-stub").exists()).toBe(false);
    shown.unmount();
    // Come back to within the minute, it is not drawn again.
    const again = picture(layoutOf("light.lamp"));
    await vi.waitFor(() => expect(again.find(".last").exists()).toBe(true));
    await flushPromises(); await new Promise((turn) => setTimeout(turn, 600)); await flushPromises();
    expect(again.find(".firmware-stub").exists()).toBe(false);
    again.unmount();
  });

  it("takes no turn once it has left the page, so the screens after it are still drawn", async () => {
    vi.mocked(sharedNames).mockResolvedValue(everything());
    vi.mocked(sharedFaces).mockImplementation(async (_glass, keys) => keys.map(theirs));
    // Three screens shown and left at once, as when a screen is opened from the overview: each was waiting to be drawn
    // again, and two firmwares draw at a time.
    for (const entity of ["light.a", "light.b", "light.c"]) {
      const left = picture(layoutOf(entity));
      await vi.waitFor(() => expect(left.find(".last").exists()).toBe(true));
      left.unmount();
    }
    await new Promise((turn) => setTimeout(turn, 600));
    // The next one gets its turn.
    const shown = picture(layoutOf("light.lamp"));
    await vi.waitFor(() => expect(shown.find(".firmware-stub").exists()).toBe(true), { timeout: 2000 });
    shown.unmount();
  });

  it("is not drawn while it is out of sight", async () => {
    inSight().see(false);
    vi.mocked(sharedNames).mockResolvedValue(everything());
    vi.mocked(sharedFaces).mockImplementation(async (_glass, keys) => keys.map(theirs));
    const shown = picture(layoutOf("light.lamp"));
    await vi.waitFor(() => expect(shown.find(".last").exists()).toBe(true));
    await flushPromises(); await new Promise((turn) => setTimeout(turn, 600)); await flushPromises();
    expect(shown.find(".firmware-stub").exists()).toBe(false);
    shown.unmount();
  });

  it("is drawn here when the app has none, and handed to the app once the page stands still", async () => {
    vi.mocked(sharedNames).mockResolvedValue(new Set());
    vi.mocked(keepFace).mockImplementation(async (glass: string, key: string) => theirs(key));
    const shown = picture(layoutOf("light.lamp"));
    await vi.waitFor(() => expect(shown.find(".firmware-stub").exists()).toBe(true));
    expect(vi.mocked(sharedFaces)).not.toHaveBeenCalled();
    const live = shown.findComponent({ name: "FirmwarePreview" });
    live.vm.$emit("ready", document.createElement("canvas")); await flushPromises();
    // The first frame is not the page yet (a cover may still come): that one is not handed in.
    expect(vi.mocked(shareFace)).not.toHaveBeenCalled();
    live.vm.$emit("rested"); await flushPromises();
    expect(vi.mocked(shareFace)).toHaveBeenCalledTimes(1);
    expect(faceName(vi.mocked(shareFace).mock.calls[0]![0].key)).toHaveLength(16);
    shown.unmount();
  });

  it("never leaves the browser, and is never asked of the app, when the page shows a camera", async () => {
    vi.mocked(sharedNames).mockResolvedValue(everything());
    vi.mocked(keepFace).mockImplementation(async (glass: string, key: string) => theirs(key));
    for (const entity of ["camera.door", "image.map"]) {
      const shown = picture(layoutOf(entity));
      await vi.waitFor(() => expect(shown.find(".firmware-stub").exists()).toBe(true));
      const live = shown.findComponent({ name: "FirmwarePreview" });
      live.vm.$emit("ready", document.createElement("canvas")); await flushPromises();
      live.vm.$emit("rested"); await flushPromises();
      shown.unmount();
    }
    expect(vi.mocked(sharedFaces)).not.toHaveBeenCalled();
    expect(vi.mocked(shareFace)).not.toHaveBeenCalled();
    // It is kept in this browser, as ever.
    expect(vi.mocked(keepFace)).toHaveBeenCalled();
  });
});
