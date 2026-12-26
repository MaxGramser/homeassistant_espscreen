// The screensaver clock's faces (module clock_faces): offered only where the board has them, a face picked from small
// pictures of the glass, and its look, numerals and seconds hand. Glass takes twelve numerals only on glass about as
// wide as it is tall, and the faces that show the time alone leave the temperature out.
import { flushPromises, mount } from "@vue/test-utils";
import { nextTick } from "vue";
import { beforeEach, describe, expect, it, vi } from "vitest";
import SaverClock from "../src/components/SaverClock.vue";
import { LIBRARY_FACES, facesOn, minuteHandOf, twelveFits } from "../src/model/clock-faces";
import type { Inventory, ScreensaverView } from "../src/types";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useScreensaverStore } from "../src/stores/screensaver";
import { useUiStore } from "../src/stores/ui";
import { inSight } from "./helpers/browser";
import type { SaverPacket } from "../src/wasm/saver";

// What the firmware is told to draw (wasm/saver.ts): the last message of the large picture, and of each face's small one.
const { drawSaver } = vi.hoisted(() => ({ drawSaver: vi.fn(async (_room: unknown, _packet: SaverPacket) => true) }));
vi.mock("../src/wasm/saver", () => ({ drawSaver }));
const drawnFace = (face: string, seconds: number) => drawSaver.mock.calls.map(([, packet]) => packet.cf as Record<string, unknown> | undefined)
  .filter((cf) => cf?.f === face && cf.s === seconds).at(-1);

const saver = (patch: Partial<ScreensaverView> = {}): ScreensaverView => ({
  show: true, media: "", more: [], camera: "", order: ["media", "camera", "clock"], off: [], weather: "auto", items: [],
  ready: true, pictures: true, standby: true, faces: true, ...patch,
});
function screen(width: number, height: number, patch: Partial<ScreensaverView> = {}, inks = 0) {
  useInventoryStore().inventory = {
    screens: [{ id: "hall", name: "Hall", virtual: true, shape: { width, height, columns: 2, rows: 3, dpi: 170, look: "standard", ...(inks ? { inks } : {}) }, screensaver: saver(patch) }],
    entities: [{ id: "weather.home", name: "Home" }], builtin: [], header: { max_items: 6, builtin: [] },
  } as unknown as Inventory;
  useScreenStore().selected = "hall";
}
beforeEach(() => {
  vi.stubGlobal("fetch", vi.fn(() => Promise.reject(new Error("offline"))));
  useUiStore().tab = "settings";
  drawSaver.mockClear();
  inSight();
});

describe("the clock's faces", () => {
  it("are offered only on a board with their module", async () => {
    screen(480, 480, { faces: false, face: "glass" });
    const wrapper = mount(SaverClock, { props: { index: -1 } });
    expect(wrapper.find("#saver-faces").exists()).toBe(false);
    // A face saved for it still shows the digital clock there, as the screen does.
    expect(useScreensaverStore().face).toBe("digital");
    await flushPromises();
    expect(drawSaver.mock.calls.map(([, packet]) => packet)).toEqual([{ op: "saver", k: "clock" }]);
  });

  it("picks a face from its picture and shows its options", async () => {
    screen(480, 480);
    const wrapper = mount(SaverClock, { props: { index: -1 } });
    expect(wrapper.findAll(".face-pick").map((b) => b.attributes("data-face"))).toEqual(["digital", "glass", "classic", "bauhaus", ...LIBRARY_FACES]);
    expect(wrapper.find("#saver-weather").exists()).toBe(true);
    await wrapper.find('.face-pick[data-face="glass"]').trigger("click");
    await flushPromises();
    expect(useScreenStore().currentScreen!.screensaver!.face).toBe("glass");
    // The firmware draws it as it is set up, and every face to choose from by the time alone.
    expect(drawnFace("glass", 1)).toEqual({ f: "glass", n: 4, s: 1, m: 1, l: "dark" });
    for (const face of LIBRARY_FACES) expect(drawnFace(face, 0)).toMatchObject({ f: face, m: 1 });
    // Glass shows the time alone: no temperature to choose, its numerals and the seconds hand instead.
    expect(wrapper.find("#saver-weather").exists()).toBe(false);
    expect(wrapper.text()).toContain("Numbers");
    expect(wrapper.text()).toContain("Seconds hand");
  });

  it("has its minute hand, or its hour hand alone as a screen of e-paper starts with", async () => {
    // What is chosen holds; where nothing is, none on e-paper and one on every other glass.
    expect([minuteHandOf(undefined, false), minuteHandOf(null, true), minuteHandOf(true, true), minuteHandOf(false, false)]).toEqual([true, false, true, false]);
    screen(480, 480, { face: "bauhaus" });
    const wrapper = mount(SaverClock, { props: { index: -1 } });
    const key = (id: string) => wrapper.find(`#${id} [role="switch"]`);
    expect(wrapper.text()).toContain("Minute hand");
    expect(useScreensaverStore().minuteHand).toBe(true);
    expect([key("saver-minute-hand").attributes("aria-checked"), key("saver-seconds").attributes("aria-checked")]).toEqual(["true", "true"]);
    await flushPromises();
    expect(drawnFace("bauhaus", 1)).toMatchObject({ m: 1 });
    await key("saver-minute-hand").trigger("click");
    await flushPromises();
    expect(useScreenStore().currentScreen!.screensaver!.minute_hand).toBe(false);
    // The hour hand alone: no seconds hand either, and its switch waits for the minute hand.
    expect(drawnFace("bauhaus", 0)).toMatchObject({ m: 0 });
    expect(key("saver-seconds").attributes("aria-checked")).toBe("false");
    expect(key("saver-seconds").attributes("disabled")).toBeDefined();
    expect(useScreenStore().currentScreen!.screensaver!.seconds ?? true).toBe(true);

    // A screen of e-paper that chose nothing starts without it, and gets it when asked.
    screen(800, 480, { face: "bauhaus" }, 2);
    const paper = mount(SaverClock, { props: { index: -1 } });
    expect(useScreensaverStore().minuteHand).toBe(false);
    await paper.find('#saver-minute-hand [role="switch"]').trigger("click");
    await nextTick();
    expect(useScreenStore().currentScreen!.screensaver!.minute_hand).toBe(true);
    await flushPromises();
    expect(drawnFace("bauhaus", 1)).toMatchObject({ m: 1 });
  });

  it("offers twelve numerals only on glass about as wide as it is tall", () => {
    expect(twelveFits(480, 480)).toBe(true);
    expect(twelveFits(720, 720)).toBe(true);
    expect(twelveFits(800, 480)).toBe(false);
    expect(twelveFits(480, 800)).toBe(false);
    screen(800, 480, { face: "glass", numerals: 12 });
    const wrapper = mount(SaverClock, { props: { index: -1 } });
    const numbers = wrapper.findAll(".seg button").map((b) => b.text());
    expect(numbers).toContain("4");
    expect(numbers).not.toContain("12");
  });
});

describe("the weather behind the clock", () => {
  it("is a face only where the board draws a sky", () => {
    expect(facesOn(true, true)).toEqual(["digital", "glass", "classic", "bauhaus", ...LIBRARY_FACES, "sky"]);
    expect(facesOn(true, false)).not.toContain("sky");
    expect(facesOn(false, false)).toEqual(["digital"]);
  });
});
