// What the editor tells the app to draw while nobody is there (composables/useLibraryAhead.ts, docs/EMULATOR_ARCHITECTURE.md
// "Drawn ahead"): the screen's own pages and the whole library, each card under the very key the editor asks for it by, once
// a day and only while nobody touches the editor. The app's side is tests/test_faces_ahead.py. And that a card of the
// library is asked for once it is known which tile it is, not before (stores/entities.ts learn).
import { flushPromises, mount, type VueWrapper } from "@vue/test-utils";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { defineComponent, h } from "vue";
import { send } from "../src/api";
import { useLibraryAhead } from "../src/composables/useLibraryAhead";
import { useTileAsk } from "../src/composables/useTileAsk";
import TileFace from "../src/components/TileFace.vue";
import { addTile, startTile } from "../src/editor/tiles";
import { samplesOf, shelfCard, shelfSample } from "../src/editor/library-tiles";
import type { Entry } from "../src/model/library";
import { useDocumentStore } from "../src/stores/document";
import { useEntitiesStore } from "../src/stores/entities";
import { useFacesStore } from "../src/stores/faces";
import { useInventoryStore } from "../src/stores/inventory";
import { useScreenStore } from "../src/stores/screen";
import { useSessionStore } from "../src/stores/session";
import { inSight, setHidden } from "./helpers/browser";
import { screenFixture } from "./helpers/fixtures";

vi.mock("../src/api", async (actual) => ({ ...(await actual<typeof import("../src/api")>()), send: vi.fn(async () => ({})) }));
// What Home Assistant says of an entity, as the app answers it.
const asked: string[][] = [];
let away = false;
const answer = (url: string) => {
  const [path, query] = url.replace(/^.*api\//, "").split("?"), ids = new URLSearchParams(query).getAll("entity");
  if (path !== "capabilities" && path !== "states") return {};
  if (path === "capabilities") asked.push(ids);
  if (path === "states") return { states: Object.fromEntries(ids.map((id) => [id, { state: "on", a: {} }])) };
  return { capabilities: Object.fromEntries(ids.map((id) => [id, { toggle: false, inline: false, displays: [], controls: id.startsWith("cover.") ? ["buttons", "position", "buttons_position"] : [] }])) };
};

const GLASS = "text.hall:480x480:2x3:guition:light:en";
const entity = (id: string): Entry => ({ id, name: id.split(".")[1]!, area: "Hall", domain: id.split(".")[0]!, state: "on" }) as unknown as Entry;
const library = ["light.a", "cover.b", "camera.door", "sensor.c", ...Array.from({ length: 60 }, (_, i) => `switch.s${i}`)].map(entity);
let shown = library;
const Teller = defineComponent({ setup() { useLibraryAhead(() => shown, () => "best"); return () => h("i"); } });
let wrapper: VueWrapper | undefined;
const handed = () => vi.mocked(send).mock.calls.filter(([path, method]) => path === "faces/ahead" && method === "POST").map(([, , body]) => body as Record<string, any>);
const pass = async (ms: number) => { for (let at = 0; at < ms; at += 250) { await vi.advanceTimersByTimeAsync(250); await flushPromises(); } };
const touch = () => window.dispatchEvent(new MouseEvent("mousemove"));

beforeEach(async () => {
  vi.useFakeTimers();
  localStorage.clear();
  vi.mocked(send).mockReset().mockResolvedValue({});
  asked.length = 0; away = false; shown = library;
  vi.stubGlobal("fetch", vi.fn(async (url: string) => { if (away) throw new Error("503"); return new Response(JSON.stringify(answer(String(url)))); }));
  useScreenStore().selected = null;
  useInventoryStore().inventory = { screens: [screenFixture({ id: "text.hall", name: "Hall", firmware: "99.0.0", online: true, tile_sizes: ["single", "wide", "full", "tall", "square"], board: "guition",
    shape: { board: "guition", width: 480, height: 480, columns: 2, rows: 3, dpi: 170, look: "standard" },
    layout: { title: "Hall", tiles: [{ entity: "light.own", name: "Own", slot: 0 }, { entity: "camera.own", name: "", slot: 1 }] } } as any)], entities: library as any, editor_features: { tall_tiles: true },
    controls: { cover: { default: "buttons", choices: ["buttons", "position", "buttons_position", "none"].map((key) => ({ key, label: key })) } }, language: { effective: "en" } } as any;
  useSessionStore().select("text.hall");
  const faces = useFacesStore();
  await faces.drawFor(GLASS);
  faces.appKnown = true;
  wrapper = mount(Teller);
});
afterEach(() => { wrapper?.unmount(); wrapper = undefined; setHidden(false); vi.useRealTimers(); });

describe("the library told to the app", () => {
  it("is handed in whole while the editor rests: the screen's pages first, each card under the key the editor asks by", async () => {
    await pass(15000);
    expect(handed()).toHaveLength(0);
    await pass(30000);
    expect(handed()).toHaveLength(1);
    const { glass, question, batches, library: whole } = handed()[0]!;
    // Which of them are the library's, so a phone that lists its library can tell its pages alone.
    expect([whole, batches.map((batch: any) => Boolean(batch.library))]).toEqual([true, batches.map((_: any, at: number) => at > 0)]);
    expect(glass).toBe(GLASS);
    expect(question).toMatchObject({ shape: { width: 480, columns: 2, rows: 3, board: "guition" }, glass: { profile: "guition", dpi: 170, dark: false }, language: "en", settings: { name: "Hall" } });
    const keys = (batch: any): string[] => batch.faces.map(([, key]: [number, string]) => key);
    // The draft as it is saved, without its camera, which no app keeps a picture of.
    expect(batches[0].layout.pages[0].tiles).toHaveLength(2);
    expect(keys(batches[0]).map((key) => JSON.parse(key)[2])).toEqual(["light.own"]);
    // The library: every entity but the camera, at the size and with the controls its shelf shows.
    const told = batches.slice(1).flatMap(keys), faces = useFacesStore(), askOf = useTileAsk();
    const shelf = (id: string) => faces.keyOf(askOf(shelfCard(shelfSample(samplesOf(id), "best", id, startTile(id).options?.size as any)!), false)!);
    expect(new Set(told)).toEqual(new Set(library.filter(({ id }) => id !== "camera.door").map(({ id }) => shelf(id))));
    expect(told.find((key: string) => key.includes("cover.b"))).toContain('"controls":');
    // In the order the library shows them, and no more in one layout than is drawn in a moment.
    expect(JSON.parse(told[0]!)[2]).toBe("light.a");
    expect(Math.max(...batches.map((batch: any) => batch.faces.length))).toBeLessThanOrEqual(24);
    for (const batch of batches) for (const [slot, key] of batch.faces) {
      const tile = batch.layout.pages[Math.floor(slot / 6)].tiles.find((one: any) => one.placement.row * 2 + one.placement.column === slot % 6);
      expect(tile.content.entityId).toBe(JSON.parse(key)[2]);
    }
  });

  it("stops when somebody moves, and begins again the next time the editor rests, without asking twice", async () => {
    await pass(20500);
    expect(asked.flat().length).toBeGreaterThanOrEqual(40);
    touch();
    await pass(15000);
    expect(handed()).toHaveLength(0);
    await pass(30000);
    expect(handed()).toHaveLength(1);
    expect(asked.flat().filter((id) => id === "switch.s0")).toHaveLength(1);
  });

  it("is told once a day, and not of a draft that is not saved or from a tab nobody looks at", async () => {
    await pass(45000);
    expect(handed()).toHaveLength(1);
    touch();
    await pass(60000);
    expect(handed()).toHaveLength(1);
    localStorage.clear(); wrapper!.unmount();
    vi.mocked(send).mockClear();
    addTile("light.a");
    expect(useDocumentStore().dirty).toBe(true);
    wrapper = mount(Teller);
    await pass(60000);
    expect(handed()).toHaveLength(0);
  });

  it("is the pages alone where the library is a list, and says so", async () => {
    shown = [];
    await pass(45000);
    expect(handed()).toHaveLength(1);
    expect([handed()[0]!.library, handed()[0]!.batches.length, "library" in handed()[0]!.batches[0]]).toEqual([false, 1, false]);
  });

  it("keeps quiet in a hidden tab", async () => {
    setHidden(true);
    await pass(60000);
    expect(handed()).toHaveLength(0);
  });
});

describe("a card of the library", () => {
  it("is asked for once it is known which tile it is, together with the others of that moment", async () => {
    const faces = useFacesStore(), entities = useEntitiesStore();
    asked.length = 0;
    inSight();
    const tile = (id: string) => ({ entity: id, name: "", slot: -1 }), cards = ["cover.b", "light.a"].map((id) => mount(TileFace, { props: { tile: tile(id), name: id, editable: false } }));
    await flushPromises();
    expect(faces.asks.size).toBe(0);
    expect(cards[0]!.find(".face-wait .nm").text()).toBe("cover.b");
    await pass(250);
    expect([entities.isLearned("cover.b"), faces.asks.size]).toEqual([true, 2]);
    expect(asked).toEqual([["cover.b", "light.a"]]);
    // A tile that stands on a page waits for nothing, nor does one of the screen's own.
    const own = mount(TileFace, { props: { tile: { ...tile("fan.z"), id: "00000000000000f1" }, name: "Fan", editable: true, placed: true } }), clock = mount(TileFace, { props: { tile: tile("screen.clock"), name: "Clock", editable: false } });
    await flushPromises();
    expect(faces.asks.size).toBe(4);
    // Home Assistant that does not answer is an answer: the plain tile.
    away = true;
    const robot = mount(TileFace, { props: { tile: tile("vacuum.q"), name: "Robot", editable: false } });
    await pass(250);
    expect(faces.asks.size).toBe(5);
    for (const card of [...cards, own, clock, robot]) card.unmount();
  });
});
