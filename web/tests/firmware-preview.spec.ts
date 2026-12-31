import { flushPromises, mount, type VueWrapper } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import FirmwarePreview from "../src/components/FirmwarePreview.vue";
import createModule from "../src/wasm/firmware_preview.js";
import { api, send } from "../src/api";
import { useInventoryStore } from "../src/stores/inventory";
import { useDocumentStore } from "../src/stores/document";
import { usePluginCodeStore } from "../src/stores/plugin-code";
import type { Glass } from "../src/composables/useScreenGlass";
import { setHidden } from "./helpers/browser";
import { glassWith, serveFirmware } from "./helpers/firmware";

vi.mock("../src/wasm/firmware_preview.js", () => ({ default: vi.fn() }));
vi.mock("../src/api", () => ({ api: vi.fn(), getJson: vi.fn(), send: vi.fn() }));
const bundle = () => ({ revision: "1111111111111111", configuration: [{ op: "begin" }, { op: "commit" }], values: [{ op: "state", i: 0, state: "on" }] });
function response(name: string, _result?: unknown, _types?: unknown, args?: unknown[]): string {
  if (name === "preview_next_action" || name === "preview_next_image" || name === "preview_next_setting") return "";
  if (name === "preview_receive" && JSON.parse(String(args?.[0])).op === "hello") return "Session:2222222222222222";
  if (name === "preview_fonts") return "1";
  return "Synced";
}

const firmware = {
  HEAPU8: new Uint8Array(800 * 800 * 4),
  _preview_init: vi.fn(() => 1), _preview_time: vi.fn(),
  _preview_render: vi.fn(), _preview_frame: vi.fn(() => 0),
  _preview_image_buffer: vi.fn(() => 128), _preview_image_ready: vi.fn(() => 1),
  _preview_dark: vi.fn(), _preview_language: vi.fn(), ccall: vi.fn(response),
};
let wrapper: VueWrapper | undefined;
let putImageData: ReturnType<typeof vi.fn>;

// The draft the preview draws (stores/document.ts).
let doc: ReturnType<typeof useDocumentStore>;
beforeEach(() => {
  doc = useDocumentStore();
  vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout", "setInterval", "clearInterval"] });
  vi.clearAllMocks();
  firmware.ccall.mockImplementation(response);
  doc.document = { title: "Test panel", pages: [] } as any;
  useInventoryStore().inventory = { screens: [], entities: [] } as any;
  vi.mocked(createModule).mockResolvedValue(firmware as any);
  serveFirmware();
  vi.mocked(send).mockResolvedValue(bundle());
  vi.spyOn(window, "requestAnimationFrame").mockReturnValue(100);
  vi.spyOn(window, "cancelAnimationFrame").mockImplementation(() => {});
  putImageData = vi.fn();
  vi.spyOn(HTMLCanvasElement.prototype, "getContext").mockReturnValue({ putImageData, clearRect: vi.fn(), drawImage: vi.fn() } as any);
  vi.stubGlobal("ImageData", class { constructor(public data: Uint8ClampedArray, public width: number, public height: number) {} });
});

afterEach(() => {
  wrapper?.unmount(); wrapper = undefined;
  document.body.replaceChildren();
  vi.restoreAllMocks(); vi.unstubAllGlobals(); vi.useRealTimers();
});

async function preview(width = 720, height = 720, extra: Record<string, unknown> = {}, glass: Partial<Glass> = {}) {
  wrapper = mount(FirmwarePreview, { attachTo: document.body, props: { glass: glassWith({ width, height, columns: 2, ...glass }), ...extra } });
  await flushPromises();
  return wrapper;
}

describe("Firmware preview transport", () => {
  it('delivers firmware image events and pixels without invoking HA actions or drawing images in Vue', async () => {
    const request = { service: 'esphome.screen_camera', event: true, data: { entity: 'media_player.test', view: '1' } };
    const packet = { op: 'camera', t: 'cover', e: 'media_player.test', view: 1,
      session: '2222222222222222', rev: '1111111111111111', u: 'http://firmware-preview.invalid/abcdefghijklmnop.bmp' };
    let queued = true, download = true;
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === 'preview_next_action') { if (!queued) return ''; queued = false; return JSON.stringify(request); }
      if (name === 'preview_next_image') { if (!download) return ''; download = false; return JSON.stringify({ id: 7, url: packet.u }); }
      return response(name, result, types, args);
    });
    vi.mocked(send).mockImplementation(async path => (path === 'firmware-preview/image' ? packet : bundle()) as any);
    vi.mocked(api).mockResolvedValue(new Response(new Uint8Array([66, 77, 1, 2])));
    await preview();
    expect(send).toHaveBeenCalledWith('firmware-preview/image', 'POST',
      { request, shape: { width: 720, height: 720, dpi: 170 } }, expect.objectContaining({ signal: expect.any(AbortSignal) }));
    expect(vi.mocked(send).mock.calls.some(([path]) => path === 'firmware-preview/action')).toBe(false);
    const told = firmware.ccall.mock.calls.filter(([name]) => name === 'preview_receive').map(([, , , args]) => JSON.parse(String(args?.[0])));
    expect(told).toContainEqual({ ...packet, v: 2, seq: 5 });
    expect(api).toHaveBeenCalledWith('firmware-preview/images/abcdefghijklmnop.bmp', expect.any(Object));
    expect(firmware._preview_image_buffer).toHaveBeenCalledWith(7, 4);
    expect([...firmware.HEAPU8.subarray(128, 132)]).toEqual([66, 77, 1, 2]);
    expect(firmware._preview_image_ready).toHaveBeenCalledWith(7, 1);
    expect(putImageData).toHaveBeenCalledTimes(1);
  });

  it('gives up a picture whose pixels never come, so the next one gets its turn', async () => {
    const links = ['http://firmware-preview.invalid/aaaaaaaaaaaaaaaa.bmp', 'http://firmware-preview.invalid/bbbbbbbbbbbbbbbb.bmp'];
    let next = 0;
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === 'preview_next_image') { if (next >= links.length) return ''; next += 1; return JSON.stringify({ id: 10 + next, url: links[next - 1] }); }
      return response(name, result, types, args);
    });
    // The first download hangs: the add-on never answers it.
    vi.mocked(api).mockImplementation((path, options) => (String(path).includes('aaaa')
      ? new Promise((_, reject) => { options!.signal!.addEventListener('abort', () => reject(new Error('aborted'))); })
      : Promise.resolve(new Response(new Uint8Array([66, 77, 1, 2])))) as any);
    await preview();
    expect(firmware._preview_image_ready).not.toHaveBeenCalled();
    vi.advanceTimersByTime(13000);
    await flushPromises();
    expect(firmware._preview_image_ready).toHaveBeenCalledWith(11, 0);
    expect(firmware._preview_image_ready).toHaveBeenCalledWith(12, 1);
  });

  it('rejects arbitrary image URLs and tells the firmware that loading failed', async () => {
    let queued = true;
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === 'preview_next_image' && queued) { queued = false; return JSON.stringify({ id: 9, url: 'https://example.com/image.bmp' }); }
      return response(name, result, types, args);
    });
    await preview();
    expect(api).not.toHaveBeenCalled();
    expect(firmware._preview_image_ready).toHaveBeenCalledWith(9, 0);
  });
  it("sends the layout once typing pauses, not on every key", async () => {
    const sent: string[] = [], layouts = () => sent;
    vi.mocked(send).mockImplementation(async (path: string, _method: string, body: any) => {
      if (path === "firmware-preview") sent.push(body.layout.title);
      return bundle() as any;
    });
    await preview();
    expect(layouts()).toEqual(["Test panel"]);
    // A name typed into the inspector changes the draft with every key.
    for (const title of ["H", "Ha", "Hal", "Hall"]) {
      doc.document!.title = title;
      await flushPromises();
      await vi.advanceTimersByTimeAsync(80);
    }
    expect(layouts()).toEqual(["Test panel"]);
    await vi.advanceTimersByTimeAsync(200);
    expect(layouts()).toEqual(["Test panel", "Hall"]);
  });

  it("asks nothing while the tab is hidden, and what came due once it is shown again", async () => {
    const asked = () => vi.mocked(send).mock.calls.filter(([path]) => path === "firmware-preview").length;
    await preview();
    expect(asked()).toBe(1);
    setHidden(true);
    await vi.advanceTimersByTimeAsync(60000);
    expect(asked()).toBe(1);
    setHidden(false);
    await flushPromises();
    expect(asked()).toBe(2);
    await vi.advanceTimersByTimeAsync(10000);
    expect(asked()).toBe(3);
  });

  it("keeps the device session and page on value-only refreshes", async () => {
    await preview();
    await vi.advanceTimersByTimeAsync(10000);
    const packets = firmware.ccall.mock.calls.filter(([name]) => name === "preview_receive")
      .map(([, , , args]) => JSON.parse(String(args?.[0])));
    expect(packets.map(packet => packet.op)).toEqual(["hello", "begin", "commit", "state", "ping", "ping"]);
    expect(packets.slice(1).map(packet => packet.seq)).toEqual([1, 2, 3, 4, 5]);
    expect(packets.slice(1).every(packet => packet.v === 2 && packet.session === "2222222222222222")).toBe(true);
  });

  it('receives delayed track metadata from HA events without waiting for the poll or resetting the page', async () => {
    const streams: { url: string; onmessage: (() => void) | null; close: ReturnType<typeof vi.fn> }[] = [];
    vi.stubGlobal('EventSource', class {
      onmessage = null;
      close = vi.fn();
      constructor(public url: string) { streams.push(this); }
    });
    doc.document = { title: 'Music', pages: [{ tiles: [{ content: { kind: 'entity', entityId: 'media_player.test' } }],
      topbar: { trailing: [{ type: 'entity', entity: 'sensor.temperature' }] } }] } as any;
    let track = 'First track';
    vi.mocked(send).mockImplementation(async () => ({ ...bundle(), values: [
      { op: 'state', i: 0, state: 'playing', a: { media_title: track }, x: { pic: track } },
    ] }) as any);
    await preview(720, 720, { manual: true });
    expect(streams[0].url).toBe('api/firmware-preview/events?entity=media_player.test&entity=sensor.temperature');
    // The command has returned while HA still has the old metadata. Its later
    // state_changed event must reach the native decoder with title and picture.
    track = 'Next track';
    // In a home something always changes: however many events come, the add-on is asked once in five seconds.
    streams[0].onmessage!(); streams[0].onmessage!();
    await vi.advanceTimersByTimeAsync(5000);
    const packets = firmware.ccall.mock.calls.filter(([name]) => name === 'preview_receive')
      .map(([, , , args]) => JSON.parse(String(args?.[0])));
    expect(packets.filter(packet => packet.op === 'state').at(-1)).toMatchObject({
      a: { media_title: 'Next track' }, x: { pic: 'Next track' }, session: '2222222222222222',
    });
    expect(packets.filter(packet => packet.op === 'hello')).toHaveLength(1);
    expect(vi.mocked(send).mock.calls.filter(([path]) => path === 'firmware-preview')).toHaveLength(2);
    doc.document!.pages[0].tiles[0].content = { kind: 'entity', entityId: 'media_player.other' };
    await flushPromises();
    expect(streams[0].close).toHaveBeenCalledOnce();
    expect(streams[1].url).toContain('entity=media_player.other');
    wrapper!.unmount(); wrapper = undefined;
    expect(streams[1].close).toHaveBeenCalledOnce();
  });

  it("runs a plugin's code with the screen's values and lets its questions be answered, its cards waiting meanwhile", async () => {
    vi.spyOn(usePluginCodeStore(), "codeFor").mockResolvedValue([{ id: "waste", bytes: new Uint8Array(4) }]);
    const loaded = { ...firmware, FS: { writeFile: vi.fn() }, loadDynamicLibrary: vi.fn(async () => {}), _preview_show: vi.fn(() => 1), _preview_page: vi.fn(() => 0) };
    vi.mocked(createModule).mockResolvedValue(loaded as any);
    const streams: { url: string; close: ReturnType<typeof vi.fn> }[] = [];
    vi.stubGlobal("EventSource", class { close = vi.fn(); constructor(public url: string) { streams.push(this as any); } });
    const own = { op: "plugin", p: "waste:in", m: { at: 0, v: ["Paper"] } };
    const question = { service: "esphome.screen_plugin", event: true, call_id: 0, data: { inbox: "preview", plugin: "waste", body: '{"ask":"call_service:calendar.get_events","re":4}' } };
    const answer = { op: "plugin", p: "waste", m: { re: 4, ok: true, result: {} } };
    let queued = false, give: (value: unknown) => void = () => {};
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === "preview_cards") return JSON.stringify([{ slot: 0, plugin: true }, { slot: 1, plugin: false }]);
      if (name !== "preview_next_action" || !queued) return response(name, result, types, args);
      queued = false; return JSON.stringify(question);
    });
    vi.mocked(send).mockImplementation((path) => (path === "firmware-preview/ask" ? new Promise((resolve) => { give = resolve; })
      : Promise.resolve({ ...bundle(), follows: ["calendar.waste"], values: [own, ...bundle().values] })) as any);
    const made = await preview(720, 720, { manual: true, examples: [0] }, { pluginsOf: { id: "hall" } } as any);
    // The request names the code that runs and the screen it is of; the values reach the firmware, and what they come
    // from is followed.
    expect(vi.mocked(send).mock.calls[0]![2]).toMatchObject({ plugins: { screen: "hall", ids: ["waste"], abi: expect.stringMatching(/^[0-9a-f]{16}$/) } });
    const told = () => firmware.ccall.mock.calls.filter(([name]) => name === "preview_receive").map(([, , , args]) => JSON.parse(String(args?.[0])));
    expect(told()).toContainEqual(expect.objectContaining(own));
    expect(streams.at(-1)!.url).toContain("entity=calendar.waste");
    const waits = () => (made.vm as any).capture(0).cards.map((card: { wait?: boolean }) => Boolean(card.wait));
    expect(waits()).toEqual([false, false]);
    queued = true;
    expect(waits()).toEqual([true, false]);
    expect(send).toHaveBeenCalledWith("firmware-preview/ask", "POST", { screen: "hall", plugin: "waste", example: true,
      body: { ask: "call_service:calendar.get_events", re: 4 } }, expect.anything());
    give(answer);
    await flushPromises();
    expect(told()).toContainEqual(expect.objectContaining(answer));
    expect(waits()).toEqual([false, false]);
    expect(made.emitted("synced")!.at(-1)![0]).toBeNull();
  });

  it("turns to a page standing, also one that lives from there on, so its picture never has the Dock on its way", async () => {
    let page = 0;
    const said: string[] = [];
    vi.mocked(createModule).mockResolvedValue({ ...firmware, _preview_page: () => page, _preview_show: (at: number) => { page = at; said.push(`page ${at}`); return 1; },
      _preview_still: (on: number) => { said.push(on ? "stands" : "lives"); }, _preview_render: () => { said.push("drawn"); return 1; } } as any);
    firmware.ccall.mockImplementation((name, result, types, args) => (name === "preview_cards" ? "[]" : response(name, result, types, args)));
    const made = await preview(480, 480, { manual: true });
    const capture = (at: number, alive: boolean) => { said.length = 0; (made.vm as any).capture(at, alive); return said; };
    expect(capture(1, true)).toEqual(["stands", "page 1", "drawn", "lives", "drawn"]);
    expect(capture(1, true)).toEqual(["lives", "drawn"]);
    expect(capture(0, false)).toEqual(["stands", "page 0", "drawn", "stands", "drawn"]);
  });

  it("hands the firmware the second it waits before it asks for a picture, and not one more while something is out", async () => {
    let page = 0, waits = true, asks: object[] = [], answer: (value: unknown) => void = () => {};
    vi.mocked(createModule).mockResolvedValue({ ...firmware, _preview_page: () => page, _preview_show: (at: number) => { page = at; return 1; } } as any);
    const clock = () => firmware._preview_time.mock.lastCall![0] as number, start = { at: 0 };
    vi.spyOn(performance, "now").mockReturnValue(5000);
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === "preview_cards") return JSON.stringify([{ i: 0, slot: 0, ...(waits ? { wait: true } : {}) }]);
      // As the firmware does: it asks once its page stood for 800 ms of its own clock (camera_view.h SETTLE_MS).
      if (name === "preview_next_action" && asks.length && clock() - start.at >= 800) return JSON.stringify(asks.shift());
      return response(name, result, types, args);
    });
    vi.mocked(send).mockImplementation((path) => (path === "firmware-preview/image" ? new Promise((give) => { answer = give; }) : Promise.resolve(bundle())) as any);
    const made = await preview(480, 480, { manual: true });
    const capture = (at: number) => { (made.vm as any).capture(at); };
    // A page that just came is only looked at: the sweep over the pages goes on.
    capture(1);
    start.at = clock();
    asks = [{ service: "esphome.screen_camera", event: true, data: {} }];
    expect(vi.mocked(send).mock.calls.map(([path]) => path)).not.toContain("firmware-preview/image");
    // Looked at again, it is asked at once, though no time passed here.
    capture(1);
    await flushPromises();
    expect(vi.mocked(send).mock.calls.map(([path]) => path)).toContain("firmware-preview/image");
    const asked = clock();
    expect(asked - start.at).toBeLessThan(1200);
    for (let look = 0; look < 5; look += 1) capture(1);
    expect(clock()).toBe(asked);
    // It never goes back, and a page that waits for nothing gets none of it.
    answer({ session: "another" });
    await flushPromises();
    waits = false;
    capture(1); capture(0); capture(0);
    expect(clock()).toBe(asked);
  });

  it("stands as it will only once a plugin has its answer, so a picture taken of it has the plugin's item in the bar", async () => {
    let queued = true, give: (value: unknown) => void = () => {}, now = 5000;
    const frames: FrameRequestCallback[] = [];
    vi.spyOn(performance, "now").mockImplementation(() => now);
    vi.mocked(window.requestAnimationFrame).mockImplementation((frame) => frames.push(frame));
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === "preview_cards") return "[]";
      if (name !== "preview_next_action" || !queued) return response(name, result, types, args);
      queued = false; return JSON.stringify({ service: "esphome.screen_plugin", event: true, data: { plugin: "rain", body: '{"ask":"fetch:rain","re":1}' } });
    });
    vi.mocked(send).mockImplementation((path) => (path === "firmware-preview/ask" ? new Promise((resolve) => { give = resolve; }) : Promise.resolve(bundle())) as any);
    const made = await preview(720, 720, {}, { pluginsOf: { id: "hall" } } as any);
    const frame = () => { now += 1100; frames.splice(0).forEach((run) => run(now)); };
    frame();
    expect(made.emitted("ready")).toHaveLength(1);
    expect(made.emitted("rested")).toBeUndefined();
    give({ op: "plugin", p: "rain", m: { re: 1, ok: true } });
    await flushPromises();
    frame();
    expect(made.emitted("rested")!.length).toBeGreaterThan(0);
  });

  it("goes by the page whose tile a plugin's item in the bar reads from, unseen, before it shows the home page", async () => {
    const frames: FrameRequestCallback[] = [];
    let now = 5000, queued = false, page = 0, give: (value: unknown) => void = () => {};
    vi.spyOn(performance, "now").mockImplementation(() => now);
    vi.mocked(window.requestAnimationFrame).mockImplementation((frame) => frames.push(frame));
    const turned: number[] = [];
    vi.mocked(createModule).mockResolvedValue({ ...firmware, _preview_page: () => page,
      _preview_show: (at: number) => { page = at; turned.push(at); queued = at === 1; return 1; } } as any);
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name === "preview_cards") return "[]";
      if (name !== "preview_next_action" || !queued) return response(name, result, types, args);
      queued = false; return JSON.stringify({ service: "esphome.screen_plugin", event: true, data: { plugin: "rain", body: '{"ask":"fetch:rain","re":1}' } });
    });
    vi.mocked(send).mockImplementation((path) => (path === "firmware-preview/ask" ? new Promise((resolve) => { give = resolve; }) : Promise.resolve(bundle())) as any);
    const bar = (trailing: unknown[]) => ({ leading: [], title: { source: "screen" }, trailing });
    const rain = { id: "t1", content: { kind: "plugin", plugin: "rain", tile: "map" }, placement: {}, appearance: {}, interaction: {} };
    doc.document = { title: "Hall", homePageId: "a", pages: [{ id: "a", topbar: bar([{ id: "i", type: "plugin", item: "plugin:rain.soon" }]), tiles: [] }, { id: "b", topbar: bar([]), tiles: [rain] }] } as any;
    const made = await preview(720, 720, {}, { pluginsOf: { id: "hall" } } as any);
    const frame = () => { now += 1100; frames.splice(0).forEach((run) => run(now)); };
    frame();
    expect([turned, made.emitted("ready")]).toEqual([[1], undefined]);
    give({ op: "plugin", p: "rain", m: { re: 1, ok: true } });
    await flushPromises();
    frame(); frame();
    expect(turned).toEqual([1, 0]);
    expect(made.emitted("ready")).toHaveLength(1);
  });

  it("asks nothing of Home Assistant but pictures: an action the firmware makes is said not to have happened", async () => {
    const request = { service: "light.turn_on", call_id: 55, event: false, data: { entity_id: "light.test" }, templates: {} };
    let queued = true;
    firmware.ccall.mockImplementation((name, result, types, args) => {
      if (name !== "preview_next_action") return response(name, result, types, args);
      if (!queued) return "";
      queued = false; return JSON.stringify(request);
    });
    await preview();
    expect(vi.mocked(send).mock.calls.every(([path]) => path === "firmware-preview")).toBe(true);
    expect(firmware.ccall).toHaveBeenCalledWith("preview_action_response", null, ["number", "number", "string"], [55, 0, ""]);
  });

  it("draws a layout it is given, with the screen's settings, and says when its first frame is up", async () => {
    (firmware as any)._preview_settings = vi.fn();
    const editor = await preview(480, 480, { layout: { title: "Kitchen", pages: [] } }, { values: { page_buttons: false } });
    delete (firmware as any)._preview_settings;
    expect(vi.mocked(send).mock.calls[0][2]).toMatchObject({ layout: { title: "Kitchen" } });
    const told = firmware.ccall.mock.calls.find(([name]) => name === "preview_settings")!;
    expect(JSON.parse(String(told[3]![0]))).toMatchObject({ name: "Kitchen", values: { page_buttons: false } });
    expect(editor.emitted("ready")).toHaveLength(1);
    // What is looked at is a copy of the firmware's frame, scaled to its place.
    expect(editor.find(".firmware-preview canvas").exists()).toBe(true);
  });

  it("draws as often as a name that rolls by needs while one is there, and calmly otherwise", async () => {
    let moves = false, now = 1000;
    vi.spyOn(performance, "now").mockImplementation(() => now);
    firmware.ccall.mockImplementation((name, ...rest) => (name === "preview_cards" ? JSON.stringify([{ i: 0, moves }]) : response(name, ...rest)));
    await preview();
    const frames = async (ms: number) => {
      const before = firmware._preview_render.mock.calls.length;
      for (let at = 0; at < ms; at += 10) { now += 10; vi.mocked(window.requestAnimationFrame).mock.calls.at(-1)![0](now); }
      return firmware._preview_render.mock.calls.length - before;
    };
    await frames(1500);
    expect(await frames(1000)).toBeLessThanOrEqual(5);
    moves = true;
    await frames(1500);
    expect(await frames(1000)).toBeGreaterThanOrEqual(15);
  });

  it("draws the screen in the screens' language and its Dark mode, before the first layout and when they change", async () => {
    useInventoryStore().inventory = { screens: [], entities: [], language: { setting: "auto", effective: "nl", ha: "nl", languages: [] } } as any;
    const editor = await preview(480, 480, {}, { dark: true });
    const calls = firmware.ccall.mock.calls.map(([name, , , args]) => name === "preview_language" ? `language ${args?.[0]}` : name);
    expect(calls.indexOf("language nl")).toBeGreaterThanOrEqual(0);
    expect(calls.indexOf("language nl")).toBeLessThan(calls.indexOf("preview_receive"));
    expect(firmware._preview_dark).toHaveBeenLastCalledWith(1);
    await editor.setProps({ glass: glassWith({ columns: 2, dark: false }) });
    expect(firmware._preview_dark).toHaveBeenLastCalledWith(0);
    useInventoryStore().inventory = { ...useInventoryStore().inventory, language: { setting: "de", effective: "de", ha: "nl", languages: [] } } as any;
    await flushPromises();
    expect(firmware.ccall).toHaveBeenLastCalledWith("preview_language", "number", ["string"], ["de"]);
    // A new inventory in the same language (every few seconds) draws nothing again.
    const spoken = () => firmware.ccall.mock.calls.filter(([name]) => name === "preview_language").length;
    const before = spoken();
    useInventoryStore().inventory = { ...useInventoryStore().inventory, screens: [] } as any;
    await flushPromises();
    expect(spoken()).toBe(before);
  });

  it("shows a screen without a chosen language in English and in its light look", async () => {
    await preview();
    expect(firmware.ccall).toHaveBeenCalledWith("preview_language", "number", ["string"], ["en"]);
    expect(firmware._preview_dark).toHaveBeenLastCalledWith(0);
  });
});
