// What the editor asks the firmware to draw for a tile (model/faces.ts faceOf), and the parts of a drawn card it answers
// on (screen_manager/app/drawer/parts.mjs partsOf, the app's and the editor's): docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards" and "Parts of a card".
import { describe, expect, it } from "vitest";
import { faceOf, keyRoom } from "../src/model/faces";
import { faceKey, type GlassCard } from "../src/stores/faces";
import { partsOf } from "../../screen_manager/app/drawer/parts.mjs";
import type { Layout, Tile } from "../src/types";

const clock: Tile = { id: "c1", entity: "screen.nightstand", name: "", slot: 0, options: { size: "full" } };
const key = (place: number, entity: string, name = ""): Tile => ({ id: `k${place}`, entity, name, slot: -1, in: "screen.nightstand", key: place } as Tile);
const layout = (...tiles: Tile[]) => ({ tiles } as unknown as Layout);

describe("the question for a card", () => {
  it("asks the firmware for every tile, a plugin's tile from its plugin's code where the preview has it", () => {
    const lamp = faceOf({ id: "a", entity: "light.a", name: "", slot: 0 }, 1, 1, null, null)!;
    expect(lamp.by).toMatch(/^firmware:/);
    expect(lamp.example).toBe(false);
    expect(lamp.keys).toBeUndefined();
    const bus: Tile = { entity: "plugin:bus.departures", name: "", slot: 0 };
    expect(faceOf(bus, 2, 1, null, "plugin:bus@1.2.0")!.by).toBe("plugin:bus@1.2.0");
    // On no page (the library) a plugin's tile shows its plugin's example; without the plugin's code there is no card to ask.
    expect(faceOf(bus, 2, 1, null, "plugin:bus@1.2.0")).toMatchObject({ example: true });
    expect(faceOf(bus, 2, 1, null, null)).toBeNull();
  });

  it("asks a template tile that has no template yet with a first one, never with another tile's", () => {
    const template = (options?: Tile["options"]) => faceOf({ entity: "screen.text", name: "", slot: 0, ...(options ? { options } : {}) }, 2, 2, null, null)!.tile.options?.template;
    expect(template()).toContain("now()");
    expect(template({ size: "square", template: " " })).toContain("now()");
    expect(template({ template: "Hello" })).toBe("Hello");
    expect(faceOf({ entity: "light.a", name: "", slot: 0 }, 1, 1, null, null)!.tile.options).toBeUndefined();
  });

  it("says where a card stands on a page with sections, which makes it lower, and only there", () => {
    const block = { id: "s1", title: "Lamps", page: 1, row: 1, column: 0, columns: 2, rows: 1 };
    const tile: Tile = { id: "a", entity: "light.a", name: "", slot: 8 }, on = { tiles: [tile], sections: [block] } as unknown as Layout;
    const placed = faceOf(tile, 1, 1, on, null, 6)!, alone = faceOf(tile, 1, 1, on, null)!;
    expect(placed.within).toEqual({ page: "s1", at: 2, sections: [block] });
    expect(alone.within).toBeUndefined();
    // Another place or other blocks are another card; a new title is not.
    const keyOf = (slot: number, change = {}) => faceKey("glass", faceOf({ ...tile, slot }, 1, 1, { ...on, sections: [{ ...block, ...change }] } as Layout, null, 6)!);
    expect(new Set([faceKey("glass", alone), keyOf(8), keyOf(9), keyOf(8, { rows: 2 })]).size).toBe(4);
    expect(keyOf(8, { title: "Lights" })).toBe(keyOf(8));
    // A page without sections is drawn as anywhere.
    expect(keyOf(2)).toBe(faceKey("glass", alone));
  });

  it("carries a bedside clock's keys, so a key changed is another card", () => {
    expect(keyRoom("screen.nightstand")).toBe(3);
    expect(keyRoom("light.a")).toBe(0);
    const one = faceOf(clock, 4, 3, layout(clock, key(0, "light.lamp")), null)!;
    expect(one.keys?.map((k) => [k.key, k.entity])).toEqual([[0, "light.lamp"]]);
    const two = faceOf(clock, 4, 3, layout(clock, key(0, "light.lamp"), key(1, "light.fan")), null)!;
    const renamed = faceOf(clock, 4, 3, layout(clock, key(0, "light.lamp", "Reading"), key(1, "light.fan")), null)!;
    const keys = new Set([one, two, renamed].map((ask) => faceKey("glass", ask)));
    expect(keys.size).toBe(3);
    // A tile that holds no keys has no keys part in its key: the cards kept from before stay the same.
    const lamp = faceOf({ id: "a", entity: "light.a", name: "", slot: 0 }, 1, 1, layout(clock), null)!;
    expect(faceKey("glass", lamp)).not.toContain("light.lamp");
    expect(JSON.parse(faceKey("glass", lamp))).toHaveLength(8);
  });
});

describe("the parts of a drawn card", () => {
  const card: GlassCard = { i: 0, slot: 0, x: 14, y: 50, w: 305, h: 238, r: 19, plugin: false, n: 1, icon: [118, 98, 96, 96], name: [26, 203, 281, 19] };

  it("are the firmware's boxes, in the card's own pixels and cut to it", () => {
    expect(partsOf(card, [card])).toEqual({ icon: { x: 104, y: 48, w: 96, h: 96 }, name: { x: 12, y: 153, w: 281, h: 19 } });
    // A box that runs past the card is cut at its edge, and one outside it is no part.
    expect(partsOf({ ...card, name: [300, 280, 40, 30] }, [])).toEqual({ icon: { x: 104, y: 48, w: 96, h: 96 }, name: { x: 286, y: 230, w: 19, h: 8 } });
    expect(partsOf({ ...card, icon: undefined, name: [400, 400, 10, 10] }, [])).toEqual({});
  });

  it("gives a bedside clock its keys, each at its place, and no other card's", () => {
    const holder: GlassCard = { ...card, i: 3, w: 1252, h: 700, icon: undefined, name: undefined };
    const keyCard = (i: number, place: number, x: number): GlassCard => ({ i, slot: 0, x, y: 600, w: 100, h: 100, r: 19, plugin: false, n: 1, parent: 3, key: place });
    const other: GlassCard = { ...keyCard(9, 0, 900), parent: 5 };
    expect(partsOf(holder, [holder, keyCard(5, 1, 500), keyCard(4, 0, 300), other])).toEqual({
      keys: [{ place: 0, box: { x: 286, y: 550, w: 100, h: 100 } }, { place: 1, box: { x: 486, y: 550, w: 100, h: 100 } }] });
  });
});
