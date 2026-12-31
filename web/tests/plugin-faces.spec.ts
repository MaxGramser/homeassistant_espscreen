// Cards the firmware draws for the editor (docs/EMULATOR_ARCHITECTURE.md, "Plugins" and "The page editor's own cards").
// The preview loads the modules of the plugins a screen runs before it starts and starts each one; a preview its owner
// draws (`manual`) takes a step and hands out a page's cards; and the faces store keeps one picture per face, keyed by
// what is drawn, asked for while something shows it.
import { flushPromises, mount, type VueWrapper } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { defineComponent, h, nextTick } from "vue";
import FirmwarePreview from "../src/components/FirmwarePreview.vue";
import GlassFaces from "../src/components/GlassFaces.vue";
import createModule from "../src/wasm/firmware_preview.js";
import { api, getJson, send } from "../src/api";
import { useFirstDrawingStore } from "../src/stores/first-drawing";
import { useInventoryStore } from "../src/stores/inventory";
import { useUiStore } from "../src/stores/ui";
import { useDocumentStore } from "../src/stores/document";
import { faceOfCanvas, keptFaces, keptKeys, storeFaces } from "../src/model/face-cache";
import { faceName, forgetShared, sharedNames } from "../src/model/shared-faces";
import { faceKey, useFace, useFacesStore, type FaceAsk, type GlassCard } from "../src/stores/faces";
import { usePluginCodeStore } from "../src/stores/plugin-code";
import { PREVIEW_NUMBER } from "../src/wasm/plugin-abi";
import { usePluginsStore } from "../src/stores/plugins";
import { useTileAsk } from "../src/composables/useTileAsk";
import { useScreenStore } from "../src/stores/screen";
import type { Screen, Tile } from "../src/types";

import { glassWith, serveFirmware } from "./helpers/firmware";

vi.mock("../src/wasm/firmware_preview.js", () => ({ default: vi.fn() }));
vi.mock("../src/api", () => ({ api: vi.fn(), getJson: vi.fn(), send: vi.fn() }));
// The browser's keeping between visits is not this test's: nothing is kept, nothing comes back.
vi.mock("../src/model/face-cache", () => ({ keptKeys: vi.fn(() => Promise.resolve([])), keptFaces: vi.fn(() => Promise.resolve([])), faceOfCanvas: vi.fn(() => Promise.resolve(null)), storeFaces: vi.fn(() => Promise.resolve()), forgetOldFaces: vi.fn(() => Promise.resolve()) }));

const CARDS: GlassCard[] = [{ i: 0, slot: 0, x: 10, y: 60, w: 200, h: 100, r: 16, plugin: true, n: 1 }, { i: 1, slot: 2, x: 220, y: 60, w: 100, h: 100, r: 16, plugin: false, n: 1 }];
const bundle = () => ({ revision: "1111111111111111", configuration: [{ op: "begin" }, { op: "commit" }], values: [{ op: "state", i: 0, state: "ok" }] });
function response(name: string, _result?: unknown, _types?: unknown, args?: unknown[]): string | number {
  if (name === "preview_next_action" || name === "preview_next_image" || name === "preview_next_setting") return "";
  if (name === "preview_receive" && JSON.parse(String(args?.[0])).op === "hello") return "Session:2222222222222222";
  if (name === "preview_cards") return JSON.stringify(CARDS);
  if (name === "preview_plugin" || name === "preview_fonts") return 1;
  return "Synced";
}
let shown = 0;
const PAGE = "00000000000000aa", OTHER = "00000000000000bb";
const firmware = {
  HEAPU8: new Uint8Array(480 * 480 * 4),
  _preview_init: vi.fn(() => 1), _preview_time: vi.fn(), _preview_render: vi.fn(), _preview_frame: vi.fn(() => 0),
  _preview_image_buffer: vi.fn(() => 128), _preview_image_ready: vi.fn(() => 1), _preview_touch: vi.fn(), _preview_cancel: vi.fn(),
  _preview_dark: vi.fn(), _preview_glass: vi.fn(() => 7), _preview_keep_pages: vi.fn(), _preview_still: vi.fn(), _preview_settings: vi.fn(), _preview_page: vi.fn(() => shown), _preview_show: vi.fn((page: number) => { if (page > 3) return 0; shown = page; return 1; }),
  ccall: vi.fn(response), FS: { writeFile: vi.fn() }, loadDynamicLibrary: vi.fn(() => Promise.resolve(true)),
};
// A screen as the add-on lists it: its id, and the name of its ESPHome node, which is another word.
const hall = { id: "text.hall", node: "hall", name: "Hall", online: true } as unknown as Screen;
const INSTALLED = [{ id: "bus", version: "1.0.0", source: "index", state: "active" }, { id: "broken", version: "2.0.0", source: "index", state: "failed" }];
let wrapper: VueWrapper | undefined;
let doc: ReturnType<typeof useDocumentStore>;
let paint: Record<string, ReturnType<typeof vi.fn>>;

beforeEach(() => {
  shown = 0;
  vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout", "setInterval", "clearInterval"] });
  vi.clearAllMocks();
  forgetShared();
  firmware.ccall.mockImplementation(response);
  firmware.loadDynamicLibrary.mockImplementation(() => Promise.resolve(true));
  doc = useDocumentStore();
  doc.document = { title: "Hall", homePageId: PAGE, pages: [{ id: PAGE, navigation: { excludeFromPagination: false }, topbar: { leading: [], title: { source: "screen" }, trailing: [] }, tiles: [] }] } as any;
  useInventoryStore().inventory = { screens: [], entities: [], features: { plugins: true } } as any;
  // The add-on's plugins are in (api/plugins answered): what is installed, by the screen's id as the add-on writes it.
  usePluginsStore().installed = { "text.hall": INSTALLED } as any;
  usePluginsStore().loaded = true;
  vi.mocked(createModule).mockImplementation(() => Promise.resolve({ ...firmware } as any));
  serveFirmware();
  vi.mocked(send).mockResolvedValue(bundle());
  vi.mocked(getJson).mockResolvedValue([{ id: "bus", version: "1.0.0", url: "api/plugins/bus/module?abi=x&screen=text.hall&v=1.0.0" }]);
  vi.mocked(api).mockResolvedValue(new Response(new Uint8Array([0, 97, 115, 109])));
  vi.spyOn(window, "requestAnimationFrame").mockReturnValue(100);
  vi.spyOn(window, "cancelAnimationFrame").mockImplementation(() => {});
  paint = { getImageData: vi.fn(() => ({ data: [0, 0, 0, 255] })), fillRect: vi.fn(), putImageData: vi.fn(), clearRect: vi.fn(), save: vi.fn(), restore: vi.fn(), beginPath: vi.fn(), roundRect: vi.fn(), clip: vi.fn(), drawImage: vi.fn() };
  vi.spyOn(HTMLCanvasElement.prototype, "getContext").mockReturnValue(paint as any);
  vi.stubGlobal("ImageData", class { constructor(public data: Uint8ClampedArray, public width: number, public height: number) {} });
});
afterEach(async () => {
  wrapper?.unmount(); wrapper = undefined;
  document.body.replaceChildren();
  await useFacesStore().drawFor("");
  vi.restoreAllMocks(); vi.unstubAllGlobals(); vi.useRealTimers();
});

async function preview(extra: Record<string, unknown> = {}, pluginsOf?: Screen) {
  wrapper = mount(FirmwarePreview, { attachTo: document.body, props: { glass: glassWith({ pluginsOf }), ...extra } });
  await flushPromises();
  return wrapper;
}

describe("the plugins' own code in the preview", () => {
  it("is asked for once per screen and what it runs, never for a preview screen or a plugin whose build failed", async () => {
    const code = usePluginCodeStore();
    const first = await code.codeFor(hall), again = await code.codeFor(hall);
    expect(first.map((plugin) => plugin.id)).toEqual(["bus"]);
    expect(again).toBe(first);
    expect(vi.mocked(getJson)).toHaveBeenCalledTimes(1);
    expect(vi.mocked(getJson).mock.calls[0]![0]).toBe(`plugins/modules?abi=${PREVIEW_NUMBER}&screen=text.hall`);
    expect(vi.mocked(api)).toHaveBeenCalledWith("plugins/bus/module?abi=x&screen=text.hall&v=1.0.0");
    expect(await code.codeFor({ ...hall, id: "virtual.1", virtual: true } as Screen)).toEqual([]);
    expect(await code.codeFor({ ...hall, id: "text.attic", node: "attic" } as Screen)).toEqual([]);
    expect(await code.codeFor(undefined)).toEqual([]);
    expect(vi.mocked(getJson)).toHaveBeenCalledTimes(1);
  });

  it("reads what a screen runs by the screen's id, as the add-on lists it, never by its node's name", async () => {
    const code = usePluginCodeStore();
    expect(code.runsOn(hall)).toBe("bus@1.0.0");
    // A list under the node's name is no screen's: the editor showed placeholders at every home that way.
    usePluginsStore().installed = { hall: INSTALLED } as any;
    expect(code.runsOn(hall)).toBe("");
    expect(await code.codeFor(hall)).toEqual([]);
    expect(vi.mocked(getJson)).not.toHaveBeenCalled();
    expect(code.runsOn({ ...hall, virtual: true } as Screen)).toBe("");
    expect(code.runsOn(undefined)).toBe("");
  });

  it("waits for the add-on's plugins before it says what a screen runs, so a preview that starts with the page has its code", async () => {
    const plugins = usePluginsStore(), code = usePluginCodeStore();
    plugins.installed = {} as any;
    plugins.loaded = false;
    // The plugins store asks the add-on itself (api/plugins); its answer comes when this test says so.
    let answer: (value: Response) => void = () => {};
    const asks = vi.fn((_url: string) => new Promise<Response>((resolve) => { answer = resolve; }));
    vi.stubGlobal("fetch", asks);
    expect(code.runsOn(hall)).toBe("");
    const asked = code.codeFor(hall);
    await flushPromises();
    // Nothing is decided, and no module asked for, while the add-on has not said what is installed.
    expect(asks.mock.calls.map((call) => call[0])).toEqual(["api/plugins"]);
    expect(vi.mocked(getJson)).not.toHaveBeenCalled();
    answer(new Response(JSON.stringify({ plugins: [], installed: { "text.hall": INSTALLED } })));
    expect((await asked).map((plugin) => plugin.id)).toEqual(["bus"]);
    expect(code.runsOn(hall)).toBe("bus@1.0.0");
    expect(code.drawnBy(hall, "plugin:bus.next")).toBe(`bus@1.0.0#${PREVIEW_NUMBER}`);
    // Asked again, the plugins are not: one answer serves every preview of the page.
    await code.codeFor({ ...hall, id: "text.attic" } as Screen);
    expect(asks).toHaveBeenCalledTimes(1);
  });

  it("starts a preview without plugins' code when the add-on does not say what is installed", async () => {
    const plugins = usePluginsStore(), code = usePluginCodeStore();
    plugins.installed = {} as any;
    plugins.loaded = false;
    vi.stubGlobal("fetch", vi.fn(() => Promise.reject(new Error("offline"))));
    expect(await code.codeFor(hall)).toEqual([]);
    expect(vi.mocked(getJson)).not.toHaveBeenCalled();
  });

  it("says which tiles the firmware draws, and with what, once the add-on has answered", async () => {
    const code = usePluginCodeStore();
    expect(code.drawnBy(hall, "plugin:bus.next")).toBeNull();
    await code.codeFor(hall);
    // The plugin, its version and the preview's own number: a card another version drew is another card.
    expect(code.drawnBy(hall, "plugin:bus.next")).toBe(`bus@1.0.0#${PREVIEW_NUMBER}`);
    expect(code.drawnBy(hall, "plugin:tram.next")).toBeNull();
    expect(code.drawnBy(hall, "light.desk")).toBeNull();
    expect(code.drawnBy({ ...hall, id: "text.attic" } as Screen, "plugin:bus.next")).toBeNull();
    expect(code.drawnBy(undefined, "plugin:bus.next")).toBeNull();
  });

  it("is written into the firmware and started before the first frame, in the screens' language", async () => {
    useInventoryStore().inventory.language = { effective: "nl" } as any;
    await preview({}, hall);
    const made = await vi.mocked(createModule).mock.results[0]!.value;
    expect(made.FS.writeFile).toHaveBeenCalledWith("/plugin-bus.wasm", expect.any(Uint8Array));
    expect(firmware.loadDynamicLibrary).toHaveBeenCalledWith("/plugin-bus.wasm", { loadAsync: true, global: true, nodelete: true });
    const started = firmware.ccall.mock.calls.findIndex((call) => call[0] === "preview_plugin");
    expect(firmware.ccall.mock.calls[started]![3]).toEqual(["/plugin-bus.wasm", "bus", "nl"]);
    expect(firmware._preview_init.mock.invocationCallOrder[0]!).toBeLessThan(firmware.ccall.mock.invocationCallOrder[started]!);
    expect(firmware.ccall.mock.invocationCallOrder[started]!).toBeLessThan(firmware._preview_render.mock.invocationCallOrder[0]!);
  });

  it("makes no firmware for a preview that left while the plugins were awaited", async () => {
    // The overview's previews when the page opens on a screen: mounted for a moment, gone before the add-on answered.
    // The preview's script is loaded when the first firmware is made; here it is in already, so that what is counted
    // below is a firmware made or not, never a script still on its way.
    await import("../src/wasm/firmware_preview.js");
    const plugins = usePluginsStore();
    plugins.installed = {} as any;
    plugins.loaded = false;
    // The add-on's plugins answer when this test says so; the firmware's own binary is there at once.
    let answer: (value: Response) => void = () => {};
    vi.stubGlobal("fetch", vi.fn((url: string) => (url === "api/plugins" ? new Promise<Response>((resolve) => { answer = resolve; })
      : Promise.resolve(new Response(new ArrayBuffer(8))))));
    await preview({}, hall);
    wrapper!.unmount(); wrapper = undefined;
    answer(new Response(JSON.stringify({ plugins: [], installed: { "text.hall": INSTALLED } })));
    await flushPromises();
    await flushPromises();
    expect(vi.mocked(createModule)).not.toHaveBeenCalled();
    // One that stays is made as before.
    await preview({}, hall);
    await flushPromises();
    expect(vi.mocked(createModule)).toHaveBeenCalledTimes(1);
  });

  it("leaves a preview without the plugin when its module does not link", async () => {
    firmware.loadDynamicLibrary.mockImplementationOnce(() => Promise.reject(new Error("undefined symbol")));
    await preview({}, hall);
    // A firmware a module failed to link into is not used: another one is made, without that plugin.
    expect(vi.mocked(createModule)).toHaveBeenCalledTimes(2);
    expect(firmware.ccall.mock.calls.some((call) => call[0] === "preview_plugin")).toBe(false);
    expect(firmware._preview_init).toHaveBeenCalledTimes(1);
  });
});

describe("a preview its owner draws", () => {
  type View = { capture(page: number): { cards: GlassCard[]; frame(): ImageData } | null };
  it("draws no frame by itself, takes one step when asked, and copies the frame only when its owner wants it", async () => {
    const mounted = await preview({ manual: true, layout: doc.document });
    expect(firmware._preview_render).not.toHaveBeenCalled();
    const view = mounted.vm as unknown as View;
    // The page on the glass: one step, the cards, and no copy of the frame.
    const still = view.capture(0)!;
    expect(firmware._preview_render).toHaveBeenCalledTimes(1);
    expect(still.cards).toEqual(CARDS);
    // Its owner wants the pixels (a card changed): the frame is copied once, however many cards it cuts from it.
    // The glass's pixels are read where the firmware keeps them: nothing is copied but what is cut from them.
    expect(still.frame().data.buffer).toBe(firmware.HEAPU8.buffer);
    expect(paint.putImageData).not.toHaveBeenCalled();
    // Another page: it is turned to, made in a first step and drawn in a second.
    view.capture(2);
    expect(firmware._preview_show).toHaveBeenCalledWith(2);
    expect(firmware._preview_render).toHaveBeenCalledTimes(3);
    view.capture(2);
    expect(firmware._preview_show).toHaveBeenCalledTimes(1);
    expect(view.capture(7)).toBeNull();
  });

  it("gives nothing while the firmware does not have the layout as it is now, and says when it does", async () => {
    const mounted = await preview({ manual: true, layout: doc.document });
    const view = mounted.vm as unknown as View;
    // The whole layout came in: no single tile is named.
    expect(mounted.emitted("synced")!.map(([changed]) => changed)).toEqual([null]);
    expect(view.capture(0)).not.toBeNull();
    // The layout changes: what the firmware shows is the one before, until the new one is in.
    let arrived: (value: ReturnType<typeof bundle>) => void = () => {};
    vi.mocked(send).mockImplementationOnce(() => new Promise((resolve) => { arrived = resolve; }));
    await mounted.setProps({ layout: { title: "Hall", pages: [], homePageId: "x" } });
    expect(view.capture(0)).toBeNull();
    vi.advanceTimersByTime(250);
    await flushPromises();
    expect(view.capture(0)).toBeNull();
    arrived(bundle());
    await flushPromises();
    expect(view.capture(0)).not.toBeNull();
    expect(mounted.emitted("synced")).toHaveLength(2);
  });

  it("keeps a layout on its way when values change meanwhile: its answer is not thrown away", async () => {
    const streams: { onmessage?: () => void }[] = [];
    vi.stubGlobal("EventSource", class { onmessage?: () => void; onerror?: () => void; constructor() { streams.push(this); } close() {} });
    const hall = (title: string) => ({ title, homePageId: PAGE, pages: [{ id: PAGE, navigation: { excludeFromPagination: false }, topbar: { leading: [], title: { source: "screen" }, trailing: [] }, tiles: [{ id: "t", content: { kind: "entity", entityId: "light.a" }, placement: { row: 0, column: 0, rowSpan: 1, columnSpan: 1 } }] }] }) as any;
    const mounted = await preview({ manual: true, layout: hall("Hall") });
    const view = mounted.vm as unknown as View;
    expect(streams.length).toBeGreaterThan(0);
    // A sensor changed: its value is due within five seconds.
    streams.at(-1)!.onmessage!();
    let arrived: (value: ReturnType<typeof bundle>) => void = () => {};
    vi.mocked(send).mockImplementationOnce(() => new Promise((resolve) => { arrived = resolve; }));
    await mounted.setProps({ layout: hall("Landing") });
    vi.advanceTimersByTime(50);
    await flushPromises();
    const sent = vi.mocked(send).mock.calls.length;
    // The add-on is slow with the layout: the values that came due are not asked for over its head.
    vi.advanceTimersByTime(6000);
    await flushPromises();
    expect(vi.mocked(send).mock.calls.length).toBe(sent);
    arrived(bundle());
    await flushPromises();
    expect(view.capture(0)).not.toBeNull();
    vi.unstubAllGlobals();
  });

  it("gives up a layout the app never answers, asks again, and draws once the app is back", async () => {
    const mounted = await preview({ manual: true, layout: doc.document });
    const view = mounted.vm as unknown as View;
    expect(view.capture(0)).not.toBeNull();
    // The app restarts under the open page: the request for the next layout is never answered.
    vi.mocked(send).mockImplementation(((_path: string, _method: string, _body: unknown, extra?: RequestInit) =>
      new Promise((_resolve, reject) => { extra?.signal?.addEventListener("abort", () => reject(new Error("aborted"))); })) as any);
    await mounted.setProps({ layout: { title: "Landing", pages: [], homePageId: "x" } });
    vi.advanceTimersByTime(250);
    await flushPromises();
    const asked = vi.mocked(send).mock.calls.length;
    expect(view.capture(0)).toBeNull();
    // Not for as long as the page stands: it is given up, and said.
    vi.advanceTimersByTime(21000);
    await flushPromises();
    expect(mounted.emitted("failed")?.at(-1)?.[1]).toBe(false);
    // The app is back: the preview asks again by itself and draws.
    vi.mocked(send).mockResolvedValue(bundle());
    vi.advanceTimersByTime(11000);
    await flushPromises();
    expect(vi.mocked(send).mock.calls.length).toBeGreaterThan(asked);
    expect(view.capture(0)).not.toBeNull();
  });

  it("names the tiles whose values came in new, and none when a refresh brought nothing", async () => {
    const mounted = await preview({ manual: true, layout: doc.document });
    // The same layout again, with the first tile's state changed and a second tile as it was.
    vi.mocked(send).mockResolvedValue({ ...bundle(), values: [{ op: "state", i: 0, state: "late" }, { op: "state", i: 1, state: "ok" }] });
    vi.advanceTimersByTime(10000);
    await flushPromises();
    expect(mounted.emitted("synced")![1]![0]).toEqual([0, 1]);
    vi.mocked(send).mockResolvedValue({ ...bundle(), values: [{ op: "state", i: 0, state: "later" }, { op: "state", i: 1, state: "ok" }] });
    vi.advanceTimersByTime(10000);
    await flushPromises();
    expect(mounted.emitted("synced")![2]![0]).toEqual([0]);
    vi.advanceTimersByTime(10000);
    await flushPromises();
    expect(mounted.emitted("synced")![3]![0]).toEqual([]);
  });

  it("goes on after a refresh the add-on refused, and says so; a firmware that did not load is the end", async () => {
    // The add-on restarted (a write is refused until the page has its new token): the first refresh fails.
    vi.mocked(send).mockRejectedValueOnce(new Error("Forbidden"));
    const mounted = await preview({ manual: true, layout: doc.document });
    const view = mounted.vm as unknown as View;
    expect(mounted.emitted("failed")).toEqual([["Forbidden", false]]);
    expect(view.capture(0)).toBeNull();
    // Ten seconds on it asks again by itself, and draws.
    vi.advanceTimersByTime(10000);
    await flushPromises();
    expect(mounted.emitted("synced")!.map(([changed]) => changed)).toEqual([null]);
    expect(view.capture(0)).not.toBeNull();
    expect(mounted.emitted("failed")).toHaveLength(1);
    wrapper!.unmount(); wrapper = undefined;
    // A browser that cannot run the firmware: nothing comes after it.
    vi.mocked(createModule).mockImplementation(() => Promise.reject(new Error("no WebAssembly")));
    const none = await preview({ manual: true, layout: doc.document });
    expect(none.emitted("failed")).toEqual([["no WebAssembly", true]]);
    vi.advanceTimersByTime(30000);
    await flushPromises();
    expect(none.emitted("synced")).toBeUndefined();
  });

  it("asks the add-on for the example of the slots that want one", async () => {
    await preview({ manual: true, layout: doc.document, examples: [2, 5] });
    expect(vi.mocked(send).mock.calls[0]![2]).toMatchObject({ examples: [2, 5] });
    wrapper!.unmount(); wrapper = undefined;
    vi.mocked(send).mockClear();
    await preview({ manual: true, layout: doc.document });
    expect(vi.mocked(send).mock.calls[0]![2]).not.toHaveProperty("examples");
  });
});

const tile = (changes: Partial<Tile> = {}): Tile => ({ id: "a1", entity: "plugin:bus.next", name: "Station", slot: 3, options: { size: "wide", plugin: { stop: "30009581", walk: 3 } }, ...changes });
const ask = (changes: Partial<FaceAsk> = {}): FaceAsk => ({ tile: tile(), columns: 2, rows: 1, example: false, by: "bus@1.0.0#abc", ...changes });
const GLASS = "text.hall:480x480:3x3:170:light:en";

describe("a face's key", () => {
  it("is the same for a tile that moved, a copy of it, and the same tile shown where it is on no page", () => {
    const key = faceKey(GLASS, ask());
    expect(faceKey(GLASS, ask({ tile: tile({ slot: 11 }) }))).toBe(key);
    expect(faceKey(GLASS, ask({ tile: tile({ id: "b2", slot: 0 }) }))).toBe(key);
    expect(faceKey(GLASS, ask({ tile: tile({ id: undefined, slot: 0 }) }))).toBe(key);
    // The options as they are written, in whatever order.
    expect(faceKey(GLASS, ask({ tile: tile({ options: { plugin: { walk: 3, stop: "30009581" }, size: "wide" } }) }))).toBe(key);
  });

  it("is another one for whatever changes the picture", () => {
    const key = faceKey(GLASS, ask());
    const others = [
      ask({ tile: tile({ options: { size: "wide", plugin: { stop: "30009581", walk: 4 } } }) }),
      ask({ tile: tile({ name: "Home" }) }),
      ask({ tile: tile({ entity: "plugin:bus.lines" }) }),
      ask({ columns: 2, rows: 2 }),
      ask({ example: true }),
      // Another version of the plugin, or another preview, drew another card.
      ask({ by: "bus@1.1.0#abc" }), ask({ by: "bus@1.0.0#def" }),
    ].map((other) => faceKey(GLASS, other));
    for (const other of others) expect(other).not.toBe(key);
    expect(new Set(others).size).toBe(others.length);
    // The look, the language, the grid and the screen are the glass.
    for (const glass of ["text.hall:480x480:3x3:170:dark:en", "text.hall:480x480:3x3:170:light:nl", "text.hall:480x480:2x4:170:light:en", "text.attic:480x480:3x3:170:light:en"])
      expect(faceKey(glass, ask())).not.toBe(key);
  });

  it("is its own full text, with every part readable in it", () => {
    expect(JSON.parse(faceKey(GLASS, ask()))).toEqual([GLASS, "bus@1.0.0#abc", "plugin:bus.next", 2, 1, false, "Station", { plugin: { stop: "30009581", walk: 3 }, size: "wide" }]);
  });
});

describe("asking for a face", () => {
  const Card = defineComponent({
    props: { wanted: { type: Object as () => FaceAsk | null, default: null } },
    setup(props) { const { face } = useFace(() => props.wanted); return () => h("i", face.value ? `${face.value.stamp}:${face.value.width}${face.value.stale ? ":stale" : ""}${face.value.smaller ? ":smaller" : ""}` : "none"); },
  });
  const frame = () => new ImageData(new Uint8ClampedArray(480 * 480 * 4), 480, 480);

  it("is asked while something shows it and given back after, however many show the same one", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    const key = faces.keyOf(ask());
    const first = mount(Card, { props: { wanted: ask() } });
    expect(faces.asks.get(key)?.count).toBe(1);
    // A copy of the tile, elsewhere on the page: the same face, asked twice.
    const second = mount(Card, { props: { wanted: ask({ tile: tile({ id: "b2", slot: 9 }) }) } });
    expect(faces.asks.size).toBe(1);
    expect(faces.asks.get(key)?.count).toBe(2);
    first.unmount();
    expect(faces.asks.get(key)?.count).toBe(1);
    second.unmount();
    expect(faces.asks.size).toBe(0);
  });

  it("asks nothing for a card the editor draws itself, nor while there is no glass to draw for", async () => {
    const faces = useFacesStore();
    const none = mount(Card, { props: { wanted: ask() } });
    expect(faces.asks.size).toBe(0);
    await faces.drawFor(GLASS);
    await nextTick();
    expect(faces.asks.size).toBe(1);
    await none.setProps({ wanted: null });
    expect(faces.asks.size).toBe(0);
    none.unmount();
  });

  it("gets the picture when the firmware has drawn it, and keeps the last one while a new question has none yet", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    const card = mount(Card, { props: { wanted: ask() } });
    expect(card.text()).toBe("none");
    faces.take(faces.keyOf(ask()), frame(), CARDS[0]!);
    await nextTick();
    expect(card.text()).toBe("1:200");
    // The card is cut from where it stands in the frame, whole: its corners are the glass's own pixels.
    expect(paint.putImageData).toHaveBeenCalledWith(expect.anything(), -10, -60, 10, 60, 200, 100);
    faces.take(faces.keyOf(ask()), frame(), CARDS[0]!);
    await nextTick();
    expect(card.text()).toBe("2:200");
    // An option is typed: another face, not drawn yet. The card keeps what it showed, at the same size.
    const next = ask({ tile: tile({ options: { size: "wide", plugin: { stop: "3000", walk: 3 } } }) });
    await card.setProps({ wanted: next });
    expect(faces.asks.size).toBe(1);
    expect(card.text()).toBe("2:200");
    faces.take(faces.keyOf(next), frame(), CARDS[0]!);
    await nextTick();
    expect(card.text()).toBe("1:200");
    // Another size is another card: the picture of the old size stands in, marked stale, until the new one is drawn,
    // so a card being resized never stands empty (TileFace.vue dims it and hides its hit areas).
    // Made smaller, it is said so: the picture is cut to the card's new place, never pressed into it (TileFace.vue).
    await card.setProps({ wanted: ask({ columns: 1, rows: 1 }) });
    expect(card.text()).toBe("1:200:stale:smaller");
    // Made larger, it is not: the picture is stretched over the place the card will take.
    await card.setProps({ wanted: ask({ columns: 2, rows: 2 }) });
    expect(card.text()).toBe("1:200:stale");
    // Another tile in the same place (one dropped where a tile stood while it was dragged): never the picture of the
    // tile before, which would be another tile's card stretched over this one.
    await card.setProps({ wanted: ask({ tile: tile({ id: "z9", entity: "sensor.power" }) }) });
    expect(card.text()).toBe("none");
    card.unmount();
  });

  it("never shows on a screen what a card was on another: the library of the next screen has the same tiles", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    const sample: FaceAsk = { tile: { entity: "light.a", name: "", slot: 0, options: {} }, columns: 1, rows: 1, example: false, by: "firmware:x" };
    const card = mount(Card, { props: { wanted: sample } });
    faces.take(faces.keyOf(sample), frame(), CARDS[0]!);
    await nextTick();
    expect(card.text()).toBe("1:200");
    // The same screen in its dark look: what it was stands until it is drawn again.
    await faces.drawFor(GLASS.replace("light", "dark"));
    await nextTick();
    expect(card.text()).toBe("1:200");
    // Another screen: its card waits, as one that was never drawn.
    await faces.drawFor("text.paper:480x800:1x4:170:light:ink4:en");
    await nextTick();
    expect(card.text()).toBe("none");
    card.unmount();
  });

  it("shows a tile put down from the library with the card the library had of it, until its own is drawn", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    const lamp = (options: Tile["options"]): FaceAsk => ({ tile: { entity: "light.a", name: "", slot: 0, options }, columns: 1, rows: 1, example: false, by: "firmware:x" });
    const sample = faces.ask(lamp({ name_scroll: "off", sub_scroll: "off" }));
    faces.take(sample.key, frame(), CARDS[0]!);
    const placed = mount(Card, { props: { wanted: lamp({}) } });
    expect(placed.text()).toBe("1:200");
    expect(faces.of(faces.keyOf(lamp({})))).toBeUndefined();
    // Another card is not shown for it: a tile with an option of its own waits.
    expect(mount(Card, { props: { wanted: lamp({ background: "red" }) } }).text()).toBe("none");
    sample.release();
  });

  it("takes no picture for a face nobody asks for, and lets go of the faces of another glass", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    faces.take(faces.keyOf(ask()), frame(), CARDS[0]!);
    expect(faces.faces.size).toBe(0);
    const held = faces.ask(ask());
    faces.take(held.key, frame(), CARDS[0]!);
    expect(faces.of(held.key)?.kept).toBe(false);
    await faces.drawFor("text.hall:480x480:3x3:170:dark:en");
    expect(faces.of(held.key)).toBeUndefined();
    held.release(); held.release();
    expect(faces.asks.size).toBe(0);
  });
});

describe("the firmware behind the editor", () => {
  // A plugin's tile as its card asks (components/tile/TilePlugin.vue): a face, once the store says what draws it.
  const page = () => {
    const scr = useScreenStore(), code = usePluginCodeStore();
    const { face } = useFace(() => {
      const by = code.drawnBy(scr.currentScreen, "plugin:bus.next");
      return by ? { tile: tile(), columns: 2, rows: 1, example: false, by } : null;
    });
    return () => h("div", [h(GlassFaces), h("i", face.value ? `drawn ${face.value.width}x${face.value.height}` : "placeholder")]);
  };
  // The screen as a home has it: chosen in the editor, on a board the preview draws, with a node name of its own.
  function open() {
    const home = { ...hall, shape: { width: 480, height: 480, columns: 3, rows: 3, dpi: 133, look: "standard" } };
    useInventoryStore().inventory = { screens: [home], entities: [], features: { plugins: true } } as any;
    useScreenStore().selected = home.id;
    doc.documentGrid = { columns: 3, rows: 3 };
    return mount({ setup: page }, { attachTo: document.body });
  }
  // Time passes in small steps, as each answer asks for the next thing.
  const settle = async (ms: number) => { await flushPromises(); for (let at = 0; at < ms; at += 50) { vi.advanceTimersByTime(Math.min(50, ms - at)); await flushPromises(); } };

  it("draws a plugin's tile of the open screen, found by the screen's id", async () => {
    wrapper = open();
    await flushPromises();
    // The add-on was asked for this screen's modules, and the firmware runs a layout of the asked tile alone.
    expect(vi.mocked(getJson).mock.calls[0]![0]).toBe(`plugins/modules?abi=${PREVIEW_NUMBER}&screen=text.hall`);
    await settle(1000);
    expect(vi.mocked(send).mock.calls.map(([path]) => path).filter((path) => !path.startsWith("faces/"))[0]).toBe("firmware-preview");
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
  });

  it("keeps no message over the pages when the app refuses the layout each time it is asked, and draws once it takes it", async () => {
    vi.mocked(send).mockRejectedValue(new Error("Two tiles stand in one place"));
    const first = useFirstDrawingStore(), ui = useUiStore();
    wrapper = open();
    await settle(2000);
    expect(first.shown).toBe(true);
    await settle(20000);
    expect([first.shown, first.without]).toEqual([false, true]);
    expect(ui.notice?.message).toContain("Two tiles stand in one place");
    vi.mocked(send).mockResolvedValue(bundle());
    await settle(12000);
    expect(first.without).toBe(false);
    expect(useFacesStore().trouble).toBe("");
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
  });

  it("draws the pages without the plugins' code when the app does not hand it over, and with it when it comes after all", async () => {
    let give: (listed: unknown) => void = () => {};
    vi.mocked(getJson).mockImplementation(() => new Promise((resolve) => { give = resolve; }));
    wrapper = open();
    await settle(0);
    // A tile of the house beside the plugin's: it is drawn whatever becomes of the plugin.
    const lamp = useFacesStore().ask({ tile: { id: "lamp", entity: "light.desk", name: "Desk", slot: 0, options: {} }, columns: 1, rows: 1, example: false, by: "firmware:x" });
    await settle(14000);
    expect(vi.mocked(createModule)).not.toHaveBeenCalled();
    await settle(2000);
    // The firmware runs, without waiting a second time.
    expect(vi.mocked(createModule)).toHaveBeenCalledTimes(1);
    expect(useFacesStore().pages.size).toBe(1);
    expect(wrapper.find("i").text()).toBe("placeholder");
    give([{ id: "bus", version: "1.0.0", url: "api/plugins/bus/module?abi=x&screen=text.hall&v=1.0.0" }]);
    await settle(2000);
    expect(vi.mocked(createModule)).toHaveBeenCalledTimes(2);
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
    lamp.release();
  });

  it("lets no card wait for an instrument of a console that is not on the draft", async () => {
    // As wide as the others on its console leave it, it is drawn with the draft or not at all (a choice pointed at).
    const ring = useFacesStore().ask({ tile: { id: "lamp", entity: "light.desk", name: "Desk", slot: 1, options: {} }, columns: 1, rows: 1, example: false, by: "firmware:x",
      within: { page: "p", at: 1, ring: [0, 1], sections: [{ id: "c", title: "", place: "console", page: 0, row: 0, column: 0, columns: 3, rows: 2 }] } });
    wrapper = open();
    await settle(2000);
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
    ring.release();
  });

  it("starts when the add-on's plugins come in after the screen was opened", async () => {
    const plugins = usePluginsStore();
    plugins.installed = {} as any;
    wrapper = open();
    await settle(1000);
    expect(wrapper.find("i").text()).toBe("placeholder");
    expect(vi.mocked(createModule)).not.toHaveBeenCalled();
    // The plugin is installed, or the list only now arrives: the code is asked for and the card drawn.
    plugins.installed = { "text.hall": INSTALLED } as any;
    await flushPromises();
    await settle(1000);
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
  });

  it("ends at once on another screen that asks for no face, and comes back with its own screen", async () => {
    wrapper = open();
    await flushPromises();
    await settle(1000);
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
    // The attic runs no plugin: its page asks for nothing.
    const inv = useInventoryStore();
    inv.inventory = { ...inv.inventory, screens: [...inv.inventory.screens, { ...inv.inventory.screens[0], id: "text.attic", node: "attic", name: "Attic" }] } as any;
    const made = vi.mocked(createModule).mock.calls.length;
    vi.mocked(send).mockClear();
    useScreenStore().selected = "text.attic";
    await flushPromises();
    expect(wrapper.find("i").text()).toBe("placeholder");
    expect(wrapper.find(".glass-faces").exists()).toBe(false);
    // No firmware for the attic, and nothing asked of the add-on for it, for as long as its page is open.
    await settle(30000);
    expect(vi.mocked(createModule)).toHaveBeenCalledTimes(made);
    expect(vi.mocked(send)).not.toHaveBeenCalled();
    // Back on the hall the firmware is made for it again and the card drawn.
    useScreenStore().selected = "text.hall";
    await flushPromises();
    await settle(1000);
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
    expect(wrapper.find(".glass-faces").exists()).toBe(true);
  });

  it("does not give up when the add-on refuses one refresh", async () => {
    // The app restarted under an open page: a write is refused until the page has the app's new token.
    let refused = true;
    vi.mocked(send).mockImplementation(async () => { if (refused) throw new Error("Forbidden"); return bundle() as any; });
    wrapper = open();
    await settle(1000);
    expect(wrapper.find("i").text()).toBe("placeholder");
    // The preview asks again ten seconds on; the card comes with it.
    refused = false;
    await settle(10000);
    await settle(1000);
    expect(wrapper.find("i").text()).toBe("drawn 200x100");
  });

  // The cards of the firmware's page, for a layout of one tile a cell: what a page of nine cells holds.
  const cells = (count: number, changes: (slot: number) => Partial<GlassCard> = () => ({})) => Array.from({ length: count }, (_, i): GlassCard =>
    ({ i, slot: i, x: 10, y: 60, w: 100, h: 100, r: 16, plugin: false, n: 1, ...changes(i) })).filter((card) => Math.floor(card.slot / 9) === shown);
  const cardsAre = (cards: () => GlassCard[]) => firmware.ccall.mockImplementation((name: string, ...rest: unknown[]) =>
    (name === "preview_cards" ? JSON.stringify(cards()) : (response as (...all: unknown[]) => string | number)(name, ...rest)));
  const lights = (count: number, own = true): FaceAsk[] => Array.from({ length: count }, (_, i) =>
    ({ tile: { ...(own ? { id: `l${i}` } : {}), entity: `light.l${i}`, name: "", slot: i }, columns: 1, rows: 1, example: false, by: "firmware:x" }));
  const shown_ = () => [...useFacesStore().faces.values()].filter((face) => !face.kept).length;

  it("draws every card that has no picture in one sweep over the pages, with no wait at any of them", async () => {
    cardsAre(() => cells(33));
    wrapper = open();
    await flushPromises();
    for (const ask of lights(29)) useFacesStore().ask(ask);
    await flushPromises();
    // The draft is sent once the asking pauses; the answer is drawn at once, four pages of it.
    await settle(250);
    for (let i = 0; i < 6; i++) await settle(20);
    expect(shown_()).toBeGreaterThanOrEqual(29);
  });

  it("draws the rest when a layout refuses one of the tiles, and says which", async () => {
    const said = vi.spyOn(console, "warn").mockImplementation(() => {});
    cardsAre(() => cells(40));
    wrapper = open();
    await flushPromises();
    const energy: FaceAsk = { tile: { entity: "screen.energy", name: "", slot: 0, options: { sub_scroll: "off" } }, columns: 1, rows: 1, example: false, by: "firmware:x" };
    for (const ask of [...lights(3), energy]) useFacesStore().ask(ask);
    useFacesStore().stands("sight", useFacesStore().keyOf(energy), true);
    await settle(600);
    const faces = useFacesStore();
    for (const ask of lights(3)) expect(faces.of(faces.keyOf(ask))?.kept).toBe(false);
    expect(faces.of(faces.keyOf(energy))).toBeUndefined();
    expect(said.mock.calls.flat().join()).toContain("screen.energy");
    // Said once, and not tried again for every card asked for after it.
    said.mockClear();
    faces.ask(lights(4)[3]!);
    await settle(250);
    await settle(100);
    expect(faces.of(faces.keyOf(lights(4)[3]!))?.kept).toBe(false);
    expect(said).not.toHaveBeenCalled();
  });

  it("asks again without the tile the add-on takes in no layout", async () => {
    vi.spyOn(console, "warn").mockImplementation(() => {});
    cardsAre(() => cells(40));
    wrapper = open();
    await flushPromises();
    const tilesOf = (body: any) => body.layout.pages.flatMap((page: any) => page.tiles).map((item: any) => item.content.entityId);
    vi.mocked(send).mockImplementation(async (_path, _method, body: any) => {
      for (const [page, { tiles }] of body.layout.pages.entries()) {
        const at = tiles.find((item: any) => item.content.entityId === "light.l1");
        if (at) return { refused: { [page * 9 + at.placement.row * 3 + at.placement.column]: "no screen takes it" } };
      }
      return bundle();
    });
    for (const ask of lights(3)) useFacesStore().ask(ask);
    await settle(1500);
    const faces = useFacesStore(), [a, b, c] = lights(3).map((ask) => faces.of(faces.keyOf(ask)));
    expect([a?.kept, b, c?.kept]).toEqual([false, undefined, false]);
    expect(vi.mocked(send).mock.calls.at(-1)![2]).toMatchObject({ cards: true });
    expect(tilesOf(vi.mocked(send).mock.calls.at(-1)![2])).not.toContain("light.l1");
  });

  it("keeps a card's picture while the firmware waits for a new one, and takes it when it is there", async () => {
    let changes: Partial<GlassCard> = { n: 1 };
    cardsAre(() => cells(40, () => changes));
    wrapper = open();
    for (const ask of lights(1)) useFacesStore().ask(ask);
    await settle(1500);
    const faces = useFacesStore(), key = faces.keyOf(lights(1)[0]!), first = faces.of(key)!.stamp;
    // Its cover is on its way: the card stands with the place of one, which is not shown.
    changes = { n: 2, wait: true };
    await settle(2000);
    expect(faces.of(key)!.stamp).toBe(first);
    changes = { n: 3 };
    await settle(1200);
    expect(faces.of(key)!.stamp).toBe(first + 1);
    // Nothing changes after that: nothing is copied.
    await settle(5000);
    expect(faces.of(key)!.stamp).toBe(first + 1);
  });

  // The draft with a lamp on each of two pages, both in sight.
  function twoPages() {
    const page = (id: string, entityId: string) => ({ id, navigation: { excludeFromPagination: false }, topbar: { leading: [], title: { source: "screen" }, trailing: [] },
      tiles: [{ id: id.replaceAll("0", "1"), content: { kind: "entity", entityId }, interaction: {}, appearance: { label: "" }, placement: { row: 0, column: 0, columns: 1, rows: 1 } }] });
    doc.document = { title: "Hall", homePageId: PAGE, pages: [page(PAGE, "light.a"), page(OTHER, "light.b")] } as any;
    wrapper = open();
    const faces = useFacesStore(), askOf = useTileAsk();
    const keys = doc.layout!.tiles.map((tile) => { const ask = askOf(tile, true)!; faces.ask(ask); const key = faces.keyOf(ask); faces.stands("sight", key, true); return key; });
    const count = async (key: string) => { const before = faces.of(key)!.stamp; await settle(1000); return faces.of(key)!.stamp - before; };
    return { faces, keys, count };
  }

  it("has the page that is pointed at move as on the glass, and lets every other stand with its names at their beginning", async () => {
    let n = 0;
    cardsAre(() => cells(18, () => ({ n: ++n, moves: true })));
    const { faces, keys: [first, second], count } = twoPages();
    await settle(3000);
    // Nobody points at anything: a look a second at the most, with the lines held, and no turning between the pages.
    expect(await count(first!)).toBeLessThanOrEqual(1);
    firmware._preview_show.mockClear();
    await settle(3000);
    expect(firmware._preview_show).not.toHaveBeenCalled();
    expect(firmware._preview_still).toHaveBeenLastCalledWith(1);
    // The second page: it moves, and the first is not turned to for it.
    faces.pointed = OTHER;
    await settle(500);
    firmware._preview_show.mockClear();
    const stood = faces.of(first!)!.stamp;
    expect(await count(second!)).toBeGreaterThanOrEqual(10);
    expect(firmware._preview_still).toHaveBeenLastCalledWith(0);
    expect(firmware._preview_show).not.toHaveBeenCalled();
    expect(faces.of(first!)!.stamp).toBe(stood);
    // The pointer went: it is drawn once more, held, and stands.
    faces.pointed = "";
    await settle(300);
    expect(firmware._preview_still).toHaveBeenLastCalledWith(1);
    expect(await count(second!)).toBeLessThanOrEqual(1);
  });

  it("lets the page stand when nobody has touched the editor for half a minute, until somebody does", async () => {
    let n = 0;
    cardsAre(() => cells(18, () => ({ n: ++n, moves: true })));
    const { faces, keys: [first], count } = twoPages();
    faces.pointed = PAGE;
    await settle(3000);
    expect(await count(first!)).toBeGreaterThanOrEqual(10);
    await settle(31000);
    expect(await count(first!)).toBeLessThanOrEqual(1);
    window.dispatchEvent(new MouseEvent("mousemove"));
    await settle(500);
    expect(await count(first!)).toBeGreaterThanOrEqual(10);
  });

  it("draws what is shown before what may be next, and never keeps the latter in the layout it lives in", async () => {
    cardsAre(() => cells(40));
    wrapper = open();
    await settle(1500);
    vi.mocked(send).mockClear();
    const [a, b] = lights(2), names = (call: number) => (vi.mocked(send).mock.calls[call]![2] as any).layout.pages.flatMap((page: any) => page.tiles).map((item: any) => item.content.entityId).filter(Boolean);
    useFacesStore().ask(a!, true);
    useFacesStore().ask(b!);
    await settle(400);
    expect(names(0)).toEqual(["light.l1"]);
    expect(names(1)).toEqual(["light.l0"]);
    await settle(1500);
    expect(names(vi.mocked(send).mock.calls.length - 1)).toEqual(["light.l1"]);
  });

  it("puts a tile of the draft before the cards the library offers", async () => {
    cardsAre(() => cells(40));
    wrapper = open();
    await settle(1500);
    vi.mocked(send).mockClear();
    const names = (call: number) => (vi.mocked(send).mock.calls[call]![2] as any).layout.pages.flatMap((page: any) => page.tiles).map((item: any) => item.content.entityId).filter(Boolean);
    const [own] = lights(1), offered = lights(4, false).slice(1);
    for (const ask of offered) { useFacesStore().ask(ask); useFacesStore().stands("near", useFacesStore().keyOf(ask), true); }
    useFacesStore().ask(own!);
    await settle(400);
    // The tile on a page is asked for alone and first; the library's follow when it is drawn.
    expect(names(0)).toEqual(["light.l0"]);
    await settle(1500);
    expect(vi.mocked(send).mock.calls.map((_call, at) => names(at)).some((list) => list.includes("light.l1"))).toBe(true);
  });

  it("leaves what the library offers out of sight alone until it comes near", async () => {
    cardsAre(() => cells(40));
    wrapper = open();
    await settle(1500);
    const faces = useFacesStore(), [far] = lights(1, false), key = faces.keyOf(far!);
    vi.mocked(send).mockClear();
    faces.ask(far!);
    await settle(3000);
    expect(faces.of(key)).toBeUndefined();
    expect(vi.mocked(send).mock.calls.filter(([path]) => path === "firmware-preview").length).toBeLessThanOrEqual(1);
    faces.stands("near", key, true);
    await settle(1500);
    expect(faces.of(key)).toBeDefined();
  });

  it("draws a card the library offers once: the picture of an earlier visit is as good", async () => {
    cardsAre(() => cells(40));
    wrapper = open();
    await settle(1500);
    const faces = useFacesStore(), [sample] = lights(1, false), key = faces.keyOf(sample!);
    faces.faces.set(key, { canvas: document.createElement("canvas"), width: 100, height: 100, columns: 1, rows: 1, stamp: 1, kept: true, parts: {} });
    vi.mocked(send).mockClear();
    faces.ask(sample!);
    await settle(3000);
    expect(vi.mocked(send)).not.toHaveBeenCalled();
    expect(faces.of(key)!.kept).toBe(true);
  });

  it("does not take a card that still waits for its picture: it says that it waits, until the picture came or stays away", async () => {
    let changes: Partial<GlassCard> = { wait: true };
    cardsAre(() => cells(40, () => changes));
    wrapper = open();
    await settle(1500);
    const faces = useFacesStore(), [map] = lights(1, false), key = faces.keyOf(map!);
    faces.ask(map!); faces.stands("sight", key, true);
    await settle(3000);
    expect(faces.of(key)).toBeUndefined();
    changes = { n: 2 };
    await settle(1000);
    expect(faces.of(key)).toBeDefined();
    // A picture that is not there yet. A tile of the draft is shown as the glass has it at once: its page lives, so the
    // picture follows. One the library offers says that it waits, and after a while stands with its name and is not
    // asked for again: its picture would be a spinner that stands still.
    changes = { wait: true };
    const [camera] = lights(2, false).slice(1), other = faces.keyOf(camera!), [own] = lights(3).slice(2), mine = faces.keyOf(own!);
    faces.ask(camera!); faces.stands("sight", other, true);
    faces.ask(own!);
    await settle(3000);
    expect(faces.of(mine)).toBeDefined();
    expect(faces.of(other)).toBeUndefined();
    expect(faces.lacking.has(other)).toBe(false);
    // The firmware stood on its page for it long enough.
    const clock = performance.now.bind(performance);
    let later = 0;
    vi.spyOn(performance, "now").mockImplementation(() => clock() + later);
    for (let second = 0; second < 9; second += 1) { later += 1000; await settle(200); }
    expect(faces.of(other)).toBeUndefined();
    expect(faces.lacking.has(other)).toBe(true);
    vi.mocked(send).mockClear();
    await settle(3000);
    expect(vi.mocked(send).mock.calls.filter(([path]) => path === "firmware-preview").length).toBeLessThanOrEqual(1);
    // Nor on the next visit to its screen, for a while: after that it is tried again.
    const here = faces.glass;
    await faces.drawFor("other");
    await faces.drawFor(here);
    expect(faces.lacking.has(other)).toBe(true);
    const wall = Date.now();
    vi.spyOn(Date, "now").mockImplementation(() => wall + 400000);
    await faces.drawFor("other");
    expect(faces.lacking.has(other)).toBe(false);
  });

  it("stands on one page at a time while cards wait for their pictures, so the firmware can fetch them", async () => {
    cardsAre(() => cells(40, () => ({ wait: true })));
    wrapper = open();
    await settle(1500);
    // More cards than one page holds, all waiting for a picture of their own: two pages of them.
    const faces = useFacesStore();
    for (const ask of lights(14, false)) { faces.ask(ask); faces.stands("sight", faces.keyOf(ask), true); }
    await settle(1000);
    firmware._preview_show.mockClear();
    // Twenty steps: not a page turn at each of them.
    await settle(2000);
    expect(firmware._preview_show.mock.calls.length).toBeLessThanOrEqual(2);
  });

  it("shows a tile of the draft that waits for its picture as the glass has it, its spinner turning, until the picture is there", async () => {
    let n = 0, waiting = true;
    cardsAre(() => cells(40, () => (waiting ? { n: ++n, wait: true, moves: true } : { n: 100000 })));
    wrapper = open();
    const faces = useFacesStore(), [camera] = lights(1), key = faces.keyOf(camera!);
    faces.ask(camera!); faces.stands("sight", key, true);
    await settle(3000);
    // Not one frame of a spinner that stands still: the card is taken again as it turns.
    const turning = faces.of(key)!.stamp;
    await settle(1000);
    expect(faces.of(key)!.stamp - turning).toBeGreaterThanOrEqual(3);
    // The picture came: the card is taken with it, and rests.
    waiting = false;
    await settle(1500);
    const rested = faces.of(key)!.stamp;
    await settle(2000);
    expect(faces.of(key)!.stamp).toBe(rested);
  });

  it("leaves the glass on a page that waits for a picture, whatever moves on another page", async () => {
    // Two pages of tiles of the draft: on the first a name rolls by, on the second a camera waits for its picture.
    let n = 0;
    cardsAre(() => cells(40, (slot) => (slot >= 18 ? { wait: true } : slot >= 9 ? { n: ++n, moves: true } : {})));
    wrapper = open();
    const faces = useFacesStore();
    for (const ask of lights(12)) { faces.ask(ask); faces.stands("sight", faces.keyOf(ask), true); }
    await settle(3000);
    // The firmware fetches for the page on its glass: a turn to the other page at every step would break it off.
    const turns: number[] = [];
    for (let second = 0; second < 4; second += 1) { firmware._preview_show.mockClear(); await settle(1000); turns.push(firmware._preview_show.mock.calls.length); }
    expect(Math.min(...turns)).toBeLessThanOrEqual(1);
  });

  it("stays off the page in motion while a card on another waits for a picture", async () => {
    // The first page is pointed at and moves. Then a cover on the second changes, and its card waits for the new picture.
    let n = 0, waiting = false;
    cardsAre(() => cells(18, (slot) => (slot >= 9 ? { n: waiting ? ++n : 1000, ...(waiting ? { wait: true } : {}) } : { n: ++n, moves: true })));
    const { faces, keys: [first], count } = twoPages();
    faces.pointed = PAGE;
    await settle(3000);
    expect(await count(first!)).toBeGreaterThanOrEqual(10);
    waiting = true;
    // New values from the app: the second page is looked at, and has the glass to itself.
    await settle(11000);
    firmware._preview_show.mockClear();
    // The firmware starts a download only after most of a second without a page turn (camera_view.h SETTLE_MS).
    await settle(3000);
    expect(firmware._preview_show.mock.calls.length).toBeLessThanOrEqual(2);
    // The picture came: the page that is pointed at moves again.
    waiting = false;
    window.dispatchEvent(new MouseEvent("mousemove"));
    await settle(1000);
    expect(await count(first!)).toBeGreaterThanOrEqual(10);
  });

  it("takes a card of the library from the app's keeping instead of drawing it", async () => {
    cardsAre(() => cells(40));
    wrapper = open();
    await settle(1500);
    const faces = useFacesStore(), [sample, other] = lights(2, false), key = faces.keyOf(sample!);
    // Another browser drew this card, and the app keeps it (model/shared-faces.ts).
    (await sharedNames(faces.glass)).add(faceName(key));
    vi.stubGlobal("createImageBitmap", vi.fn(() => Promise.resolve({ close() {} })));
    vi.mocked(send).mockClear();
    vi.mocked(send).mockImplementation(async (path: string, _method: string, body: any) => (path === "faces/look"
      ? { faces: body.keys.map((asked: string) => ({ key: asked, width: 100, height: 100, columns: 1, rows: 1, parts: {}, png: btoa("png") })) } : bundle()) as any);
    faces.ask(sample!); faces.stands("sight", key, true);
    faces.ask(other!); faces.stands("sight", faces.keyOf(other!), true);
    await settle(2000);
    // The picture is the app's: shown as one of an earlier visit, kept in this browser too, and never drawn here.
    expect(faces.of(key)?.kept).toBe(true);
    expect(vi.mocked(storeFaces)).toHaveBeenCalledWith([expect.objectContaining({ key })]);
    const drawn = vi.mocked(send).mock.calls.filter(([path]) => path === "firmware-preview").flatMap(([, , body]) => (body as any).layout.pages.flatMap((page: any) => page.tiles.map((item: any) => item.content.entityId)));
    expect(drawn).not.toContain("light.l0");
    // The card the app does not have is drawn as ever.
    expect(drawn).toContain("light.l1");
    expect(faces.of(faces.keyOf(other!))?.kept).toBe(false);
    vi.unstubAllGlobals();
  });

  it("draws nothing of the library before the app said what it keeps, and does not wait for an app that says nothing", async () => {
    cardsAre(() => cells(40));
    // The app does not answer the question what it keeps.
    vi.mocked(send).mockImplementation(((path: string) => (path === "faces/look" ? new Promise(() => {}) : Promise.resolve(bundle()))) as any);
    wrapper = open();
    await settle(300);
    const faces = useFacesStore(), [sample] = lights(1, false), [own] = lights(2).slice(1), key = faces.keyOf(sample!);
    faces.ask(sample!); faces.stands("sight", key, true);
    faces.ask(own!);
    await settle(700);
    // A tile of the draft waits for nothing; the library's card waits for the app's word.
    expect(faces.of(faces.keyOf(own!))).toBeDefined();
    expect(faces.of(key)).toBeUndefined();
    await settle(1500);
    expect(faces.of(key)?.kept).toBe(false);
  });

  it("hands a card of the library it drew to the app, never a camera's and never a tile of the draft", async () => {
    cardsAre(() => cells(40));
    vi.mocked(faceOfCanvas).mockImplementation(async (glass: string, key: string) => ({ key, glass, blob: new Blob(["png"]), width: 100, height: 100, columns: 1, rows: 1, at: 1, parts: {} }));
    wrapper = open();
    await settle(1500);
    const faces = useFacesStore(), [sample] = lights(1, false), [own] = lights(2).slice(1);
    const camera: FaceAsk = { tile: { entity: "camera.door", name: "", slot: 0 }, columns: 1, rows: 1, example: false, by: "firmware:x" };
    for (const ask of [sample!, own!, camera]) { faces.ask(ask); faces.stands("sight", faces.keyOf(ask), true); }
    await settle(2000);
    expect([sample!, own!, camera].map((ask) => faces.of(faces.keyOf(ask))?.kept)).toEqual([false, false, false]);
    faces.remember();
    await settle(3000);
    for (let turn = 0; turn < 60; turn += 1) await new Promise((done) => setImmediate(done));
    const handed = vi.mocked(send).mock.calls.filter(([path]) => path === "faces/keep").flatMap(([, , body]) => (body as any).faces.map((face: any) => JSON.parse(face.key)[2]));
    expect(handed).toEqual(["light.l0"]);
  });

  it("draws the page itself, its cards' places filled in, and again when its bar changes", async () => {
    wrapper = open();
    await settle(1500);
    const faces = useFacesStore(), page = faces.pages.get(PAGE)!;
    expect(page.width).toBe(480);
    vi.mocked(firmware._preview_glass).mockReturnValue(8);
    doc.document = { ...doc.document!, pages: [{ ...doc.document!.pages[0]!, topbar: { leading: [], title: { source: "text", text: "Hall" }, trailing: [] } }] } as any;
    await settle(1500);
    expect(faces.pages.get(PAGE)!.stamp).toBeGreaterThan(page.stamp);
  });

  it("draws the page anew at once when a tile on it takes the page over, before it goes back to the draft by itself", async () => {
    // Its drawing is around its card too: behind the bars, to the edge of the glass.
    const over = (takeover: boolean) => { doc.document = { ...doc.document!, pages: [{ ...doc.document!.pages[0]!, tiles: [{ id: "t", interaction: {}, placement: { row: 0, column: 0, columns: 3, rows: 3 },
      content: { kind: "plugin", plugin: "bus", tile: "departures" }, appearance: { label: "", presentation: "full", ...(takeover ? {} : { takeover: false }) } }] }] } as any; };
    over(false);
    wrapper = open();
    await settle(3000);
    const faces = useFacesStore(), stamp = faces.pages.get(PAGE)!.stamp;
    vi.mocked(firmware._preview_glass).mockReturnValue(9);
    over(true);
    await flushPromises();
    // The card asks for its new look once the page shows it, which is no reason to leave the page as it was.
    const card = faces.ask({ ...lights(1)[0]!, tile: { ...lights(1)[0]!.tile, id: "t" } });
    await settle(400);
    expect(faces.pages.get(PAGE)!.stamp).toBeGreaterThan(stamp);
    card.release();
  });

  it("sends no new layout when a card is asked for that it has, or is no longer asked for", async () => {
    cardsAre(() => cells(40));
    wrapper = open();
    await flushPromises();
    const faces = useFacesStore(), held = lights(4).map((ask) => faces.ask(ask));
    await settle(3000);
    vi.mocked(send).mockClear();
    faces.ask(lights(1)[0]!);
    held[3]!.release();
    await settle(1000);
    expect(vi.mocked(send)).not.toHaveBeenCalled();
  });

  it("starts a firmware that ended again after a while, longer each time, so a page left open never waits for good", async () => {
    vi.mocked(createModule).mockImplementation(() => Promise.reject(new Error("out of memory")));
    // An app that cannot draw for it either (stores/who-draws.ts), or that one would (tests/app-draws.spec.ts).
    vi.mocked(send).mockImplementation(async (path) => (path === "firmware-preview/draw" ? { state: "unable", why: "no memory" } : bundle()) as any);
    wrapper = open();
    await settle(1000);
    const made = () => vi.mocked(createModule).mock.calls.length;
    expect(made()).toBeGreaterThan(0);
    await settle(30000);
    expect(wrapper.find("i").text()).toBe("placeholder");
    expect(made()).toBeLessThan(8);
    // The browser can again: the cards come without the page being loaded anew.
    cardsAre(() => cells(40));
    vi.mocked(createModule).mockImplementation(() => Promise.resolve({ ...firmware } as any));
    const [own] = lights(1), faces = useFacesStore();
    faces.ask(own!);
    await settle(70000);
    expect(faces.of(faces.keyOf(own!))).toBeDefined();
  });

  it("reads a kept picture when its card is asked for, the ones of a moment together, and draws what does not come", async () => {
    cardsAre(() => cells(40));
    vi.stubGlobal("createImageBitmap", vi.fn(() => Promise.resolve({ close() {} })));
    const [a, b, gone] = lights(3, false), keys = [a, b, gone].map((ask) => faceKey(GLASS, ask!));
    vi.mocked(keptKeys).mockImplementation(async (glass) => (glass === GLASS ? [...keys, faceKey(GLASS, lights(9, false)[8]!)] : []));
    vi.mocked(keptFaces).mockImplementation(async (wanted) => wanted.filter((key) => key !== keys[2])
      .map((key) => ({ key, glass: GLASS, blob: new Blob(["png"]), width: 100, height: 100, columns: 1, rows: 1, at: 1 })));
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    vi.mocked(keptFaces).mockClear();
    const held = [a, b, gone].map((ask) => faces.ask(ask!));
    for (let turn = 0; turn < 20; turn += 1) await Promise.resolve();
    await flushPromises();
    expect(vi.mocked(keptFaces).mock.calls).toEqual([[keys]]);
    expect(keys.map((key) => faces.of(key)?.kept)).toEqual([true, true, undefined]);
    expect(faces.reading.size).toBe(0);
    held.forEach((one) => one.release());
  });

  it("writes a card that lives once while the page is open, and as it is then when it is left", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    vi.mocked(faceOfCanvas).mockImplementation(async (glass: string, key: string) => ({ key, glass, blob: new Blob(["png"]), width: 100, height: 100, columns: 1, rows: 1, at: 1 }));
    const [own] = lights(1), key = faces.ask(own!).key, frame = () => new ImageData(new Uint8ClampedArray(480 * 480 * 4), 480, 480);
    for (let turn = 0; turn < 5; turn += 1) { faces.take(key, frame(), CARDS[0]!); await faces.remember(); }
    expect(vi.mocked(storeFaces)).toHaveBeenCalledTimes(1);
    await faces.remember(true);
    expect(vi.mocked(storeFaces)).toHaveBeenCalledTimes(2);
  });

  it("lets go of the pictures of cards nobody shows any more past what a browser can hold", async () => {
    const faces = useFacesStore();
    await faces.drawFor(GLASS);
    const large = { ...CARDS[0]!, w: 1000, h: 1000 }, frame = () => new ImageData(new Uint8ClampedArray(4), 1, 1);
    for (const ask of lights(40, false)) { const held = faces.ask(ask); faces.take(held.key, frame(), large); held.release(); }
    // Four megabytes each: never much more than the spare room, and the ones seen last are the ones that stay.
    expect(faces.faces.size).toBeLessThanOrEqual(12);
    expect(faces.of(faces.keyOf(lights(40, false)[39]!))).toBeDefined();
  });
});
