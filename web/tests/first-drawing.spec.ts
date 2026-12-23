// The first time a browser shows a screen is said once, with how far it is (stores/first-drawing.ts,
// components/FirstDrawing.vue): not by a page full of spinners. A visit whose pictures are there says nothing.
import { mount } from "@vue/test-utils";
import { nextTick } from "vue";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import FirstDrawing from "../src/components/FirstDrawing.vue";
import { arrival, arriving } from "../src/model/arrival";
import { t } from "../src/i18n";
import { useFacesStore, type FaceAsk } from "../src/stores/faces";
import { useFirstDrawingStore } from "../src/stores/first-drawing";
import { useUiStore } from "../src/stores/ui";

const tile = (n: number): FaceAsk => ({ tile: { id: `t${n}`, entity: `light.l${n}`, name: "", slot: n, options: {} }, columns: 1, rows: 1, example: false, by: "firmware:x" });
const face = () => ({ canvas: document.createElement("canvas"), width: 1, height: 1, columns: 1, rows: 1, stamp: 1, kept: false, parts: {} });
// What the browser kept of this glass is looked up: nothing, unless a test says otherwise.
const open = (faces: ReturnType<typeof useFacesStore>) => { faces.glass = "hall:480x480"; faces.localRead = true; };
const pass = async (ms: number) => { await vi.advanceTimersByTimeAsync(ms); await nextTick(); };

beforeEach(() => { vi.useFakeTimers(); arrival.got = arrival.whole = 0; });
afterEach(() => { vi.useRealTimers(); });

describe("the first time a screen is drawn", () => {
  it("is said for its tiles, with how far the files are, until all of them stand", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore(), shown = mount(FirstDrawing, { global: { stubs: { Transition: false } } });
    open(faces);
    const keys = [1, 2, 3].map((n) => faces.ask(tile(n)).key), file = arriving(1000);
    await pass(300);
    // Not yet: most visits are over before this.
    expect([first.busy, first.shown]).toEqual([true, false]);
    file.came(500);
    await pass(400);
    expect(shown.text()).toContain(t("editor.first_drawing.tiles"));
    expect(shown.text()).toContain(t("editor.first_drawing.fetching", { percent: 45 }));
    expect(shown.find("[role=progressbar]").attributes("aria-valuenow")).toBe("45");
    file.came(500); file.done();
    await pass(0);
    expect(shown.text()).toContain(t("editor.first_drawing.drawing_tiles"));
    expect(first.percent).toBe(90);
    for (const key of keys) faces.faces.set(key, face());
    await pass(2000);
    expect([first.busy, first.shown]).toEqual([false, false]);
    shown.unmount();
  });

  it("says nothing where a picture of an earlier visit stands, nor for a tile that is added", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore();
    open(faces);
    const { key } = faces.ask(tile(1));
    faces.faces.set(key, face());
    await pass(2000);
    expect([first.busy, first.shown]).toEqual([false, false]);
    faces.ask(tile(2));
    await pass(2000);
    expect([first.busy, first.shown]).toEqual([false, false]);
  });

  it("says nothing while the pictures of an earlier visit are looked up, however long that takes", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore();
    faces.glass = "hall:480x480";
    const { key } = faces.ask(tile(1));
    await pass(1400);
    expect(first.busy).toBe(false);
    // It is there, and is being read.
    faces.reading.add(key); faces.localRead = true; faces.looks += 1;
    await pass(1400);
    expect(first.busy).toBe(false);
    faces.reading.delete(key); faces.faces.set(key, face()); faces.looks += 1;
    await pass(2000);
    expect([first.busy, first.shown]).toEqual([false, false]);
  });

  it("says nothing when it is over in a moment", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore();
    open(faces);
    const { key } = faces.ask(tile(1));
    await pass(400);
    faces.faces.set(key, face());
    await pass(3000);
    expect([first.busy, first.shown]).toEqual([false, false]);
  });

  it("never goes back, and ends when a tile stays away that the app refuses", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore();
    open(faces);
    const [one] = [1, 2].map((n) => faces.ask(tile(n)).key), file = arriving(1000);
    file.came(800);
    await pass(700);
    expect(first.percent).toBe(72);
    const more = arriving(1000);
    await pass(0);
    expect(first.percent).toBe(72);
    file.done(); more.done();
    faces.faces.set(one!, face());
    await pass(5000);
    expect(first.shown).toBe(true);
    await pass(5000);
    expect([first.busy, first.shown]).toEqual([false, false]);
  });

  it("says that it is tried again when the firmware ended, and is another first time in another place", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore(), shown = mount(FirstDrawing);
    const hall = Symbol("hall"), attic = Symbol("attic");
    first.screen(hall, false); first.screen(attic, false);
    await pass(700);
    expect(shown.text()).toContain(t("editor.first_drawing.screens"));
    first.screen(hall, null); first.screen(attic, null);
    open(faces);
    faces.ask(tile(1));
    await pass(100);
    expect(first.shown).toBe(false);
    await pass(700);
    expect(shown.text()).toContain(t("editor.first_drawing.tiles"));
    faces.stopped = true;
    await pass(0);
    expect(shown.text()).toContain(t("editor.first_drawing.again"));
    shown.unmount();
  });
});

describe("a firmware that never comes", () => {
  it("is said for a few seconds and then out of the way, whatever is tried again, until something is drawn", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore();
    open(faces);
    const { key } = faces.ask(tile(1));
    await pass(700);
    expect(first.shown).toBe(true);
    faces.stopped = true;
    await pass(3000);
    expect(first.shown).toBe(true);
    // Tried again in between: that does not begin the few seconds anew.
    faces.stopped = false; await pass(500); faces.stopped = true;
    await pass(5000);
    expect([first.busy, first.shown, first.without]).toEqual([false, false, true]);
    // Another tile is put down, the firmware is tried again: nothing is said over the page a second time.
    faces.ask(tile(2));
    faces.stopped = false; await pass(5000); faces.stopped = true; await pass(5000);
    expect([first.shown, first.without]).toEqual([false, true]);
    // It came after all.
    faces.stopped = false; faces.faces.set(key, face());
    await pass(100);
    expect(first.without).toBe(false);
  });
});

describe("a first time that comes no nearer", () => {
  it("ends after twenty seconds without anything new, and says why once", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore(), ui = useUiStore();
    open(faces);
    const { key } = faces.ask(tile(1));
    faces.trouble = "Two tiles stand in one place";
    await pass(19000);
    expect([first.shown, first.without, ui.notice]).toEqual([true, false, null]);
    await pass(2500);
    expect([first.busy, first.shown, first.without]).toEqual([false, false, true]);
    expect(ui.notice?.message).toBe(t("editor.first_drawing.without", { reason: "Two tiles stand in one place" }));
    ui.dismissToast();
    await pass(120000);
    expect([first.shown, ui.notice]).toEqual([false, null]);
    faces.faces.set(key, face());
    await pass(100);
    expect(first.without).toBe(false);
  });

  it("says that no answer came where nothing said why", async () => {
    const faces = useFacesStore(), ui = useUiStore();
    useFirstDrawingStore();
    open(faces);
    faces.ask(tile(1));
    await pass(20500);
    expect(ui.notice?.message).toBe(t("editor.first_drawing.without", { reason: t("editor.api.no_answer") }));
  });

  it("goes on for as long as the files come in, however slowly", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore();
    open(faces);
    faces.ask(tile(1));
    const file = arriving(1000);
    for (let n = 0; n < 8; n += 1) { file.came(100); await pass(10000); }
    expect([first.shown, first.without]).toEqual([true, false]);
    await pass(11000);
    expect([first.shown, first.without]).toEqual([false, true]);
    file.done();
  });

  it("does not count the time the Preview stands in front of the pages", async () => {
    const faces = useFacesStore(), first = useFirstDrawingStore(), ui = useUiStore();
    open(faces);
    faces.ask(tile(1));
    ui.previewOpen = true;
    await pass(60000);
    expect(first.without).toBe(false);
    ui.previewOpen = false;
    await pass(20500);
    expect(first.without).toBe(true);
  });
});

describe("the files on their way", () => {
  it("count from the start again for a file that did not come", () => {
    const one = arriving(100), two = arriving(300);
    one.came(90); two.came(150);
    one.lost();
    expect({ ...arrival }).toEqual({ got: 150, whole: 300 });
    const again = arriving(100);
    expect({ ...arrival }).toEqual({ got: 150, whole: 400 });
    again.done(); two.done();
  });

  it("count each byte once, also of a file that is larger than was said", () => {
    const one = arriving(100), two = arriving(300);
    one.came(250); two.came(50);
    expect({ ...arrival }).toEqual({ got: 150, whole: 400 });
    two.done(); one.done();
    expect({ ...arrival }).toEqual({ got: 400, whole: 400 });
    // What is asked for after all of it came starts anew.
    const next = arriving(10);
    expect({ ...arrival }).toEqual({ got: 0, whole: 10 });
    next.done();
  });
});
