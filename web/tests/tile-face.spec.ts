// A tile's card as the firmware drew it (components/TileFace.vue): the picture, and over it the parts the firmware says
// the card has, at the share of the card it gave, so they stand right at any zoom (docs/EMULATOR_ARCHITECTURE.md,
// "Parts of a card"). The face itself is stubbed here: stores/faces.ts and plugin-faces.spec.ts hold how it comes.
import { mount } from "@vue/test-utils";
import { nextTick, ref } from "vue";
import { beforeEach, describe, expect, it, vi } from "vitest";
import type { Face } from "../src/stores/faces";
import type { Tile } from "../src/types";

const face = ref<(Face & { stale: boolean }) | undefined>(undefined);
vi.mock("../src/stores/faces", async (actual) => ({ ...(await actual<typeof import("../src/stores/faces")>()), useFace: () => ({ face, key: ref("") }) }));
const { default: TileFace } = await import("../src/components/TileFace.vue");
const { useDocumentStore } = await import("../src/stores/document");
const { useInspectorStore } = await import("../src/stores/inspector");
const { useEntitiesStore } = await import("../src/stores/entities");
const { useFirstDrawingStore } = await import("../src/stores/first-drawing");
const { domainInfo } = await import("../src/model/layout");
const { glyph } = await import("../src/model/topbar");
const { loadLayout } = await import("./helpers/fixtures");

const clock: Tile = { entity: "screen.nightstand", name: "", slot: 0, options: { size: "full" } };
const lamp: Tile = { entity: "light.lamp", name: "Lamp", slot: -1, in: "screen.nightstand", key: 0 };
const drawn = (parts: Face["parts"], stale = false) => ({ canvas: document.createElement("canvas"), width: 400, height: 200, columns: 4, rows: 3,
  stamp: 1, kept: false, parts, stale } as unknown as Face & { stale: boolean });

beforeEach(() => {
  face.value = undefined;
  loadLayout({ title: "Bed", tiles: [clock, lamp] } as any);
});

describe("a tile's card", () => {
  it("waits with its name until the firmware has drawn it", () => {
    const card = mount(TileFace, { props: { tile: clock, name: "Clock", editable: true } });
    expect(card.find(".face-wait .nm").text()).toBe("Clock");
    expect(card.find("canvas").exists()).toBe(false);
  });

  it("stands with its icon, its name and what it is where nothing can be drawn", async () => {
    const first = useFirstDrawingStore(), tile: Tile = { entity: "light.a", name: "", slot: 0, id: "a" };
    const card = mount(TileFace, { props: { tile, name: "Ceiling", editable: true } });
    expect(card.find(".face-wait.named").exists()).toBe(false);
    first.without = true;
    await nextTick();
    expect(card.find(".named .nm").text()).toBe("Ceiling");
    expect(card.find(".named small").text()).toBe(domainInfo("light.a")[0]);
    expect(card.find(".named .mdi").text()).toBe(glyph(useEntitiesStore().tileIconCp(tile)));
    // Drawn after all: the firmware's own card.
    face.value = drawn({});
    await nextTick();
    expect([card.find(".named").exists(), card.find("canvas").exists()]).toEqual([false, true]);
  });

  it("stands with its icon and name once it waited long enough, says why once, and takes its picture when that comes after all", async () => {
    vi.useFakeTimers();
    const warned = vi.spyOn(console, "warn").mockImplementation(() => {});
    const tile: Tile = { entity: "light.a", name: "", slot: 0, id: "a" };
    const card = mount(TileFace, { props: { tile, name: "Ceiling", editable: true } }), other = mount(TileFace, { props: { tile: { ...tile, id: "b" }, name: "Wall", editable: true } });
    await vi.advanceTimersByTimeAsync(7900);
    expect(card.find(".face-wait.named").exists()).toBe(false);
    expect(card.find(".face-wait .nm").text()).toBe("Ceiling");
    await vi.advanceTimersByTimeAsync(200);
    expect(card.find(".named .nm").text()).toBe("Ceiling");
    expect(card.find(".named .mdi").text()).toBe(glyph(useEntitiesStore().tileIconCp(tile)));
    expect(other.find(".named .nm").text()).toBe("Wall");
    // Two cards, one reason: one line.
    expect(warned.mock.calls.map(([line]) => String(line))).toEqual(["TileFace: no picture after 8 s, first for light.a: it was not drawn"]);
    face.value = drawn({});
    await nextTick();
    expect([card.find(".named").exists(), card.find("canvas").exists()]).toEqual([false, true]);
    // Gone again (another size asked for): the wait begins anew, with its spinner.
    face.value = undefined;
    await nextTick();
    expect(card.find(".face-wait.named").exists()).toBe(false);
    warned.mockRestore();
  });

  it("lays its icon and name where the firmware drew them, as shares of the card", async () => {
    face.value = drawn({ icon: { x: 20, y: 50, w: 100, h: 100 }, name: { x: 140, y: 80, w: 200, h: 40 } });
    const card = mount(TileFace, { props: { tile: { entity: "light.a", name: "", slot: 0, id: "a" }, name: "A", editable: true } });
    expect(card.find("canvas.face-glass").attributes("aria-label")).toBe("A");
    expect(card.find(".face-part.ic").attributes("style")).toContain("left: 5%; top: 25%; width: 25%; height: 50%");
    expect(card.find(".face-part.nm").attributes("style")).toContain("left: 35%; top: 40%; width: 50%; height: 20%");
    // A picture drawn for other cells stands in dimmed, and its parts are not where this card has them: none show.
    face.value = drawn({ icon: { x: 20, y: 50, w: 100, h: 100 } }, true);
    await card.vm.$nextTick();
    expect(card.find("canvas").classes()).toContain("kept");
    expect(card.find(".face-part").exists()).toBe(false);
  });

  it("opens a bedside clock's key, and offers its next free place for a tile", async () => {
    face.value = drawn({ keys: [{ place: 0, box: { x: 100, y: 150, w: 40, h: 40 } }] });
    const insp = useInspectorStore();
    const holder = useDocumentStore().layout!.tiles.find((tile) => tile.entity === "screen.nightstand")!;
    const card = mount(TileFace, { props: { tile: holder, name: "Clock", editable: true } });
    const key = card.find(".face-key");
    expect([key.attributes("data-key"), key.attributes("data-holder"), key.attributes("aria-label")]).toEqual(["0", holder.id, "Lamp"]);
    await key.trigger("click");
    expect(insp.inspector).toMatchObject({ kind: "tile" });
    const free = card.find(".face-key-free");
    expect([free.attributes("data-key"), free.attributes("data-holder")]).toEqual(["1", holder.id]);
    await free.trigger("click");
    expect(insp.insertKey).toEqual({ holder: holder.id, key: 1 });
    // Not on a card only shown (the library, the inspector's head).
    const shown = mount(TileFace, { props: { tile: holder, name: "Clock", editable: false } });
    expect(shown.find(".face-key").exists() || shown.find(".face-key-free").exists()).toBe(false);
  });
});
