// The Storage tab (docs/STORAGE.md): its sizes and bar, what it shows of a card and of none, and the files on their way,
// against an add-on that answers as storage.py does (tests/test_storage.py proves that side).
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import StorageTab from "../src/components/StorageTab.vue";
import { answer, question } from "../src/composables/useConfirm";
import { setEditorLanguage, t } from "../src/i18n";
import { barOf, dayText, iconOf, levelOf, progressOf, progressOfAll, sizeText, type Card, type Overview } from "../src/model/storage";
import { router } from "../src/router";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useStorageStore } from "../src/stores/storage";
import type { Screen } from "../src/types";

const GB = 1024 ** 3, MB = 1024 ** 2;
const CARD: Card = { state: "ready", fs: "exfat", mb: 15193, free_mb: 13200, n: 1 };
const entry = (key: string, name: string, more = {}) => ({ key, name, size: 250000, at: "2026-12-03T10:00", folder: false, picture: true, ...more });
const PHOTOS = [entry("a", "IMG_1.jpg"), entry("b", "IMG_2.jpg"), entry("c", "IMG_3.jpg")];
const OVERVIEW: Overview = { photos: { count: 3, bytes: 750000, first: ["a", "b", "c"] }, plugins: [{ id: "weather_log", files: 2, bytes: 4 * MB, key: "p" }], others: 2 * GB, others_there: true };

describe("sizes, days and the bar", () => {
  it("writes a size as a computer shows the card's own, in the editor's language", async () => {
    expect([0, 300, 250 * 1024, 3.6 * MB, 62 * MB, 12.94 * GB].map(sizeText)).toEqual(["0 KB", "1 KB", "250 KB", "3.6 MB", "62 MB", "12.9 GB"]);
    await setEditorLanguage("nl");
    expect(sizeText(12.94 * GB)).toBe("12,9 GB");
    await setEditorLanguage("en");
  });
  it("shows a file's day without a zone of its own", () => {
    const now = new Date(2026, 11, 12);
    expect(dayText("2026-08-03T23:59", now, "en-GB")).toBe("3 Aug");
    expect(dayText("2025-08-03T00:01", now, "en-GB")).toBe("3 Aug 2025");
    expect(dayText("", now)).toBe("");
  });
  it("is full where the screen takes nothing more, and warns before", () => {
    expect([13200, 1500, 64, 0].map((free_mb) => levelOf({ ...CARD, free_mb }))).toEqual(["", "warn", "full", "full"]);
    expect(levelOf({ state: "empty", n: 1 })).toBe("");
  });
  it("shows everything that is there, however little it is", () => {
    const bar = barOf(CARD, OVERVIEW);
    expect(bar.map((one) => one.kind)).toEqual(["photos", "plugins", "others"]);
    expect(bar[0].share).toBe(0.6);
    expect(bar[2].share).toBeCloseTo((2048 / 15193) * 100, 1);
    expect(barOf(null, OVERVIEW)).toEqual([]);
  });
  it("gives a file the icon of its kind", () => {
    expect([["a.MP3", false], ["b.mov", false], ["c.pdf", false], ["d", false], ["e", true]].map(([name, folder]) => iconOf({ name: String(name), folder: Boolean(folder), picture: false })))
      .toEqual(["music-note", "video", "file-pdf-box", "file-outline", "folder"]);
  });
  it("only goes forward as a file goes its way", () => {
    const way = ([["queued", 0], ["receiving", 50], ["receiving", 100], ["making", 0], ["waiting", 0], ["sending", 10], ["sending", 100], ["checking", 0], ["done", 0]] as const)
      .map(([state, percent]) => progressOf({ state, percent }));
    expect(way).toEqual([...way].sort((a, b) => a - b));
    expect(progressOfAll([{ state: "done", percent: 0 }, { state: "queued", percent: 0 }])).toBe(50);
  });
});

type Call = { url: string; method: string; body: any };
let calls: Call[] = [];
let replies: Record<string, (body: any, url: string) => any> = {};

async function open(storage: Screen["storage"], changes: Partial<Screen> = {}, hash = "/screens/text.hall") {
  const inventory = useInventoryStore(), scr = useScreenStore();
  inventory.inventory = { ...inventory.inventory, connected: true, screens: [{ id: "text.hall", name: "Hall", online: true, layout: { title: "Hall", tiles: [] }, storage, ...changes } as unknown as Screen] };
  scr.selected = "text.hall";
  await router.push(hash);
  const tab = mount(StorageTab, { attachTo: document.body });
  await flushPromises();
  await flushPromises();
  return tab;
}
const said = (path: string) => calls.filter((one) => one.url.endsWith(path));

beforeEach(() => {
  calls = [];
  replies = {
    "storage": () => OVERVIEW, "storage/photos": () => ({ photos: PHOTOS }), "storage/look": () => ({}),
    "storage/files": (body) => ({ more: false, entries: body.key ? [entry("f2", "IMG_9.HEIC")] : [entry("d", "DCIM", { folder: true, picture: false, size: 0 }), entry("f", "recipes.pdf", { picture: false })] }),
    "storage/count": () => ({ files: 412, bytes: 2 * GB }), "storage/delete": (body) => ({ deleted: body.keys.length, failed: [] }),
  };
  vi.stubGlobal("fetch", vi.fn(async (url: string, init: RequestInit = {}) => {
    const path = String(url).replace(/^api\/screens\/[^/]+\//, "");
    const body = typeof init.body === "string" ? JSON.parse(init.body) : init.body ?? null;
    calls.push({ url: path, method: init.method || "GET", body });
    const reply = replies[path] ?? replies[path.replace(/\?.*$/, "").replace(/[0-9a-f]{12}$/, "*")];
    const found = reply ? await reply(body, path) : {};
    return found instanceof Response ? found : new Response(JSON.stringify(found), { status: 200 });
  }));
});

describe("the tab", () => {
  it("shows the room and a row for each thing the card is used for", async () => {
    const tab = await open({ ready: true, layout: true, card: CARD });
    expect(tab.find("#storage-room b").text()).toBe("12.9 GB free");
    expect(tab.find("#storage-part-photos").text()).toContain("3 photos · 732 KB");
    expect(tab.findAll(".storage-strip img")).toHaveLength(3);
    expect(tab.find("#storage-part-plugin-weather_log").text()).toContain("weather log");
    expect(tab.find("#storage-part-files").text()).toContain("2.0 GB");
    expect(said("storage/look")).toHaveLength(1);
    tab.unmount();
  });

  it.each([
    ["an empty slot", { ready: true, layout: true, card: { state: "empty", n: 1 } }, {}, "#storage-empty"],
    ["a card that cannot be read", { ready: true, layout: true, card: { state: "unreadable", n: 1 } }, {}, "#storage-unreadable"],
    ["an older firmware", { ready: false, layout: true, card: null }, { update: { target: "0.78.0", profile: "hall.yaml", host: "1.2.3.4" } }, "#storage-update"],
    ["a screen without a layout", { ready: true, layout: false, card: null }, {}, "#storage-layout"],
    ["a screen that is away and said nothing", { ready: true, layout: true, card: null }, { online: false }, "#storage-offline"],
  ])("says what to do about %s, and asks the card nothing", async (_, storage, changes, shows) => {
    const tab = await open(storage as Screen["storage"], changes as any);
    expect(tab.find(shows).exists()).toBe(true);
    expect(tab.find("#storage-room").exists()).toBe(false);
    expect(calls.filter((one) => !one.url.endsWith("look") && one.url.startsWith("storage"))).toEqual([]);
    tab.unmount();
  });

  it("keeps the last numbers of a screen that is away, without its pictures", async () => {
    const tab = await open({ ready: true, layout: true, card: CARD });
    const inventory = useInventoryStore();
    inventory.inventory = { ...inventory.inventory, screens: inventory.inventory.screens.map((one) => ({ ...one, online: false })) };
    await flushPromises();
    expect(tab.find("#storage-offline").text()).toContain("Hall is offline");
    expect(tab.find("#storage-part-photos").text()).toContain("3 photos");
    expect(tab.find(".storage-strip").exists()).toBe(false);
    expect(tab.find("#storage-add").attributes("disabled")).toBeDefined();
    tab.unmount();
  });

  it("reads the card again when the screen says it changed", async () => {
    const tab = await open({ ready: true, layout: true, card: CARD });
    replies.storage = () => ({ ...OVERVIEW, photos: { count: 9, bytes: 9 * MB, first: [] } });
    const inventory = useInventoryStore();
    inventory.inventory = { ...inventory.inventory, screens: inventory.inventory.screens.map((one) => ({ ...one, storage: { ready: true, layout: true, card: { ...CARD, n: 2 } } })) };
    await flushPromises();
    await flushPromises();
    expect(tab.find("#storage-part-photos").text()).toContain("9 photos");
    tab.unmount();
  });

  it("deletes the photos that were chosen, after a question that says what goes", async () => {
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=photos");
    expect(tab.findAll(".photo")).toHaveLength(3);
    await tab.find("#storage-select").trigger("click");
    await tab.findAll(".photo")[0].trigger("click");
    await tab.findAll(".photo")[2].trigger("click");
    await tab.find("#storage-chosen .btn").trigger("click");
    await flushPromises();
    expect(question.value).toMatchObject({ message: "Delete 2 photos from the SD card?", danger: true });
    expect(said("storage/delete")).toEqual([]);
    answer(false);
    await flushPromises();
    expect(said("storage/delete")).toEqual([]);
    await tab.find("#storage-chosen .btn").trigger("click");
    answer(true);
    await flushPromises();
    expect(said("storage/delete").map((one) => one.body)).toEqual([{ keys: ["a", "c"] }]);
    tab.unmount();
  });

  it("warns that a file of the person may be the only copy, and counts a folder first", async () => {
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=files");
    const folder = tab.find('.file[data-name="DCIM"]');
    expect(folder.text()).toContain("412 files");
    await folder.find(".icon-btn").trigger("click");
    await flushPromises();
    expect(question.value).toMatchObject({ message: "Delete the folder DCIM with 412 files?", detail: t("editor.storage.delete.folder_detail") });
    answer(false);
    await folder.find("button.file-main").trigger("click");
    await flushPromises();
    expect(tab.find(".trail").text()).toContain("DCIM");
    expect(said("storage/files").at(-1)!.body).toEqual({ key: "d" });
    tab.unmount();
  });

  it("keeps nothing of the card and asks nothing more once the tab closed", async () => {
    vi.useFakeTimers();
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=photos");
    const storage = useStorageStore();
    expect(storage.photos).toHaveLength(3);
    tab.unmount();
    await flushPromises();
    expect([storage.overview, storage.photos, storage.folder, storage.trail, storage.counts]).toEqual([null, null, null, [], {}]);
    const before = calls.length;
    await vi.advanceTimersByTimeAsync(300000);
    expect(calls).toHaveLength(before);
    expect(vi.getTimerCount()).toBe(0);
    vi.useRealTimers();
  });

  it("puts no file name in an address", async () => {
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=files");
    expect(calls.some((one) => /DCIM|recipes|IMG_/.test(one.url))).toBe(false);
    expect(tab.html()).not.toMatch(/src="[^"]*IMG_/);
    tab.unmount();
  });
});

describe("files on their way", () => {
  const file = (name: string, size = 10, type = "image/jpeg") => new File([new Uint8Array(size)], name, { type });
  /** An add-on that takes files and is done with one when the test says so. */
  function taking() {
    const held: { id: string; name: string; state: string }[] = [];
    let number = 0, most = 0;
    const open_ = () => held.filter((one) => !["done", "failed"].includes(one.state));
    replies["storage/uploads"] = (body) => {
      const id = (++number).toString(16).padStart(12, "0");
      held.push({ id, name: body.name, state: "receiving" });
      most = Math.max(most, open_().length);
      return { id, state: "receiving", percent: 0, error: "" };
    };
    replies["storage/uploads/*"] = (_, url) => {
      const one = held.find((each) => url.includes(each.id))!;
      one.state = "making";
      return { id: one.id, state: one.state, percent: 0, error: "" };
    };
    replies["storage/uploads/watch"] = (body) => ({ uploads: body.uploads.map((id: string) => ({ id, percent: 0, error: "", ...held.find((one) => one.id === id) })) });
    return { held, most: () => most, end: (name: string, state = "done") => { held.find((one) => one.name === name)!.state = state; } };
  }
  const round = async () => { await vi.advanceTimersByTimeAsync(700); await flushPromises(); };

  it("sends one with one ready behind it, in pieces, and the next when one is on the card", async () => {
    vi.useFakeTimers();
    const addon = taking();
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=photos");
    const storage = useStorageStore();
    storage.add([file("1.jpg", 2.5 * MB), file("2.jpg"), file("3.jpg")]);
    await round();
    expect(addon.held.map((one) => one.name)).toEqual(["1.jpg", "2.jpg"]);
    expect(calls.filter((one) => one.method === "PUT" && one.url.includes("000000000001")).map((one) => one.url.split("at=")[1])).toEqual(["0", String(MB), String(2 * MB)]);
    expect(tab.findAll(".send-row").map((one) => one.attributes("data-state"))).toEqual(["making", "making", "queued"]);
    addon.end("1.jpg");
    await round(); await round();
    expect(addon.held).toHaveLength(3);
    addon.end("2.jpg"); addon.end("3.jpg");
    await round();
    expect(tab.find("#storage-sending b").text()).toBe("3 of 3 on the card");
    expect(addon.most()).toBe(2);
    await vi.advanceTimersByTimeAsync(3000);
    expect(tab.find("#storage-sending").exists()).toBe(false);
    // Nothing is left of them: no file, no small picture, no timer.
    expect(storage.sends).toEqual([]);
    tab.unmount();
    await vi.advanceTimersByTimeAsync(10000);  // the toast that said so
    expect(vi.getTimerCount()).toBe(0);
    vi.useRealTimers();
  });

  it("keeps what failed in sight with its reason, and goes on with the rest", async () => {
    vi.useFakeTimers();
    const addon = taking();
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=photos");
    const storage = useStorageStore();
    replies["storage/uploads/watch"] = (body) => ({ uploads: body.uploads.map((id: string) => ({ id, percent: 0, state: "failed", error: "No more room on the SD card." })) });
    storage.add([file("1.jpg"), { name: "film.mov", size: 60 * MB, type: "video/quicktime" } as File]);
    await round(); await round();
    expect(addon.held).toHaveLength(1);
    expect(tab.findAll(".send-row small").map((one) => one.text())).toEqual(["No more room on the SD card.", t("editor.storage.send.too_large")]);
    await vi.advanceTimersByTimeAsync(5000);
    expect(tab.find("#storage-sending b").text()).toBe("2 not sent");
    tab.unmount();
    vi.useRealTimers();
  });

  it("lets a stopped file go here and there", async () => {
    vi.useFakeTimers();
    taking();
    const tab = await open({ ready: true, layout: true, card: CARD }, {}, "/screens/text.hall?storage=photos");
    const storage = useStorageStore();
    storage.add([file("1.jpg"), file("2.jpg"), file("3.jpg")]);
    await round();
    await tab.find("#storage-stop").trigger("click");
    await flushPromises();
    expect(storage.sends).toEqual([]);
    expect(calls.filter((one) => one.method === "DELETE")).toHaveLength(2);
    tab.unmount();
    vi.useRealTimers();
  });
});
