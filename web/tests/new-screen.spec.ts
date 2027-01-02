// New screen (app 0.4.103, components/InstallerView.vue and components/install/): one question a step, only the steps a
// screen needs, the cable asked before any port, and the installation followed until Home Assistant has the screen
// working. What it sends is the profile it always sent (model/installer.ts profileRequest).
import { readFileSync } from "node:fs";
import { mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import InstallerView from "../src/components/InstallerView.vue";
import { t } from "../src/i18n";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useSessionStore } from "../src/stores/session";
import { useUiStore } from "../src/stores/ui";
import type { Unfinished } from "../src/model/unfinished";
import type { Inventory } from "../src/types";

// What New screen gets for each board (firmware.BOARD_CHOICES), made from boards.json the way the add-on makes it.
const SHAPES = JSON.parse(readFileSync("../screen_manager/app/boards.json", "utf8"));
const BOARD_CHOICES = Object.fromEntries(Object.entries(SHAPES).filter(([key, shape]: [string, any]) => shape.board === key)
  .map(([key, shape]: [string, any]) => [key, {
    square: shape.width === shape.height, orientations: shape.orientations, width: shape.width, height: shape.height, dpi: shape.dpi,
    camera: Boolean(shape.camera), dimmable: shape.dimmable ?? true, can_standby: shape.can_standby ?? true, chip: shape.chip, ...shape.catalog,
  }]));

const ESP = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_AA-if00";
const ZIGBEE = "/dev/serial/by-id/usb-ITead_Sonoff_Zigbee_3.0_USB_Dongle_Plus_9c2a-if00-port0";
const flush = async () => { for (let i = 0; i < 4; i++) await Promise.resolve(); await new Promise((done) => setTimeout(done, 0)); };

type Addon = { ports?: string[]; wifi?: any; job?: any; suggested?: any[]; taken?: any; shops?: any[]; areas?: any[]; prebuilt?: any; profiles?: any[] };
function addon({ ports = [ESP], wifi = { state: "ready", missing: [] }, job = null, suggested = [], taken = { nodes: [], prefixes: [] }, shops = [], areas = [], prebuilt = { state: "off" }, profiles = [] }: Addon = {}) {
  const calls: { url: string; method: string; body?: any }[] = [];
  const pending: Unfinished = { file: "hall.yaml", friendly: "Hall", node: "hall", installed: true, seen: false };
  vi.stubGlobal("fetch", vi.fn((url: string, options: any = {}) => {
    const method = options.method || "GET", path = String(url);
    calls.push({ url: path, method, body: options.body ? JSON.parse(options.body) : undefined });
    const asked = calls.some((c) => c.url.endsWith("firmware/profiles"));
    if (path.endsWith("api/firmware")) return Promise.resolve({ ok: true, json: () => Promise.resolve({ available: true, ports, profiles, logs: [], wifi, boards: BOARD_CHOICES, taken, areas, job: asked ? job : null }) });
    if (/firmware\/builds\/\d+\/log$/.test(path)) return Promise.resolve({ ok: true, json: () => Promise.resolve({ build: job, logs: [] }) });
    if (path.includes("inventory")) return Promise.resolve({ ok: true, json: () => Promise.resolve({ ...useInventoryStore().inventory, line: asked && job ? [job] : [] }) });
    if (path.endsWith("api/shops")) return Promise.resolve({ ok: true, json: () => Promise.resolve({ shops }) });
    if (path.endsWith("plugins/suggested")) return Promise.resolve({ ok: true, text: () => Promise.resolve(JSON.stringify({ plugins: suggested })), json: () => Promise.resolve({ plugins: suggested }) });
    if (/\/prebuilt(\?|$)/.test(path)) return Promise.resolve({ ok: true, text: () => Promise.resolve(JSON.stringify(prebuilt)), json: () => Promise.resolve(prebuilt) });
    if (method === "DELETE") taken = { nodes: [], prefixes: [] };
    const answer = path.endsWith("firmware/profiles") ? { file: "hall.yaml", api_key: "k", build: job } : path.endsWith("firmware/jobs") ? job : { state: "ready" };
    return Promise.resolve({ ok: true, text: () => Promise.resolve(JSON.stringify(answer)), json: () => Promise.resolve(answer) });
  }));
  const profile = () => calls.filter((c) => c.url.endsWith("firmware/profiles")).at(-1)?.body;
  return { calls, pending, profile };
}
async function open(options: Addon = {}) {
  const added = addon(options);
  // The steps change with a transition; jsdom runs none, so it is the plain switch here.
  const view = mount(InstallerView, { global: { stubs: { transition: true } } });
  await flush();
  return { view, ...added };
}
const at = (view: ReturnType<typeof mount>) => view.find("[data-step]").attributes("data-step");
async function next(view: ReturnType<typeof mount>) { await view.find("#setup-next").trigger("click"); await flush(); }
async function choose(view: ReturnType<typeof mount>, key: string) {
  if (!view.find(`input[name="board"][value="${key}"]`).exists()) await view.find("#board-other").trigger("click");
  await view.find(`input[name="board"][value="${key}"]`).setValue();
  await flush();
}
async function submit(view: ReturnType<typeof mount>) { await view.find("#install-form").trigger("submit"); await flush(); }

beforeEach(() => {
  Element.prototype.scrollIntoView ||= () => {};   // jsdom has none; the list of rooms scrolls to its chosen line
  useInventoryStore().inventory = { csrf: "t", connected: true, screens: [], pending: [],
    entities: [{ id: "light.a", name: "A", area: "Kitchen" }, { id: "light.b", name: "B", area: "Kitchen" }, { id: "light.c", name: "C", area: "Hall" }] } as unknown as Inventory;
});

describe("New screen, one question a step", () => {
  it("walks a square board without versions: screen, name, cable, the way, with Back and Continue", async () => {
    const { view } = await open();
    expect(at(view)).toBe("board");
    expect(view.findAll(".ob-dots li")).toHaveLength(4);
    await next(view);
    expect(at(view)).toBe("name");
    // No name, no step on; the name shows on the drawing of the screen as it is typed.
    expect(view.find("#setup-next").attributes("disabled")).toBeDefined();
    await view.find("#friendly_name").setValue("Hall");
    expect(view.find(".ob-hero .da-name").text()).toBe("Hall");
    await next(view);
    expect(at(view)).toBe("cable");
    await view.find("#setup-back").trigger("click");
    expect(at(view)).toBe("name");
    await next(view);
    await next(view);
    expect(at(view)).toBe("connect-ha");
    expect(view.find("#install-go").exists()).toBe(true);
    expect(view.find("#setup-next").exists()).toBe(false);
  });

  it("offers the screens the website has a shop link for under the recommended boards, and nothing without one", async () => {
    const shop = { board: "reterminald1001", name: "reTerminal D1001", shop: "Seeed Studio", url: "https://shop.example/d1001?ref=t", discount: "5% off", code: "CODE5", photo: true };
    const { view } = await open({ shops: [shop] });
    const panel = view.find(".ob-shops");
    expect(panel.find("h2").text()).toBe(t("editor.installer.shops.title"));
    expect(panel.find(".ob-shop-words b").text()).toBe("reTerminal D1001 · 8 inch");
    const buy = panel.find(".ob-shop-buy");
    expect(buy.attributes("href")).toBe(shop.url);
    expect(buy.attributes("rel")).toContain("sponsored");
    expect(buy.text()).toBe(t("editor.installer.shops.buy_discount", { discount: t("editor.installer.shops.off", { n: "5" }) }));
    expect(panel.find("img").attributes("src")).toBe("api/shops/reterminald1001/photo");
    expect(panel.find(".ob-shops-note").text()).toContain("CODE5");
    view.unmount();
    const { view: plain } = await open();
    expect(plain.find(".ob-shops").exists()).toBe(false);
  });

  it("shows the recommended boards large, and every board in a list to search behind another screen", async () => {
    const { view } = await open();
    const recommended = view.findAll('input[name="board"]').map((input) => input.attributes("value"));
    expect(recommended).toEqual(["guition", "jc8012p4a1v3", "reterminald1001", "sensecapd1", "waveshare101v3"]);
    expect(view.find(".ob-soon").text()).toBe("More to come soon.");
    expect((view.find('input[value="guition"]').element as HTMLInputElement).checked).toBe(true);
    await view.find("#board-other").trigger("click");
    expect(at(view)).toBe("board-list");
    const names = () => view.findAll(".ob-row-words b").map((b) => b.text());
    await view.find("#board-search").setValue("2432S028");
    expect(names()).toContain("CYD · 2.8 inch");
    await view.find("#board-search").setValue("nothing like it");
    expect(view.find(".pick-none").text()).toContain("nothing like it");
    await view.find("#board-search").setValue("");
    // How far a board has been tried, in plain words, on the ones not proven: whichever board the data still marks so.
    const untried = Object.keys(BOARD_CHOICES).find((key) => BOARD_CHOICES[key].status === "experimental");
    expect(untried).toBeTruthy();
    expect(view.find(`input[value="${untried}"]`).element.closest("label")!.textContent).toContain("Experimental");
    expect(view.find('input[value="cyd"]').element.closest("label")!.querySelector(".ob-tag")).toBeNull();
    // Back closes the list before it leaves the step.
    await view.find("#setup-back").trigger("click");
    expect(at(view)).toBe("board");
  });

  it("asks which version a screen of several is, and sends it", async () => {
    const { view, profile } = await open();
    await choose(view, "jc8012p4a1v3");
    await next(view);
    expect(at(view)).toBe("model");
    const models = view.findAll("#board-model .ob-row");
    expect(models.map((row) => row.find("b").text())).toEqual(["JC8012P4A1", "JC8012P4A1 V3", "JC8012P4A1 V2"]);
    expect(models[1].text()).toContain(t("editor.installer.flow.model_usual"));
    await models[0].find("input").setValue();
    await next(view);
    await view.find("#friendly_name").setValue("Hall");
    while (at(view) !== "connect-ha") await next(view);
    await submit(view);
    expect(profile().board).toBe("jc8012p4a1");
  });

  it("asks a board's own choice with the version, and sends only one that differs", async () => {
    const { view, profile } = await open();
    await choose(view, "cyd");
    await next(view);
    expect(at(view)).toBe("model");
    expect(view.find("#choice-DISPLAY_MODEL legend").text()).toBe("Display controller");
    const options = view.findAll("#choice-DISPLAY_MODEL .ob-row");
    expect(options.map((option) => option.find("b").text())).toEqual(["ILI9341", "ST7789V"]);
    await options[1].find("input").setValue();
    await next(view);
    await view.find("#friendly_name").setValue("Hall");
    // Glass that is not square asks which way it hangs, each way drawn with the tiles of its page.
    await next(view);
    expect(at(view)).toBe("hang");
    const ways = view.findAll("#orientation-fields .ob-card");
    expect(ways.map((way) => way.find("b").text())).toEqual(["Lying down", "Standing up"]);
    expect(ways[0].findAll(".da-tile")).toHaveLength(6);
    await ways[1].find("input").setValue();
    while (at(view) !== "connect-ha") await next(view);
    await submit(view);
    expect(profile()).toMatchObject({ board: "cyd", orientation: "portrait", choices: { DISPLAY_MODEL: "ST7789V" }, name: "hall" });
    expect(profile().grid).toBeUndefined();
  });

  it("offers the rooms of the home as names, and holds the step while another screen has the name", async () => {
    const { view } = await open({ taken: { nodes: ["hall"], prefixes: ["living_room"] } });
    await next(view);
    expect(view.findAll("#room-names .ob-chip").map((chip) => chip.text())).toEqual(["Kitchen", "Hall"]);
    await view.findAll("#room-names .ob-chip")[0].trigger("click");
    expect((view.find("#friendly_name").element as HTMLInputElement).value).toBe("Kitchen");
    await view.find("#friendly_name").setValue("Living room");
    expect(view.find("#name-taken").exists()).toBe(true);
    expect(view.find("#setup-next").attributes("disabled")).toBeDefined();
    await view.find("#friendly_name").setValue("Hall");
    expect(view.find("#node-taken").exists()).toBe(true);
    await view.find("#friendly_name").setValue("Kitchen");
    expect(view.find("#setup-next").attributes("disabled")).toBeUndefined();
  });

  const AREAS = [{ id: "kitchen", name: "Kitchen", floor: "Ground floor" }, { id: "living_room", name: "Living room" }];
  const room = (view: ReturnType<typeof mount>) => view.find("#room-value").text();
  // The list opens in a portal on the page itself.
  async function openRooms(view: ReturnType<typeof mount>, typed = "") {
    await view.find("#room-pick").trigger("click"); await flush();
    const search = document.querySelector<HTMLInputElement>("#room-search")!;
    if (typed) { search.value = typed; search.dispatchEvent(new Event("input", { bubbles: true })); await flush(); }
    return [...document.querySelectorAll<HTMLElement>(".ui-picker .ui-menu-item")];
  }
  async function pickLine(line: HTMLElement) { line.click(); await flush(); }

  it("asks which room it is in: the one its name speaks of, until someone picks another or none", async () => {
    const { view, profile } = await open({ areas: AREAS });
    await next(view);
    expect(room(view)).toBe(t("editor.installer.flow.room_choose"));
    await view.find("#friendly_name").setValue("Living room wall");
    expect(room(view)).toBe("Living room");
    await view.find("#friendly_name").setValue("Kitchen wall");
    expect(room(view)).toBe("Kitchen");
    let lines = await openRooms(view);
    expect(lines.map((line) => line.querySelector(".ui-menu-text")!.textContent)).toEqual(["Kitchen", "Living room", t("editor.installer.flow.room_none")]);
    expect(lines[0].querySelector(".ui-menu-end")!.textContent).toBe("Ground floor");
    await pickLine(lines[1]);
    expect(room(view)).toBe("Living room");
    // Picked by hand, the name no longer changes it.
    await view.find("#friendly_name").setValue("Kitchen");
    expect(room(view)).toBe("Living room");
    while (at(view) !== "connect-ha") await next(view);
    await submit(view);
    expect(profile().area).toEqual({ id: "living_room" });
    view.unmount();
    const again = await open({ areas: AREAS });
    await next(again.view);
    await again.view.find("#friendly_name").setValue("Kitchen");
    lines = await openRooms(again.view);
    await pickLine(lines[2]);
    expect(room(again.view)).toBe(t("editor.installer.flow.room_choose"));
    while (at(again.view) !== "connect-ha") await next(again.view);
    await submit(again.view);
    expect(again.profile().area).toBeUndefined();
    again.view.unmount();
  });

  it("adds a room that is not there yet by typing it, and never one that is", async () => {
    const { view, profile } = await open({ areas: AREAS });
    await next(view);
    await view.find("#friendly_name").setValue("Hall");
    let lines = await openRooms(view, "living ROOM");
    expect(lines).toHaveLength(1);
    expect(lines[0].classList.contains("ui-picker-add")).toBe(false);
    await view.find("#room-pick").trigger("click"); await flush();
    lines = await openRooms(view, " Pantry ");
    expect(lines.map((line) => line.textContent!.trim())).toEqual([expect.stringContaining(t("editor.installer.flow.room_add", { name: "Pantry" }))]);
    await pickLine(lines[0]);
    expect(room(view)).toBe("Pantry");
    expect(view.find("#room-pick small").text()).toBe(t("editor.installer.flow.room_new"));
    while (at(view) !== "connect-ha") await next(view);
    await submit(view);
    expect(profile().area).toEqual({ name: "Pantry" });
    view.unmount();
  });

  it("keeps the device name under More options and asks nothing about the grid: a screen starts with its board's best", async () => {
    const { view, profile } = await open();
    await next(view);
    expect(view.find("#more-box").exists()).toBe(false);
    await view.find("#more-options").trigger("click");
    await view.find("#friendly_name").setValue("Hall");
    expect((view.find("#node-name").element as HTMLInputElement).value).toBe("hall");
    expect(view.findAll("#board-abilities li").length).toBeGreaterThan(0);
    expect(view.find("#more-box").text()).not.toContain(t("editor.grid.columns"));
    while (at(view) !== "connect-ha") await next(view);
    await submit(view);
    expect(profile()).toMatchObject({ board: "guition", name: "hall" });
    expect(profile().grid).toBeUndefined();
  });

  it("asks about the plugins for the hardware, each on, and sends what was turned off as declined", async () => {
    const camera = { id: "screen_camera", name: { en: "Screen camera" }, summary: { en: "The camera of the screen." }, version: "0.7.0", why: "camera", image: null };
    const gps = { id: "gps_fix", name: { en: "GPS" }, summary: { en: "Where the screen is." }, version: "1.0.0", why: "camera", image: null };
    const { view, profile } = await open({ suggested: [camera, gps] });
    await next(view);
    await view.find("#friendly_name").setValue("Hall");
    await next(view);
    expect(at(view)).toBe("plugins");
    const rows = view.findAll("#install-plugins li");
    expect(rows.map((row) => row.classes("chosen"))).toEqual([true, true]);
    expect(rows[0].text()).toContain("Screen camera");
    await rows[1].find('[role="switch"]').trigger("click");
    await flush();
    while (at(view) !== "connect-ha") await next(view);
    await submit(view);
    expect(profile().plugins).toEqual({ add: ["screen_camera"], declined: ["gps_fix"] });
  });

  it("asks the Wi-Fi only when ESPHome has none, and sends it with the profile", async () => {
    const { view, profile } = await open({ wifi: { state: "new", missing: ["wifi_ssid", "wifi_password"] } });
    expect(view.findAll(".ob-dots li")).toHaveLength(5);
    await next(view);
    await view.find("#friendly_name").setValue("Hall");
    await next(view);
    expect(at(view)).toBe("wifi");
    expect(view.find("#setup-next").attributes("disabled")).toBeDefined();
    await view.find("#wifi_ssid").setValue("Home");
    await view.find("#wifi_password").setValue("pw");
    await next(view);
    await next(view);
    await submit(view);
    expect(profile()).toMatchObject({ wifi_ssid: "Home", wifi_password: "pw" });
  });
});

describe("New screen, the quick start (docs/PREBUILT.md)", () => {
  const CAMERA = { id: "screen_camera", name: { en: "Screen camera" }, summary: { en: "The camera of the screen." }, version: "0.8.0", why: "camera", image: null };
  async function toWay(prebuilt: any, more: Addon = {}) {
    const opened = await open({ prebuilt, ...more });
    await next(opened.view);
    await opened.view.find("#friendly_name").setValue("Hall");
    await next(opened.view);
    expect(at(opened.view)).toBe("way");
    return opened;
  }
  const chosen = (view: ReturnType<typeof mount>) => view.find(".way-card.chosen").attributes("data-way");

  it("is chosen when it is there, brings its own plugins, and is sent with the profile", async () => {
    const { view, profile } = await toWay({ state: "ready", plugins: [{ id: "screen_camera", version: "0.8.0" }] }, { suggested: [CAMERA] });
    expect(chosen(view)).toBe("quick");
    expect(view.find('[data-way="quick"]').text()).toContain(t("editor.installer.flow.way.points.camera"));
    expect(view.find('[data-way="build"]').text()).toContain(t("editor.installer.flow.way.points.slow"));
    await next(view);
    expect(at(view)).toBe("cable");
    await next(view);
    await submit(view);
    expect(profile().prebuilt).toBe(true);
    expect(profile().plugins).toBeUndefined();
  });

  const FULL = { id: "full", state: "ready", size: 5, adds: [{ ...CAMERA, id: "voice_assist", name: { en: "Voice assistant" }, summary: { en: "Talk to it." } },
    { ...CAMERA, id: "tap_sound", name: { en: "Tap sound" }, summary: { en: "A soft tick." } }] };
  const CABLE = async (view: ReturnType<typeof mount>) => { await next(view); await next(view); await submit(view); };

  it("offers another edition by the plugins in it, off until a person wants it", async () => {
    const { view, profile } = await toWay({ state: "ready", editions: [FULL] });
    const row = view.find('[data-edition="full"]');
    expect(row.text()).toContain("Voice assistant and Tap sound");
    expect(row.text()).toContain(t("editor.installer.flow.way.extras.hint"));
    expect(row.find('[role="switch"]').attributes("aria-checked")).toBe("false");
    await CABLE(view);
    expect(profile().prebuilt).toBe(true);
    expect(profile().edition).toBeUndefined();
  });

  it("sends the edition a person turned on, and none with a build of their own", async () => {
    const { view, profile } = await toWay({ state: "ready", editions: [FULL] });
    await view.find("#edition-full").trigger("click");
    await flush();
    expect(view.find("#edition-full").attributes("aria-checked")).toBe("true");
    await view.find('input[name="way"][value="build"]').setValue();
    await flush();
    expect(view.find(".way-extras").exists()).toBe(false);
    await view.find('input[name="way"][value="quick"]').setValue();
    await flush();
    await CABLE(view);
    expect(profile()).toMatchObject({ prebuilt: true, edition: "full" });
  });

  it("has one edition on at a time, and shows one GitHub is still making", async () => {
    const other = { ...FULL, id: "quiet" }, coming = { ...FULL, id: "later", state: "building" }, gone = { ...FULL, id: "gone", state: "missing" };
    const { view } = await toWay({ state: "ready", editions: [FULL, other, coming, gone] });
    expect(view.findAll("[data-edition]").map((row) => row.attributes("data-edition"))).toEqual(["full", "quiet", "later"]);
    expect(view.find("#edition-later").attributes("disabled")).toBeDefined();
    expect(view.find('[data-edition="later"]').text()).toContain(t("editor.installer.flow.way.extras.building"));
    await view.find("#edition-full").trigger("click");
    await view.find("#edition-quiet").trigger("click");
    await flush();
    expect(["full", "quiet"].map((id) => view.find(`#edition-${id}`).attributes("aria-checked"))).toEqual(["false", "true"]);
  });

  it("asks about the plugins when a person builds it themselves", async () => {
    const { view } = await toWay({ state: "ready" }, { suggested: [CAMERA] });
    await view.find('input[name="way"][value="build"]').setValue();
    await flush();
    expect(chosen(view)).toBe("build");
    await next(view);
    expect(at(view)).toBe("plugins");
  });

  it.each(["building", "missing", "language"])("says why it is not there (%s), and building goes on as always", async (state) => {
    const { view, profile } = await toWay({ state });
    expect(chosen(view)).toBe("build");
    expect(view.find('input[name="way"][value="quick"]').attributes("disabled")).toBeDefined();
    expect(view.find("#way-why").text()).toContain(t(`editor.installer.flow.way.why.${state}`));
    await next(view);
    await next(view);
    await submit(view);
    expect(profile().prebuilt).toBeUndefined();
  });
});

describe("New screen, where the cable is", () => {
  async function toCable(options: Addon = {}) {
    const opened = await open(options);
    await next(opened.view);
    await opened.view.find("#friendly_name").setValue("Hall");
    await next(opened.view);
    return opened;
  }
  it("asks in this computer or in Home Assistant before any port, Home Assistant first where this browser cannot write", async () => {
    const { view } = await toCable();
    expect(at(view)).toBe("cable");
    expect(view.findAll("#install-cable .ob-card").map((card) => card.attributes("data-cable"))).toEqual(["ha", "here"]);
    expect(view.find('[data-cable="ha"]').classes()).toContain("chosen");
    expect(view.find('[data-cable="ha"] .ca-mark').exists()).toBe(true);
    // In this computer, where this browser cannot write a screen: a file instead, said before the way.
    await view.find('input[name="cable"][value="here"]').setValue();
    // In red, with the reason (this page is on plain http) and Chrome's setting for it, so nobody takes the file for how
    // it always goes.
    expect(view.find("#no-usb").attributes("data-support")).toBe("insecure");
    expect(view.find("#no-usb h2").text()).toContain(t("editor.installer.no_usb.insecure_title"));
    expect(view.find("#no-usb-flag-link").text()).toBe("chrome://flags/#unsafely-treat-insecure-origin-as-secure");
    await next(view);
    expect(at(view)).toBe("connect-here");
    expect(view.find("#install-go").text()).toBe(t("editor.installer.flow.go_download"));
  });

  it("picks the screen among the ports of Home Assistant, and keeps a Zigbee stick out of the way", async () => {
    const { view, profile } = await toCable({ ports: [ZIGBEE, ESP] });
    await next(view);
    expect(view.find("#ha-found").text()).toContain("Espressif USB JTAG serial debug unit AA");
    expect(view.find("#ha-others summary").text()).toContain("1 other device");
    await submit(view);
    expect(profile().target).toBe(ESP);
  });

  it("waits for the screen when nothing is plugged in, and asks which one when there are more", async () => {
    const none = await toCable({ ports: [ZIGBEE] });
    await next(none.view);
    expect(none.view.find("#ha-waiting").exists()).toBe(true);
    expect(none.view.find("#install-go").attributes("disabled")).toBeDefined();
    const two = "/dev/serial/by-id/usb-1a86_USB_Single_Serial_54FC-if00";
    const more = await toCable({ ports: [ESP, two] });
    await next(more.view);
    expect(more.view.find("h1").text()).toBe(t("editor.installer.flow.ha_which"));
    expect(more.view.find("#install-go").attributes("disabled")).toBeDefined();
    await more.view.findAll("#ha-ports input")[1].setValue();
    expect(more.view.find("#install-go").attributes("disabled")).toBeUndefined();
    await submit(more.view);
    expect(more.profile().target).toBe(two);
  });

  it("saves it for later, or builds a file instead, from wherever the cable is", async () => {
    const later = await toCable();
    await later.view.find("#install-later").trigger("click");
    await flush();
    expect(later.profile().target).toBe("");
    expect(later.view.find("#progress-title").text()).toBe(t("editor.installer.flow.saved_title", { name: "Hall" }));
    const file = await toCable();
    await next(file.view);
    await file.view.find("#install-download").trigger("click");
    await flush();
    expect(file.profile().target).toBe("download");
  });

  it("writes another network before it makes the profile", async () => {
    const { view, calls } = await toCable();
    await next(view);
    await view.find("#wifi-other").trigger("click");
    await view.find("#wifi_ssid").setValue("Home");
    await view.find("#wifi_password").setValue("secret");
    await submit(view);
    const writes = calls.filter((c) => c.method !== "GET");
    expect(writes.map((c) => [c.url, c.method])).toEqual([["api/firmware/wifi", "PUT"], ["api/firmware/profiles", "POST"]]);
    expect(writes[0].body).toEqual({ wifi_ssid: "Home", wifi_password: "secret" });
    expect(writes[1].body.wifi_password).toBeUndefined();
  });
});

describe("New screen, until the screen works", () => {
  const built = { id: 2, by: "install", file: "hall.yaml", action: "install", state: "success", asked: 1, started: 2, finished: 3 };
  async function installed(job: any = built) {
    const opened = await open({ job });
    await next(opened.view);
    await opened.view.find("#friendly_name").setValue("Hall");
    await next(opened.view);
    await next(opened.view);
    await submit(opened.view);
    return opened;
  }
  const steps = (view: ReturnType<typeof mount>) => view.findAll("#follow-steps li").map((li) => `${li.attributes("data-step")}:${li.classes()[0]}`);

  it("is not done when the firmware is on: it follows the screen onto the Wi-Fi and into Home Assistant, then says it is ready", async () => {
    vi.useFakeTimers({ shouldAdvanceTime: true });
    try {
      const { view, pending } = await installed();
      expect(steps(view)).toEqual(["build:done", "write:done", "wifi:running", "ha:waiting"]);
      expect(view.find("#progress-title").text()).toBe(t("editor.installer.flow.now.wifi", { name: "Hall" }));
      expect(view.find("#install-pages").exists()).toBe(false);
      useInventoryStore().inventory.pending = [{ ...pending, seen: true }];
      await flush();
      expect(steps(view)).toEqual(["build:done", "write:done", "wifi:done", "ha:running"]);
      expect(view.find("#progress-title").text()).toBe(t("editor.installer.flow.now.ha", { name: "Hall" }));
      // In Home Assistant but not online yet: still not ready.
      useInventoryStore().inventory.screens = [{ id: "hall", name: "Hall", node: "hall", online: false, layout: { tiles: [] } } as any];
      await flush();
      expect(view.find("#install-pages").exists()).toBe(false);
      useInventoryStore().inventory.screens = [{ id: "hall", name: "Hall", node: "hall", online: true, layout: { tiles: [] } } as any];
      await flush();
      expect(view.find("#progress-title").text()).toBe(t("editor.installer.flow.ready_title", { name: "Hall" }));
      expect(view.find("#install-pages").exists()).toBe(true);
      expect(view.find("#follow-steps").exists()).toBe(false);
      // A step of the board done before this installation has no page, and is named here.
      const done = { id: "buzzer", kind: "chip_firmware", state: "done", found: "1.0.0" };
      useInventoryStore().inventory.screens = [{ id: "hall", name: "Hall", node: "hall", online: true, layout: { tiles: [] }, steps: [done] } as any];
      await flush();
      expect(view.find("#ready-recap [data-step=buzzer]").text()).toContain(t("editor.steps.buzzer.done_title"));
    } finally { vi.useRealTimers(); }
  });

  it("opens the first layout on the new screen, and nowhere when the person stays with another screen's changes", async () => {
    for (const goes of [true, false]) {
      useUiStore().autoLayoutOpen = false;
      const { view } = await installed();
      useInventoryStore().inventory.screens = [{ id: "hall", name: "Hall", node: "hall", online: true, layout: { tiles: [] } } as any];
      await flush();
      const select = vi.spyOn(useSessionStore(), "select").mockImplementation(async (id) => { if (goes) useScreenStore().selected = id; });
      useScreenStore().selected = "kitchen";
      await view.find("#install-pages").trigger("click");
      await flush();
      expect(select).toHaveBeenCalledWith("hall");
      expect(useUiStore().autoLayoutOpen).toBe(goes);
      view.unmount();
    }
  });

  it("asks the screen on after its chip has its firmware, and shows the step that brings", async () => {
    vi.useFakeTimers({ shouldAdvanceTime: true });
    const before = globalThis.fetch;
    try {
      const { view } = await installed();
      const buzzer = { id: "buzzer", kind: "chip_firmware", state: "open", found: "", chip: "indicator-rp2040", version: "1.1.0", size: 1, usb: [], drive: "" };
      const chipDone = { ...buzzer, state: "done", found: "1.1.0" };
      const hall = (list: any[]) => { useInventoryStore().inventory.screens = [{ id: "hall", name: "Hall", node: "hall", online: true, layout: { tiles: [] }, steps: list } as any]; };
      hall([buzzer]);
      await flush();
      expect(view.find("[data-step=board-step]").attributes("data-id")).toBe("buzzer");
      let answers: any[] = [chipDone];
      const asked = vi.fn();
      vi.stubGlobal("fetch", (url: string, init?: any) => String(url).endsWith("screens/hall/steps")
        ? (asked(), Promise.resolve(new Response(JSON.stringify({ steps: answers }), { status: 200 }))) : before(url, init));
      hall([chipDone]);
      await flush();
      await view.find("#board-step-next").trigger("click");
      expect(view.find("#install-pages").exists()).toBe(true);
      answers = [chipDone, { id: "climate", kind: "plug_sensor", state: "open", found: "missing" }];
      await vi.advanceTimersByTimeAsync(3100);
      await flush();
      expect(asked).toHaveBeenCalled();
      expect(view.find("[data-step=board-step]").attributes("data-id")).toBe("climate");
    } finally { vi.stubGlobal("fetch", before); vi.useRealTimers(); }
  });

  it("opens the way by hand when Home Assistant asks something, and after three minutes off the Wi-Fi offers the fix", async () => {
    vi.useFakeTimers({ shouldAdvanceTime: true });
    try {
      const { view, calls, pending } = await installed();
      useInventoryStore().inventory.pending = [{ ...pending, seen: true, pairing: "failed" }];
      await flush();
      expect(view.find("#pair-steps").exists()).toBe(true);
      expect(view.find("#api-key").text()).toBe("k");
      useInventoryStore().inventory.pending = [{ ...pending, seen: false }];
      await vi.advanceTimersByTimeAsync(181000);
      await flush();
      expect(view.find("#arrive").classes()).toContain("missing");
      expect(view.find("#arrive").text()).toContain(t("editor.installer.wifi.other_note"));
      await view.find("#fix_ssid").setValue("Right");
      await view.find("#fix_password").setValue("pw");
      await view.find("#arrive-wifi").trigger("submit");
      await flush();
      expect(calls.filter((c) => c.method !== "GET").map((c) => c.url).slice(-2)).toEqual(["api/firmware/wifi", "api/firmware/jobs"]);
    } finally { vi.useRealTimers(); }
  });

  it("says why when its build was refused at its turn, and offers it again", async () => {
    const { view } = await installed({ ...built, state: "failed", reason: "Choose the USB port of the board." });
    expect(view.find("#progress-detail").text()).toBe("Choose the USB port of the board.");
    expect(view.find("#install-retry").exists()).toBe(true);
  });
});

describe("New screen, a screen that was begun and not finished", () => {
  const attic = (more: Partial<Unfinished> = {}): Unfinished => ({ file: "tessera-attic.yaml", friendly: "Tessera attic", node: "tessera-attic", installed: false, seen: false, api_key: "k2", reached: "made", ...more });
  const TAKEN = { nodes: ["tessera-attic"], prefixes: ["tessera_attic"] };
  const PROFILES = [{ file: "tessera-attic.yaml", chip: "ESP32", board: "cyd" }];
  async function begun(entries = [attic()], line: any[] = []) {
    Object.assign(useInventoryStore().inventory, { pending: entries, line });
    return open({ taken: TAKEN, profiles: PROFILES });
  }
  const card = (view: ReturnType<typeof mount>) => view.find(".unfinished");
  const deleted = (calls: { url: string; method: string }[]) => calls.filter((c) => c.method === "DELETE").map((c) => c.url);

  it("opens with nothing extra while no screen is unfinished", async () => {
    const { view } = await open();
    expect(card(view).exists()).toBe(false);
  });

  it("opens with one card for each, above the boards, which stay there for another screen", async () => {
    const { view } = await begun([attic(), attic({ file: "desk.yaml", friendly: "Desk", node: "desk" })]);
    expect(at(view)).toBe("board");
    const cards = view.findAll(".unfinished h2").map((h) => h.text());
    expect(cards).toHaveLength(2);
    ["Tessera attic", "Desk"].forEach((name, i) => expect(cards[i]).toContain(t("editor.installer.unfinished.title", { name })));
    expect(view.findAll('input[name="board"]').length).toBeGreaterThan(0);
    await next(view);
    expect(at(view)).toBe("name");
  });

  it("offers the same where its name is typed, with a space and all, and never says another screen has it", async () => {
    const { view, calls } = await begun();
    await next(view);
    await view.find("#friendly_name").setValue("Tessera attic");
    await flush();
    expect(view.find("#name-taken").exists()).toBe(false);
    expect(card(view).attributes("data-standing")).toBe("made");
    expect(view.find("#setup-next").attributes("disabled")).toBeDefined();
    // Its firmware never left the add-on, so starting over costs nothing: at once, and what was typed stays.
    await card(view).find(".start-over").trigger("click");
    await flush(); await flush();
    expect(deleted(calls)).toEqual(["api/firmware/profiles/tessera-attic.yaml"]);
    expect(at(view)).toBe("name");
    expect((view.find("#friendly_name").element as HTMLInputElement).value).toBe("Tessera attic");
    expect(card(view).exists()).toBe(false);
    expect(view.find("#name-taken").exists()).toBe(false);
    expect(view.find("#setup-next").attributes("disabled")).toBeUndefined();
  });

  it("keeps saying another screen has the name where Home Assistant has one", async () => {
    useInventoryStore().inventory.screens = [{ id: "attic", name: "Tessera attic", node: "tessera-attic", online: true, layout: { tiles: [] } } as any];
    const { view } = await begun([]);
    await next(view);
    await view.find("#friendly_name").setValue("Tessera attic");
    await flush();
    expect(view.find("#name-taken").exists()).toBe(true);
    expect(card(view).exists()).toBe(false);
  });

  it("fills in the board and the name when it starts over from the first question", async () => {
    const { view } = await begun();
    await card(view).find(".start-over").trigger("click");
    await flush(); await flush();
    await next(view);
    while (at(view) !== "name") await next(view);
    expect((view.find("#friendly_name").element as HTMLInputElement).value).toBe("Tessera attic");
  });

  it.each([["installed", "installed"], ["downloaded", "maybe"], ["tried", "maybe"], [null, "maybe"]] as const)("asks first when its firmware may be on the screen (%s)", async (reached, standing) => {
    const { view, calls } = await begun([attic({ reached })]);
    expect(card(view).attributes("data-standing")).toBe(standing);
    await card(view).find(".start-over").trigger("click");
    await flush();
    expect(card(view).find(".cost-keys").exists()).toBe(true);
    expect(card(view).find(".cost-override").exists()).toBe(false);
    expect(deleted(calls)).toEqual([]);
    // Cancel leaves it as it was.
    await card(view).find(".ob-ask-keys .btn").trigger("click");
    expect(card(view).find(".cost-keys").exists()).toBe(false);
    await card(view).find(".start-over").trigger("click");
    await flush();
    await card(view).find(".start-over").trigger("click");
    await flush(); await flush();
    expect(deleted(calls)).toEqual(["api/firmware/profiles/tessera-attic.yaml"]);
    expect(card(view).exists()).toBe(false);
  });

  it("asks when the add-on knows by now that the firmware left it, though the page did not", async () => {
    const { view, calls } = await begun();
    const before = globalThis.fetch;
    vi.stubGlobal("fetch", vi.fn((url: string, options?: any) => String(url).includes("inventory")
      ? Promise.resolve({ ok: true, json: () => Promise.resolve({ pending: [attic({ reached: "downloaded" })] }) }) : before(url, options)));
    await card(view).find(".start-over").trigger("click");
    await flush();
    expect(deleted(calls)).toEqual([]);
    expect(card(view).find(".cost-keys").exists()).toBe(true);
  });

  it("asks when someone wrote an Override YAML for it", async () => {
    const { view, calls } = await begun([attic({ override: true })]);
    await card(view).find(".start-over").trigger("click");
    await flush();
    expect(card(view).find(".cost-override").exists()).toBe(true);
    expect(card(view).find(".cost-keys").exists()).toBe(false);
    expect(deleted(calls)).toEqual([]);
  });

  it("goes on with the profile it has: the cable is asked, and no second profile is made", async () => {
    // This browser (jsdom) cannot write a screen, so the way is Home Assistant's port or a file.
    const { view, calls } = await begun();
    await card(view).find(".go-on").trigger("click");
    await flush();
    expect(at(view)).toBe("cable");
    await next(view);
    expect(at(view)).toBe("connect-ha");
    await submit(view);
    expect(calls.filter((c) => c.method !== "GET").map((c) => [c.url, c.body])).toEqual([["api/firmware/jobs", { file: "tessera-attic.yaml", action: "install", target: ESP }]]);
  });

  it("leads back from the cable to the first question", async () => {
    const { view } = await begun();
    await card(view).find(".go-on").trigger("click");
    await flush();
    await view.find("#setup-back").trigger("click");
    await flush();
    expect(at(view)).toBe("board");
    expect(card(view).exists()).toBe(true);
  });

  it("follows the build that is on its way, and offers no starting over under it", async () => {
    const job = { id: 7, by: "install", file: "tessera-attic.yaml", action: "install", target: ESP, state: "running", asked: 1, started: 2 };
    const { view, calls } = await begun([attic()], [job]);
    expect(card(view).attributes("data-standing")).toBe("building");
    expect(card(view).find(".start-over").exists()).toBe(false);
    await card(view).find(".follow").trigger("click");
    await flush();
    expect(view.find("#follow-steps").exists()).toBe(true);
    expect(view.find("#progress-title").text()).toBe(t("editor.installer.flow.now.build", { name: "Tessera attic" }));
    expect(calls.filter((c) => c.method !== "GET")).toEqual([]);
  });

  it.each([[{ seen: true }, "adding"], [{ seen: true, pairing: "failed" as const }, "asks"]])("asks for no cable once it is on the Wi-Fi (%o)", async (more, standing) => {
    const { view } = await begun([attic({ reached: "installed", ...more })]);
    expect(card(view).attributes("data-standing")).toBe(standing);
    expect(card(view).find(".go-on").exists()).toBe(false);
  });
});
