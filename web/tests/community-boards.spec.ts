// The boards other people keep up (docs/OWN_BOARDS.md, "On the Boards page"): the Plugins page's Boards, New screen, where
// they stand folded under Tessera's own, and the card of a screen on one.
import { readFileSync } from "node:fs";
import { DOMWrapper, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import InstallerView from "../src/components/InstallerView.vue";
import PluginsView from "../src/components/PluginsView.vue";
import ScreenBoard from "../src/components/ScreenBoard.vue";
import { boardParts, issuesOf } from "../src/model/community-boards";
import { router } from "../src/router";
import { useCommunityStore } from "../src/stores/community";
import { useInventoryStore } from "../src/stores/inventory";
import { useUiStore } from "../src/stores/ui";

const SHAPES = JSON.parse(readFileSync("../screen_manager/app/boards.json", "utf8"));
const TESSERAS = Object.fromEntries(Object.entries(SHAPES).filter(([key, shape]: [string, any]) => shape.board === key).map(([key, shape]: [string, any]) => [key, {
  square: shape.width === shape.height, orientations: shape.orientations, width: shape.width, height: shape.height, dpi: shape.dpi,
  camera: false, dimmable: true, can_standby: true, chip: shape.chip, ...shape.catalog }]));
const PROTO = { id: "proto", key: "own-proto", maintainer: "maker", version: "0.2", date: "2026-12-31", name: "Protopanel", model: "PP-43", works: ["Picture", "Touch"],
  does_not_work: ["Sound: the codec has no driver yet"], not_tested: ["Standing up"], chip: "ESP32-S3", touch: "GT911",
  glass: { width: 480, height: 480, columns: 2, rows: 3, inch: 4 }, repo: "https://github.com/maker/proto", link: "https://github.com/maker/proto",
  image: "api/boards/community/proto/photo?v=1", changes: [{ version: "0.2", text: "- Dims lower" }], built: "0.4.139", waits: "", added: false };
// The words of a part, without the glyph of its icon.
const words = (part: { text: () => string }) => part.text().replace(/[\u{F0000}-\u{FFFFF}]/gu, "").trim();
// A board's details stand in a window over the store, outside the page's own element.
const inWindow = () => new DOMWrapper(document.body);
const flush = async () => { for (let i = 0; i < 4; i++) await Promise.resolve(); await new Promise((done) => setTimeout(done, 0)); };
const says = (body: any, ok = true) => Promise.resolve({ ok, json: () => Promise.resolve(body), text: () => Promise.resolve(JSON.stringify(body)) });

function addon({ boards = [PROTO] as any[], refuse = "", screen = {} as any, sharing = undefined as any, numbers = {} as any } = {}) {
  const calls: { path: string; method: string; body?: any }[] = [];
  let kept: Record<string, any> = {};
  vi.stubGlobal("fetch", vi.fn((url: string, options: any = {}) => {
    const path = String(url), method = options.method || "GET";
    calls.push({ path, method, body: options.body ? JSON.parse(options.body) : undefined });
    if (path.endsWith("/community/counting")) return says({ sharing: { ...sharing, counting: calls.at(-1)!.body.on } });
    if (path.startsWith("api/boards/community/proto/")) return numbers ? says(numbers) : says({ error: "The like did not go out." }, false);
    if (path.startsWith("api/boards/community")) return boards ? says({ boards, sharing }) : says({ error: "no" }, false);
    if (path === "api/boards/own" && method === "POST") {
      if (refuse) return says({ error: refuse }, false);
      kept = { "own-proto": { ...TESSERAS["checkout/guition.yaml"] ?? Object.values(TESSERAS)[0], name: "Protopanel", model: "PP-43", recommended: false, order: 99,
        own: { key: "own-proto", source: "index", maker: "Maker", version: "0.2", link: PROTO.link, works: [], does_not_work: [], not_tested: [] } } };
      return says({ key: "own-proto" });
    }
    if (path.endsWith("api/firmware")) return says({ available: true, ports: [], profiles: [], logs: [], wifi: { state: "ready", missing: [] }, boards: { ...TESSERAS, ...kept }, taken: { nodes: [], prefixes: [] }, areas: [], job: null });
    if (path.endsWith("/board")) return says(screen);
    if (path.includes("inventory")) return says(useInventoryStore().inventory);
    if (path.endsWith("api/plugins")) return says({ plugins: [], folders: { path: "", errors: {} } });
    return says(path.endsWith("api/shops") ? { shops: [] } : path.endsWith("suggested") ? { plugins: [] } : { state: "off" });
  }));
  return { calls };
}
const view = async (part: any, props = {}) => { const found = mount(part, { props, global: { stubs: { transition: true } } }); await flush(); return found; };
beforeEach(async () => { await router.replace("/"); });

describe("Plugins > Boards", () => {
  it("has an address of its own beside the plugins", async () => {
    addon();
    await router.replace("/plugins");
    const page = await view(PluginsView);
    expect(page.find("#plugin-bar").exists()).toBe(true);
    await useUiStore().openShelf("boards"); await flush();
    expect(router.currentRoute.value.path).toBe("/plugins/boards");
    expect(useUiStore().route).toBe("#plugins");
    expect(page.find("#plugin-bar").exists()).toBe(false);
    expect(page.find("#tessera-boards").exists()).toBe(true);
    expect(page.findAll(".bs-card")).toHaveLength(1);
  });
  it("shows what works, what doesn't and why, and goes to New screen with the board", async () => {
    addon();
    await router.replace("/plugins/boards");
    const page = await view(PluginsView);
    await page.find('[data-board="proto"]').trigger("click");
    await flush();
    const detail = inWindow().find("#board-detail");
    expect(detail.text()).toContain("PP-43");
    expect(detail.find('[data-part="does_not_work"]').text()).toContain("The codec has no driver yet");
    await detail.find("#board-set-up").trigger("click"); await flush();
    expect(router.currentRoute.value.path).toBe("/new-screen");
    expect(useCommunityStore().wish).toEqual({ board: "proto" });
  });
  it("walks through the boards in its window, and closes it", async () => {
    addon({ boards: [PROTO, { ...PROTO, id: "second", name: "Second" }] });
    await router.replace("/plugins/boards");
    const page = await view(PluginsView);
    await page.find('[data-board="proto"]').trigger("click"); await flush();
    expect(inWindow().find("#board-before").attributes("disabled")).toBeDefined();
    await inWindow().find("#board-after").trigger("click"); await flush();
    expect(inWindow().find("#board-name").text()).toContain("Second");
    await inWindow().find("#board-close").trigger("click"); await flush();
    expect(inWindow().find("#board-detail").exists()).toBe(false);
  });
  it("sets nothing up on a board that waits for its maker", async () => {
    addon({ boards: [{ ...PROTO, waits: "0.4.139" }] });
    await router.replace("/plugins/boards");
    const page = await view(PluginsView);
    await page.find('[data-board="proto"]').trigger("click"); await flush();
    expect(inWindow().find("#board-set-up").attributes("disabled")).toBeDefined();
    expect(inWindow().find("#board-waits").text()).toContain("maker");
  });
  it("says that there is none yet, and says it apart when the list can't be read", async () => {
    addon({ boards: [] });
    await router.replace("/plugins/boards");
    const none = (await view(PluginsView)).find("#boards-none").text();
    addon({ boards: null as any });
    vi.spyOn(console, "error").mockImplementation(() => {});
    useCommunityStore().boards = []; useCommunityStore().state = "";
    const page = await view(PluginsView);
    expect(page.find("#boards-none").text()).not.toBe(none);
    expect(page.find("#board-maker").exists()).toBe(true);
  });
});

describe("What people think of a board", () => {
  const sharing = { consented: false, counting: false, usable: true };
  const LIKED = { ...PROTO, likes: 7, rating: 4.52, ratings: 4, homes: 3, liked: false, stars: null, here: false };
  const boardsPage = async (options: any) => {
    const { calls } = addon(options);
    await router.replace("/plugins/boards");
    const page = await view(PluginsView);
    return { page, asked: () => calls.filter((call) => call.method === "PUT").map((call) => [call.path, call.body]) };
  };

  it("shows the stars, the homes and a heart, and asks once before the first heart counts", async () => {
    const { page, asked } = await boardsPage({ boards: [LIKED], sharing, numbers: { ...LIKED, likes: 8, liked: true } });
    const card = page.find("[data-board=proto]");
    expect(card.findAll(".plugin-numbers").map(words)).toEqual(["4.5", "3"]);
    expect(words(card.find(".plugin-likes"))).toBe("7");
    await card.find(".plugin-likes").trigger("click"); await flush();
    expect(asked()).toEqual([]);
    expect(inWindow().find("#board-like-ask").text()).toContain("public number per board");
    expect(words(inWindow().find("#board-numbers"))).toBe("4.5 from 4 ratings · used in 3 homes");
    await inWindow().find("#board-like-yes").trigger("click"); await flush();
    expect(asked()).toEqual([["api/boards/community/proto/like", { like: true, consent: true }]]);
    expect(words(inWindow().find("#board-like"))).toBe("8");
    expect(inWindow().find("#board-like").attributes("aria-pressed")).toBe("true");
    expect(inWindow().find("#board-like-ask").exists()).toBe(false);
  });

  it("gives stars only to a board a screen here has, and counts only after a yes", async () => {
    const away = await boardsPage({ boards: [LIKED], sharing });
    await away.page.find("[data-board=proto]").trigger("click"); await flush();
    expect(inWindow().find("#board-rate").exists()).toBe(false);
    expect(away.page.find("#board-counting").exists()).toBe(false);
    away.page.unmount();
    const { page, asked } = await boardsPage({ boards: [{ ...LIKED, here: true, stars: 4 }], sharing, numbers: { ...LIKED, here: true, stars: null } });
    await page.find("[data-board=proto]").trigger("click"); await flush();
    await inWindow().find("#board-rate-clear").trigger("click"); await flush();
    await page.find("#board-counting-switch").trigger("click"); await flush();
    expect(asked()).toEqual([["api/boards/community/proto/rating", { stars: null }], ["api/boards/community/counting", { on: true }]]);
    expect(page.find("#board-counting").text()).toContain("Turning it off removes them there");
  });

  it("keeps the heart as it was when it did not go out", async () => {
    const { page } = await boardsPage({ boards: [LIKED], sharing: { ...sharing, consented: true }, numbers: null });
    await page.find("[data-board=proto] .plugin-likes").trigger("click"); await flush();
    expect(words(page.find("[data-board=proto] .plugin-likes"))).toBe("7");
    expect(page.find("[data-board=proto] .plugin-likes").attributes("aria-pressed")).toBe("false");
  });
});

describe("New screen", () => {
  it("leaves the way of a recommended board as short as it was", async () => {
    // Nothing of the community on the first page, and Continue asks and fetches nothing more.
    const { calls } = addon();
    const page = await view(InstallerView);
    expect(page.find("[data-step]").attributes("data-step")).toBe("board");
    expect(page.find("#community-boards, .cb-head").exists()).toBe(false);
    expect(page.text()).not.toContain(PROTO.model);
    expect(page.findAll(".ob-card.chosen")).toHaveLength(1);
    await page.find("#setup-next").trigger("click"); await flush();
    expect(page.find("[data-step]").attributes("data-step")).not.toContain("board");
    expect(calls.some((call) => call.method === "POST")).toBe(false);
  });
  it("keeps them folded under Tessera's own until a click or a search", async () => {
    addon();
    const page = await view(InstallerView);
    await page.find("#board-other").trigger("click");
    expect(page.find("#community-toggle").attributes("aria-expanded")).toBe("false");
    expect(page.find('input[value="own-proto"]').exists()).toBe(false);
    const list = page.findAll(".ob-step > .ob-rows, #community-boards");
    expect(list.at(-1)!.attributes("id")).toBe("community-boards");
    await page.find("#board-search").setValue("pp-43");
    expect(page.find('input[value="own-proto"]').exists()).toBe(true);
    expect(page.find(".pick-none").exists()).toBe(false);
  });
  it("fetches the chosen one when the person goes on", async () => {
    const { calls } = addon();
    const page = await view(InstallerView);
    await page.find("#board-other").trigger("click");
    await page.find("#community-toggle").trigger("click");
    await page.find('input[value="own-proto"]').setValue(); await flush();
    expect(page.findAll(".ob-row.chosen")).toHaveLength(1);
    expect(page.find("#community-chosen").text()).toContain("maker");
    expect(calls.some((call) => call.method === "POST")).toBe(false);
    await page.find("#setup-next").trigger("click"); await flush(); await flush();
    expect(calls.find((call) => call.method === "POST")).toMatchObject({ path: "api/boards/own", body: { community: "proto" } });
    expect(page.find("[data-step]").attributes("data-step")).not.toContain("board");
  });
  it("stays where it is when the board can't be fetched, and lets the person choose another", async () => {
    addon({ refuse: "There is no board there." });
    const page = await view(InstallerView);
    await page.find("#board-other").trigger("click");
    await page.find("#community-toggle").trigger("click");
    await page.find('input[value="own-proto"]').setValue(); await flush();
    await page.find("#setup-next").trigger("click"); await flush();
    expect(page.find("[data-step]").attributes("data-step")).toBe("board-list");
    expect(words(page.find("#install-status"))).toBe("There is no board there.");
    await page.find('.ob-step > .ob-rows input[name="board"]').setValue(); await flush();
    expect(page.findAll(".ob-row.chosen")).toHaveLength(1);
    expect(page.find("#install-status").exists()).toBe(false);
  });
  it("opens with the board the Plugins page asked for", async () => {
    addon();
    await useCommunityStore().load();
    useCommunityStore().setUp("proto");
    const page = await view(InstallerView);
    expect(page.find("#community-chosen").exists()).toBe(true);
    expect(useCommunityStore().wish).toBeNull();
  });
  it("opens where a board is added when that was asked", async () => {
    addon();
    useCommunityStore().addOne();
    expect((await view(InstallerView)).find("[data-step]").attributes("data-step")).toBe("add-board");
  });
});

describe("a screen on one", () => {
  const screen = { id: "text.hall", online: true, shape: { width: 480, height: 480, columns: 2, rows: 3,
    catalog: { own: { key: "own-proto", source: "index", maker: "Maker", version: "0.1", link: "https://github.com/maker/proto/tree/abc/x", works: ["Picture"], does_not_work: [], not_tested: [] } } } };
  it("says what changed and updates it", async () => {
    const { calls } = addon({ screen: { newest: "0.2", update: true, problem: null, held: null, changes: PROTO.changes } });
    const card = await view(ScreenBoard, { screen });
    expect(words(card.find("#board-news"))).toBe("Dims lower");
    await card.find("#board-update").trigger("click"); await flush();
    expect(calls.some((call) => call.method === "POST" && call.path.endsWith("/board/update"))).toBe(true);
  });
  it("says why it waits, and offers no update then", async () => {
    addon({ screen: { newest: "0.2", update: true, problem: null, held: "Not yet.", changes: [] } });
    const card = await view(ScreenBoard, { screen });
    expect(card.find("#board-held").text()).toContain("Not yet.");
    expect(card.find("#board-update").exists()).toBe(false);
  });
});

describe("a maker's words", () => {
  it("split into the part and why", () => {
    expect(boardParts({ works: ["Picture"], does_not_work: ["Sound: no driver: yet"], not_tested: [] })).toEqual([
      { state: "works", name: "Picture", why: "" }, { state: "does_not_work", name: "Sound", why: "No driver: yet" }]);
  });
  it("and where to tell them", () => {
    expect(issuesOf("https://github.com/maker/proto/tree/abc/x")).toBe("https://github.com/maker/proto/issues");
    expect(issuesOf(null)).toBeNull();
  });
});
