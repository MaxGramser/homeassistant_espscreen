// The app draws the editor's tiles where this browser cannot (docs/EMULATOR_ARCHITECTURE.md, "Who draws"): when that is
// (stores/who-draws.ts), what is asked of the app and what becomes of its answer (components/AppPreview.vue), and that the
// editor takes the one for the other without noticing. The app's side is tests/test_face_drawer.py, and that both draw the
// same web/wasm/test_app_draws.mjs.
import { flushPromises, mount, type VueWrapper } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { nextTick } from "vue";
import AppPreview from "../src/components/AppPreview.vue";
import DevicePage from "../src/components/DevicePage.vue";
import FirstDrawing from "../src/components/FirstDrawing.vue";
import GlassFaces from "../src/components/GlassFaces.vue";
import { send } from "../src/api";
import { t } from "../src/i18n";
import { useTileAsk } from "../src/composables/useTileAsk";
import { useDocumentStore } from "../src/stores/document";
import { useFacesStore, type Face, type Shot } from "../src/stores/faces";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useWhoDrawsStore } from "../src/stores/who-draws";
import type { PageLayout, Screen } from "../src/types";
import { setHidden } from "./helpers/browser";
import { loadLayout } from "./helpers/fixtures";
import { glassWith } from "./helpers/firmware";
import { freshPinia } from "./helpers/pinia";

vi.mock("../src/api", async (actual) => ({ ...(await actual<typeof import("../src/api")>()), send: vi.fn(), api: vi.fn(), getJson: vi.fn(async () => []) }));
vi.mock("../src/wasm/firmware_preview.js", () => ({ default: vi.fn(() => Promise.reject(new Error("out of memory"))) }));
vi.mock("../src/wasm/firmware_preview_lite.js", () => ({ default: vi.fn(() => Promise.reject(new Error("out of memory"))) }));
// A picture is its own text here: what it says is how wide it is.
vi.mock("../src/model/pixels", async (actual) => ({ ...(await actual<typeof import("../src/model/pixels")>()),
  pixelsOf: vi.fn(async (png: string) => ({ width: Number(png), height: 10, data: new Uint8ClampedArray(4) })), cut: vi.fn((_frame, _place, canvas) => canvas),
  without: vi.fn((frame) => frame) }));

const ONE = "00000000000000aa", TWO = "00000000000000bb";
const page = (id: string, tiles: unknown[] = []) => ({ id, navigation: { excludeFromPagination: false }, topbar: { leading: [], title: { source: "screen" }, trailing: [] }, tiles });
const layout = (title = "Hall"): PageLayout => ({ title, homePageId: TWO, pages: [page(ONE), page(TWO)] }) as unknown as PageLayout;
const screen = { id: "text.hall", name: "Hall", online: true, shape: { board: "guition", width: 480, height: 480, columns: 2, rows: 3, dpi: 170, look: "standard" } } as unknown as Screen;
const card = (slot: number, more = {}) => ({ i: slot, slot, x: 10, y: 60, w: 100, h: 100, r: 16, plugin: false, n: 1, ...more });
const drawn = (...pages: [looks: number, cards?: object[], sent?: boolean][]) => ({ pages: pages.map(([looks, cards = [], sent = true], at) => ({ at, looks, glass: 7, cards, ...(sent ? { png: String(looks) } : {}) })),
  waits: pages.some(([, cards]) => cards?.some((one: any) => one.wait)) });
const asked = () => vi.mocked(send).mock.calls.filter(([path]) => path === "firmware-preview/draw").map(([, , body]) => body as Record<string, any>);

let wrapper: VueWrapper | undefined;
beforeEach(() => {
  vi.useFakeTimers();
  localStorage.clear();
  vi.mocked(send).mockReset();
  useInventoryStore().inventory = { screens: [], entities: [], language: { effective: "nl" } } as any;
  vi.stubGlobal("WebAssembly", { compile: vi.fn(async () => ({})), instantiate: vi.fn(async () => ({})) });
  vi.stubGlobal("DecompressionStream", class {});
});
afterEach(() => { wrapper?.unmount(); wrapper = undefined; setHidden(false); vi.useRealTimers(); vi.unstubAllGlobals(); });
const pass = async (ms: number) => { await flushPromises(); for (let at = 0; at < ms; at += 50) { await vi.advanceTimersByTimeAsync(50); await flushPromises(); } };

describe("who draws", () => {
  it("is this browser, unless it cannot or somebody asks for the app", () => {
    expect(useWhoDrawsStore().byApp).toBe(false);
    useWhoDrawsStore().asked = true;
    expect([useWhoDrawsStore().byApp, localStorage.getItem("esp-screens.app-draws")]).toEqual([true, "1"]);
    // Of this browser alone, and after a reload as well.
    freshPinia();
    expect(useWhoDrawsStore().byApp).toBe(true);
    localStorage.clear();
    // An iPad before iPadOS 16.4 runs WebAssembly, and cannot unpack the files.
    vi.stubGlobal("DecompressionStream", undefined);
    freshPinia();
    expect([useWhoDrawsStore().able, useWhoDrawsStore().byApp]).toEqual([false, true]);
  });

  it("becomes the app when the firmware ends here twice in a while, not when it ended once an hour ago", () => {
    const who = useWhoDrawsStore();
    who.browserEnded(0);
    who.browserEnded(3600_000);
    expect(who.byApp).toBe(false);
    who.browserEnded(3600_000 + 60_000);
    expect(who.byApp).toBe(true);
  });

  it("is this browser again while the app cannot, and the app once more after a while", async () => {
    const who = useWhoDrawsStore();
    who.asked = true;
    who.appCannot();
    expect(who.byApp).toBe(false);
    await pass(60_000);
    expect(who.byApp).toBe(true);
    // A browser that cannot has nobody else to ask: the tiles stand with their names meanwhile (first-drawing.ts).
    vi.stubGlobal("WebAssembly", undefined);
    freshPinia();
    useWhoDrawsStore().appCannot();
    expect(useWhoDrawsStore().byApp).toBe(true);
  });
});

describe("a layout drawn by the app", () => {
  const preview = (props = {}) => mount(AppPreview, { props: { glass: glassWith({ pluginsOf: screen, columns: 2, rows: 3, values: { page_buttons: true, clock_24h: true } }), layout: layout(), manual: true, ...props } });
  const capture = (at: number) => (wrapper!.vm as unknown as { capture(page: number): Shot | null }).capture(at);

  it("is asked for with everything its picture depends on, and handed on page by page", async () => {
    vi.mocked(send).mockResolvedValue(drawn([100, [card(0)]], [200]));
    wrapper = preview({ examples: [4] });
    expect(capture(0)).toBeNull();
    await pass(50);
    expect(asked()).toHaveLength(1);
    expect(asked()[0]).toMatchObject({ shape: { width: 480, height: 480, columns: 2, rows: 3, board: "guition" }, layout: { title: "Hall" }, cards: true, examples: [4], language: "nl",
      glass: { profile: "guition", dpi: 170, inks: 0, pictures: true, dark: false }, settings: { name: "Hall", values: { page_buttons: true } }, have: [0, 0], patient: false });
    // The clock's way comes with the pages (wasm/session.ts settingsOf), and no plugin is named where none runs.
    expect(asked()[0]!.settings.values).not.toHaveProperty("clock_24h");
    expect(asked()[0]).not.toHaveProperty("plugins");
    expect([capture(0)!.cards, capture(0)!.glass(), capture(0)!.frame().width, capture(1)!.frame().width]).toEqual([[card(0)], 7, 100, 200]);
    expect(capture(2)).toBeNull();
    expect(wrapper.emitted("synced")).toHaveLength(1);
  });

  it("asks the app to draw a round glass with its shape", async () => {
    vi.mocked(send).mockResolvedValue(drawn([100]));
    wrapper = preview({ glass: glassWith({ form: "round" }) });
    await pass(50);
    expect(asked()[0]).toMatchObject({ glass: { form: "round" } });
  });

  it("is asked again for what its tiles read now, and only what changed is sent", async () => {
    vi.mocked(send).mockResolvedValueOnce(drawn([100], [200])).mockResolvedValue(drawn([101], [200, [], false]));
    wrapper = preview();
    await pass(15_100);
    expect(asked()).toHaveLength(2);
    expect(asked()[1]!.have).toEqual([100, 200]);
    expect([capture(0)!.frame().width, capture(1)!.frame().width]).toEqual([101, 200]);
    // A tab nobody looks at asks nothing, and at once when it is looked at again.
    setHidden(true);
    await pass(60_000);
    expect(asked()).toHaveLength(2);
    setHidden(false);
    await pass(50);
    expect(asked()).toHaveLength(3);
  });

  it("comes at once as it stands, and then with the pictures its cards wait for", async () => {
    vi.mocked(send).mockResolvedValueOnce(drawn([100, [card(0, { wait: true })]], [200])).mockResolvedValue(drawn([150, [card(0)]], [200, [], false]));
    wrapper = preview();
    await pass(100);
    expect(asked().map((body) => body.patient)).toEqual([false, true]);
    expect([capture(0)!.frame().width, capture(0)!.cards[0]!.wait]).toEqual([150, undefined]);
    await pass(15_000);
    expect(asked().at(-1)!.patient).toBe(false);
  });

  it("is the layout that is asked for now: an answer of the one before is dropped", async () => {
    let first: (value: unknown) => void = () => {};
    vi.mocked(send).mockImplementationOnce(() => new Promise((answer) => { first = answer as typeof first; }) as any).mockResolvedValue(drawn([300], [400]));
    wrapper = preview();
    await pass(50);
    const next = layout("Kitchen");
    await wrapper.setProps({ layout: next });
    expect(capture(0)).toBeNull();
    await pass(100);
    first(drawn([100], [200]));
    await pass(50);
    expect(capture(0)!.frame().width).toBe(300);
    expect(wrapper.emitted("synced")!.map(([, of]) => (of as PageLayout).title)).toEqual(["Kitchen"]);
  });

  it("waits while the app fetches what it draws with, and says when it cannot", async () => {
    const who = useWhoDrawsStore();
    vi.mocked(send).mockResolvedValueOnce({ state: "preparing", percent: 0 }).mockResolvedValueOnce({ state: "preparing", percent: 40 }).mockResolvedValueOnce(drawn([100], [200]))
      .mockResolvedValue({ state: "unable", why: "180 MB of memory is free, 400 MB is needed" });
    wrapper = preview();
    await pass(1100);
    expect([asked().length, who.preparing]).toEqual([2, 40]);
    await pass(1000);
    expect([who.preparing, capture(0)!.frame().width]).toEqual([null, 100]);
    await pass(15_000);
    expect(wrapper.emitted("failed")).toEqual([["The app cannot draw: 180 MB of memory is free, 400 MB is needed", true]]);
  });

  it("asks again when an answer did not come, and tells which tiles no layout takes", async () => {
    vi.mocked(send).mockRejectedValueOnce(new Error("502 Bad Gateway")).mockResolvedValue({ refused: { 3: "no such entity" } });
    wrapper = preview();
    await pass(100);
    expect(wrapper.emitted("failed")).toEqual([["502 Bad Gateway", false]]);
    await pass(10_000);
    expect(wrapper.emitted("refused")).toEqual([[{ 3: "no such entity" }]]);
  });

  it("is the home page alone for the overview: a picture at once, and a word when nothing in it waits any more", async () => {
    vi.mocked(send).mockResolvedValueOnce({ pages: [{ at: 1, looks: 200, glass: 7, cards: [card(6, { wait: true })], png: "200" }], waits: true })
      .mockResolvedValue({ pages: [{ at: 1, looks: 250, glass: 7, cards: [card(6)], png: "250" }], waits: false });
    wrapper = preview({ manual: false });
    await pass(20);
    expect(asked()[0]).toMatchObject({ only: 1 });
    expect(asked()[0]).not.toHaveProperty("cards");
    await pass(200);
    expect([wrapper.emitted("ready")!.length, wrapper.emitted("rested")!.length, asked().length]).toEqual([1, 1, 2]);
    await pass(60_000);
    expect(asked()).toHaveLength(2);
  });
});

describe("the editor, whoever draws", () => {
  // The open screen with a lamp on it.
  const open = () => {
    useInventoryStore().inventory = { screens: [screen], entities: [], language: { effective: "en" } } as any;
    useScreenStore().selected = screen.id;
    const doc = useDocumentStore();
    doc.document = { title: "Hall", homePageId: ONE, pages: [page(ONE, [{ id: "00000000000000c1", content: { kind: "entity", entityId: "light.a" }, interaction: {}, appearance: { label: "" }, placement: { row: 0, column: 0, columns: 1, rows: 1 } }])] } as any;
    doc.documentGrid = { columns: 2, rows: 3 };
    wrapper = mount(GlassFaces, { attachTo: document.body });
    const faces = useFacesStore(), ask = useTileAsk()(doc.layout!.tiles[0]!, true)!, key = faces.keyOf(ask);
    faces.ask(ask);
    faces.stands("sight", key, true);
    return { faces, key };
  };

  it("has the app draw when the firmware will not stay in this browser, and shows its cards as its own", async () => {
    vi.spyOn(console, "warn").mockImplementation(() => {});
    vi.mocked(send).mockImplementation(async (path) => (path === "firmware-preview/draw" ? drawn([100, [card(0)]]) : { revision: "r1", configuration: [], values: [] }) as any);
    const { faces, key } = open(), who = useWhoDrawsStore();
    await pass(1000);
    expect(who.byApp).toBe(false);
    await pass(8000);
    expect(who.byApp).toBe(true);
    expect(faces.of(key)).toMatchObject({ width: 100, kept: false });
    expect(faces.pages.has(ONE)).toBe(true);
    expect(faces.stopped).toBe(false);
  });

  it("draws by the app from the start where somebody asked for it, and by itself again when that is taken back", async () => {
    vi.spyOn(console, "warn").mockImplementation(() => {});
    localStorage.setItem("esp-screens.app-draws", "1");
    vi.mocked(send).mockImplementation(async (path) => (path === "firmware-preview/draw" ? drawn([100, [card(0)]]) : { revision: "r1", configuration: [], values: [] }) as any);
    const { faces, key } = open();
    await pass(500);
    expect(faces.of(key)).toBeDefined();
    expect(vi.mocked(send).mock.calls.map(([path]) => path)).not.toContain("firmware-preview");
    const before = asked().length;
    useWhoDrawsStore().asked = false;
    await pass(300);
    expect(wrapper!.findComponent(AppPreview).exists()).toBe(false);
    await pass(1000);
    expect(asked()).toHaveLength(before);
  });

  it("says once what the app fetches the first time, and how far it is", async () => {
    localStorage.setItem("esp-screens.app-draws", "1");
    vi.mocked(send).mockImplementation(async (path) => (path === "firmware-preview/draw" ? { state: "preparing", percent: 40 } : {}) as any);
    const { faces } = open(), said = mount(FirstDrawing);
    faces.localRead = true;
    await pass(1200);
    expect(said.text()).toContain(t("editor.first_drawing.preparing", { percent: 36 }));
    said.unmount();
  });
});

describe("a page that is being updated", () => {
  it("says so at the edge of its glass while its cards are those of the last visit, once that takes more than a blink", async () => {
    loadLayout({ title: "Hall", pages: 2, tiles: [{ entity: "light.a", name: "", slot: 0 }, { entity: "light.b", name: "", slot: 6 }] } as any);
    const faces = useFacesStore(), doc = useDocumentStore(), askOf = useTileAsk();
    await faces.drawFor("text.hall:glass");
    const keys = doc.layout!.tiles.map((tile) => faces.keyOf(askOf(tile, true)!));
    const face = (kept: boolean) => ({ canvas: document.createElement("canvas"), width: 100, height: 100, columns: 1, rows: 1, stamp: 1, kept, parts: {} }) as Face;
    faces.faces.set(keys[0]!, face(true)); faces.faces.set(keys[1]!, face(false));
    const entries = doc.layout!.tiles.map((tile) => ({ tile, slot: tile.slot })), props = { entries, pages: 2, moving: null };
    const [first, second] = [0, 1].map((at) => mount(DevicePage, { props: { page: at, ...props } }));
    const says = (view: VueWrapper) => view.find(".page-updating").exists();
    await pass(300);
    expect([says(first!), says(second!)]).toEqual([false, false]);
    await pass(400);
    expect([says(first!), says(second!)]).toEqual([true, false]);
    expect(first!.find(".page-updating").text()).toBe(t("editor.page.updating"));
    expect(first!.find(".page-updating").attributes("title")).toBe(t("editor.page.updating_hint"));
    // Drawn anew: gone at once.
    faces.faces.set(keys[0]!, face(false));
    await nextTick();
    await pass(50);
    expect(first!.find(".page-updating:not(.page-updating-leave-active)").exists()).toBe(false);
    first!.unmount(); second!.unmount();
  });
});
