// The Preview: somebody walks through the screen with a finger (components/PreviewDialog.vue, composables/useWalk.ts). The
// firmware is a stand-in here; what a tap opens on the glass is the firmware's, and what it is answered is
// tests/test_preview_questions.py's.
import { flushPromises, mount, type VueWrapper } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
vi.mock("../src/wasm/firmware_preview.js", () => ({ default: vi.fn() }));
vi.mock("../src/api", async (actual) => ({ ...(await actual<typeof import("../src/api")>()), send: vi.fn(), api: vi.fn(), getJson: vi.fn(async () => []) }));
import { send } from "../src/api";
import FirmwarePreview from "../src/components/FirmwarePreview.vue";
import PreviewDialog from "../src/components/PreviewDialog.vue";
import { t } from "../src/i18n";
import { useDocumentStore } from "../src/stores/document";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useUiStore } from "../src/stores/ui";
import createModule from "../src/wasm/firmware_preview.js";
import { FakeEventSource, setHidden } from "./helpers/browser";
import { glassWith, serveFirmware } from "./helpers/firmware";

const REV = "1111111111111111";
let actions: Record<string, unknown>[] = [], settings: Record<string, unknown>[] = [], frame: (() => void) | undefined;
const heard = () => firmware.ccall.mock.calls.filter(([name]) => name === "preview_receive").map(([, , , args]) => JSON.parse(String(args?.[0])));
const answered = () => firmware.ccall.mock.calls.filter(([name]) => name === "preview_action_response").map(([, , , args]) => args);
const firmware = {
  HEAPU8: new Uint8Array(480 * 480 * 4), _preview_init: vi.fn(() => 1), _preview_time: vi.fn(), _preview_render: vi.fn(() => 0), _preview_frame: vi.fn(() => 0), _preview_dark: vi.fn(),
  _preview_touch: vi.fn(), _preview_cancel: vi.fn(), _preview_settings: vi.fn(), _preview_settings_controls: vi.fn(), _preview_next_setting: vi.fn(),
  _preview_page: vi.fn(() => 0), _preview_show: vi.fn(() => 1),
  ccall: vi.fn((name: string, _result?: unknown, _types?: unknown, args?: unknown[]): string => {
    if (name === "preview_next_action") return actions.length ? JSON.stringify(actions.shift()) : "";
    if (name === "preview_next_setting") return settings.length ? JSON.stringify(settings.shift()) : "";
    if (name === "preview_next_image") return "";
    if (name === "preview_cards") return "[]";
    if (name === "preview_fonts") return "1";
    return name === "preview_receive" && JSON.parse(String(args?.[0])).op === "hello" ? "Session:2222222222222222" : "Synced";
  }),
};
const page = (id: string, entityId: string) => ({ id, navigation: { excludeFromPagination: false }, topbar: { leading: [], title: { source: "screen" }, trailing: [] },
  tiles: [{ id: `t-${id}`, content: { kind: "entity", entityId }, placement: { row: 0, column: 0, rowSpan: 1, columnSpan: 1 }, appearance: {} }] });
const hall = () => ({ id: "text.hall", name: "Hall", online: true, firmware: "0.77.0", settings: { keys: ["brightness"], values: { brightness: 80, clock_24h: true } } }) as any;
let screen = hall();
let shown: VueWrapper | undefined;
let told: { done: boolean; messages: Record<string, unknown>[] } | Error;
async function open(walk = { control: false, page: undefined as string | undefined }) {
  shown = mount(FirmwarePreview, { attachTo: document.body, props: { glass: glassWith({ pluginsOf: screen }), walk } });
  await flushPromises(); await flushPromises();
  return shown;
}
const step = async () => { frame?.(); await flushPromises(); await flushPromises(); };
const taps = () => vi.mocked(send).mock.calls.filter(([path]) => path === "firmware-preview/tap").map(([, , body]) => body as Record<string, unknown>);

beforeEach(() => {
  vi.clearAllMocks();
  screen = hall();
  actions = []; settings = []; frame = undefined; told = { done: false, messages: [] };
  useInventoryStore().inventory = { screens: [screen], entities: [] } as any;
  useDocumentStore().document = { title: "Hall", homePageId: "a", pages: [page("a", "light.a"), page("b", "sensor.b")] } as any;
  vi.mocked(createModule).mockResolvedValue(firmware as any);
  serveFirmware();
  vi.mocked(send).mockImplementation(async (path) => {
    if (path === "firmware-preview") return { revision: REV, configuration: [{ op: "begin" }, { op: "commit" }], values: [{ op: "state", i: 0, state: "on" }] } as any;
    if (path === "firmware-preview/tap") { if (told instanceof Error) throw told; return told as any; }
    return {} as any;
  });
  vi.spyOn(window, "requestAnimationFrame").mockImplementation((next) => { frame = () => next(performance.now()); return 1; });
  vi.spyOn(window, "cancelAnimationFrame").mockImplementation(() => {});
  vi.spyOn(HTMLCanvasElement.prototype, "getContext").mockReturnValue({ putImageData: vi.fn(), clearRect: vi.fn(), drawImage: vi.fn() } as any);
  vi.stubGlobal("ImageData", class { constructor(public data: Uint8ClampedArray, public width: number, public height: number) {} });
});
afterEach(() => { shown?.unmount(); shown = undefined; document.body.replaceChildren(); });

describe("a finger on the Preview's glass", () => {
  it("is the firmware's own touch, at its place on the glass whatever size that is shown at", async () => {
    const glass = (await open()).element as HTMLElement;
    vi.spyOn(glass, "getBoundingClientRect").mockReturnValue({ left: 100, top: 50, width: 240, height: 240 } as DOMRect);
    const finger = (type: string, x: number, y: number, pointerId = 1) => { const event = new MouseEvent(type, { clientX: x, clientY: y, bubbles: true }) as any; Object.defineProperty(event, "pointerId", { value: pointerId }); glass.dispatchEvent(event); };
    finger("pointermove", 110, 60);
    expect(firmware._preview_touch).not.toHaveBeenCalled();
    finger("pointerdown", 220, 170); finger("pointermove", 160, 170); finger("pointerdown", 300, 100, 2); finger("pointerup", 160, 170);
    // A click of no time at all stays down long enough to be a tap, also once the browser has let the pointer go.
    finger("lostpointercapture", 160, 170);
    expect(firmware._preview_touch.mock.calls).toEqual([[240, 240, 1], [120, 240, 1]]);
    await vi.waitFor(() => expect(firmware._preview_touch.mock.calls).toEqual([[240, 240, 1], [120, 240, 1], [120, 240, 0]]));
    expect(firmware._preview_cancel).not.toHaveBeenCalled();
    // The next finger does not wait for it.
    finger("pointerdown", 220, 170); finger("pointerup", 220, 170); finger("pointerdown", 160, 170);
    expect(firmware._preview_touch.mock.calls.slice(3)).toEqual([[240, 240, 1], [240, 240, 0], [120, 240, 1]]);
    finger("pointerup", 160, 170);
    await vi.waitFor(() => expect(firmware._preview_touch).toHaveBeenCalledTimes(7));
    // One that is taken away was no tap.
    finger("pointerdown", 220, 170); finger("pointercancel", 220, 170);
    expect(firmware._preview_cancel).toHaveBeenCalledTimes(1);
  });

  it("opens a card that asks what it shows, and hands the firmware the app's answer, with nothing switched on", async () => {
    await open();
    told = { done: true, messages: [{ op: "history", entity: "sensor.b", view: 4 }] };
    actions.push({ service: "esphome.screen_history", event: true, call_id: 7, data: { entity: "sensor.b", hours: "24", view: "4" } });
    await step();
    expect(taps()).toEqual([{ control: false, revision: REV, shape: { width: 480, height: 480, columns: 3, rows: 3, board: "guition" },
      request: { service: "esphome.screen_history", event: true, call_id: 7, data: { entity: "sensor.b", hours: "24", view: "4" } } }]);
    expect(answered()).toEqual([[7, 1, ""]]);
    expect(heard().at(-1)).toMatchObject({ op: "history", view: 4, rev: REV });
    expect(shown!.emitted("held")).toBeUndefined();
  });

  it("does nothing at home without control, says so, and shows what is true again", async () => {
    await open();
    const states = () => heard().filter((packet) => packet.op === "state").length, before = states();
    actions.push({ service: "light.turn_off", call_id: 3, data: { entity_id: "light.a" } });
    await step();
    expect(shown!.emitted("held")).toHaveLength(1);
    // Not refused: nobody refused it. The state the firmware had is told once more.
    expect(answered()).toEqual([[3, 1, ""]]);
    expect(states()).toBe(before + 1);
  });

  it("goes to Home Assistant with control, and says why where that refuses it", async () => {
    await open({ control: true, page: undefined });
    told = { done: true, messages: [] };
    actions.push({ service: "light.turn_off", call_id: 3, data: { entity_id: "light.a" } });
    await step();
    expect(taps()[0]).toMatchObject({ control: true });
    told = new Error("No such lamp");
    actions.push({ service: "light.turn_on", call_id: 4, data: { entity_id: "light.a" } });
    await step();
    expect(answered()).toEqual([[3, 1, ""], [4, 0, "No such lamp"]]);
    expect(shown!.emitted("refusal")).toEqual([["No such lamp"]]);
    expect(shown!.emitted("held")).toBeUndefined();
  });

  it("changes a setting of the screen only with control, and leaves the clock to the pages", async () => {
    await open();
    const said = () => JSON.parse(String(firmware.ccall.mock.calls.filter(([name]) => name === "preview_settings").at(-1)![3]![0]));
    expect(said()).toMatchObject({ name: "Hall", firmware: "0.77.0", values: { brightness: 80 } });
    expect(said().values).not.toHaveProperty("clock_24h");
    expect(firmware._preview_settings_controls).toHaveBeenLastCalledWith(0);
    const changes = () => vi.mocked(send).mock.calls.filter(([path]) => String(path).startsWith("screens/"));
    settings.push({ key: "brightness", value: 40 });
    await step();
    expect([changes(), shown!.emitted("held")?.length]).toEqual([[], 1]);
    await shown!.setProps({ walk: { control: true } });
    expect(firmware._preview_settings_controls).toHaveBeenLastCalledWith(1);
    settings.push({ key: "brightness", value: 40 });
    await step();
    expect(changes()).toEqual([["screens/text.hall/settings", "PUT", { settings: { brightness: 40 } }]]);
  });

  it("starts on the page somebody is at, and holds its streams only while it is looked at", async () => {
    await open({ control: true, page: "b" });
    expect(firmware._preview_show).toHaveBeenCalledWith(1);
    const live = () => FakeEventSource.streams.filter((stream) => stream.readyState !== FakeEventSource.CLOSED).map((stream) => stream.url.split("?")[0]).sort();
    expect(live()).toEqual(["api/firmware-preview/events", "api/screens/text.hall/extras/events"]);
    setHidden(true);
    await flushPromises();
    expect(live()).toEqual([]);
    setHidden(false);
    await flushPromises();
    expect(live()).toHaveLength(2);
    // The inventory replaced whole, as at every push, is no reason to ask for the extras again.
    const opened = FakeEventSource.streams.filter((stream) => stream.url.includes("/extras/")).length;
    useInventoryStore().inventory = { screens: [{ ...screen }], entities: [] } as any;
    await flushPromises();
    expect(FakeEventSource.streams.filter((stream) => stream.url.includes("/extras/"))).toHaveLength(opened);
    shown!.unmount(); shown = undefined;
    expect(live()).toEqual([]);
  });
});

describe("the Preview's window", () => {
  it("starts with nothing at home in reach, and says what happened to a tap", async () => {
    useScreenStore().selected = "text.hall";
    useInventoryStore().inventory.screens = [{ ...screen, shape: { width: 480, height: 480, columns: 2, rows: 3, dpi: 170, board: "guition", look: "standard" } }] as any;
    useUiStore().previewOpen = true;
    const stub = { name: "FirmwarePreview", props: ["glass", "layout", "walk"], emits: ["ready", "held", "refusal", "failed"], template: "<i class=\"glass-stub\" />" };
    shown = mount(PreviewDialog, { attachTo: document.body, global: { stubs: { FirmwarePreview: stub } } });
    await flushPromises();
    const glass = shown.findComponent({ name: "FirmwarePreview" }) as any, words = () => document.body.textContent!;
    expect(glass.props("walk").control).toBe(false);
    expect(words()).toContain(t("editor.preview.drawing"));
    glass.vm.$emit("ready"); await flushPromises();
    expect(words()).not.toContain(t("editor.preview.drawing"));
    glass.vm.$emit("held"); await flushPromises();
    expect(words()).toContain(t("editor.preview.held"));
    glass.vm.$emit("refusal", "No such lamp"); await flushPromises();
    expect(words()).toContain(t("editor.preview.action_error", { message: "No such lamp" }));
    (document.querySelector(".preview-control [role=switch]") as HTMLElement).click(); await flushPromises();
    expect(glass.props("walk").control).toBe(true);
    (document.querySelector("#preview-close") as HTMLElement).click(); await flushPromises();
    expect(useUiStore().previewOpen).toBe(false);
  });
});
