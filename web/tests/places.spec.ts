// The console and the widget column of a page (model/places.ts): the room a glass has for them, held to the firmware's own
// rule (components/smart_display/spot_rule.h), and what a page does when one is put on it, filled, crowded or taken away.
import { readFileSync } from "node:fs";
import { describe, expect, it } from "vitest";
import { addPlace, putIntoPlace, widened, spilled, adaptPlaces } from "../src/model/place-edits";
import { dressed, lookInColumn, looksInPlace, columnsOf, sampleBlock, placeAt, placeRoom, ringOf, rowsOf, slotsOf, takes, onlyInPlaces, tilesOfPlace, type PlaceRules } from "../src/model/places";
import type { Layout, PageGrid, Tile } from "../src/types";

const rule = readFileSync("../components/smart_display/spot_rule.h", "utf8");
const grid: PageGrid = { columns: 5, rows: 5 };
const glass = { width: 1280, height: 800 };
const rules = (over: Partial<PlaceRules["room"]> = {}): PlaceRules => ({ room: { rows: 2, columns: 2, slots: () => 4, ...over }, takes: (place, tile) => takes(place, tile.entity, undefined), least: () => 1 });
const tile = (entity: string, slot: number, size = "single"): Tile => ({ id: entity, entity, name: "", slot, options: { size } }) as Tile;
const page = (...tiles: Tile[]): Layout => ({ title: "", tiles, sections: [] }) as unknown as Layout;
const made = (edit: ReturnType<typeof addPlace>): Layout => {
  if ("refused" in edit) throw new Error(edit.refused);
  return { title: "", tiles: edit.entries.map((e) => ({ ...e.tile, slot: e.slot })), sections: edit.blocks } as unknown as Layout;
};
/** No two tiles on one cell, none half in a place. */
const sound = (layout: Layout) => {
  const seen = new Set<number>();
  for (const one of layout.tiles) { expect(one.slot).toBeGreaterThanOrEqual(0); expect(seen.has(one.slot)).toBe(false); seen.add(one.slot); }
};

describe("the room a glass has", () => {
  it("follows the firmware's own numbers", () => {
    for (const number of ["30", "28", "145", "52"]) expect(rule).toMatch(new RegExp(`\\b${number}\\b`));
    expect([29, 30, 61, 95, 400].map(slotsOf)).toEqual([1, 1, 2, 3, 4]);
    expect(columnsOf(5, 144)).toBe(0);
    expect(columnsOf(5, 217)).toBe(2);
    expect(rowsOf(3, 30, 2)).toBe(1);
    expect(rowsOf(4, 14, 2)).toBe(2);
    expect(rowsOf(1, 60, 2)).toBe(0);
  });
});

describe("what goes where", () => {
  it("keeps things to turn in the console and things to read in the column", () => {
    for (const entity of ["climate.a", "light.a", "media_player.a", "vacuum.a", "lock.a", "cover.a"]) {
      expect(takes("console", entity, undefined)).toBe(true);
      expect(takes("widgets", entity, undefined)).toBe(false);
    }
    for (const entity of ["weather.a", "calendar.a", "todo.a", "sensor.a", "screen.clock"]) expect(takes("widgets", entity, undefined)).toBe(true);
    expect(takes("console", "sensor.a", undefined)).toBe(false);
  });
  it("goes by a plugin's own places", () => {
    expect(takes("widgets", "plugin:nos_news.headlines", ["column"])).toBe(true);
    expect(onlyInPlaces(["column"])).toBe(true);
    expect(onlyInPlaces(["grid", "column"])).toBe(false);
    expect(onlyInPlaces(undefined)).toBe(false);
  });
});

describe("a console with more than its share", () => {
  // Made elsewhere: four instruments beside a column, where the editor puts three, on a page without a free cell.
  const crowded = (): Layout => ({ ...page(
    tile("screen.clock", 0, "wide"), ...["climate.a", "light.a", "media_player.a"].map((id, n) => tile(id, 2 + n)), tile("vacuum.a", 7),
    ...[12, 13, 14, 17, 18, 19, 22, 23, 24].map((slot) => tile(`switch.s${slot}`, slot))),
  sections: [{ id: "w", title: "", place: "widgets", page: 0, row: 0, column: 0, columns: 2, rows: 5 }, { id: "c", title: "", place: "console", page: 0, row: 0, column: 2, columns: 3, rows: 2 }] }) as unknown as Layout;
  const three = rules({ slots: (columns) => Math.min(3, columns) });
  const slots = (layout: Layout) => Object.fromEntries(layout.tiles.map((one) => [one.entity, one.slot]));

  it("does not stand in the way of a widget for the column", () => {
    const before = crowded(), after = made(putIntoPlace(before, grid, tile("calendar.a", -1), "w", 10, three));
    sound(after);
    expect(slots(after)).toEqual({ ...slots(before), "calendar.a": 10 });
  });
  it("takes no fifth", () => {
    const loose = tile("lock.a", -1);
    expect(putIntoPlace(crowded(), grid, loose, "c", -1, three)).toEqual({ refused: "editor.places.console_full" });
  });
});

describe("a page with places", () => {
  const full = () => page(...Array.from({ length: 25 }, (_, i) => tile(i < 6 ? `light.l${i}` : `switch.s${i}`, i)));
  it("makes room for the console and moves what no longer fits to a page of its own", () => {
    const edit = addPlace(full(), grid, 0, "console", rules(), []), layout = made(edit);
    sound(layout);
    expect(layout.tiles).toHaveLength(25);
    const block = layout.sections!.find((b) => b.place === "console")!;
    expect(block).toMatchObject({ page: 0, row: 0, column: 0, columns: 5, rows: 2 });
    expect(tilesOfPlace(layout, block, grid).every((one) => one.entity.startsWith("light."))).toBe(true);
    expect(tilesOfPlace(layout, block, grid).length).toBeLessThanOrEqual(4);
    expect(spilled(edit, 1, grid)).toBe(layout.tiles.filter((one) => one.slot >= 25).length);
  });
  it("stands the console beside a column over the whole height", () => {
    const first = made(addPlace(full(), grid, 0, "widgets", rules(), [tile("screen.clock", -1)])), both = made(addPlace(first, grid, 0, "console", rules(), []));
    sound(both);
    expect(both.sections!.find((b) => b.place === "widgets")).toMatchObject({ row: 0, column: 0, rows: 5, columns: 2 });
    expect(both.sections!.find((b) => b.place === "console")).toMatchObject({ row: 0, column: 2, columns: 3 });
  });
  it("shares the console evenly in reading order", () => {
    const layout = made(addPlace(page(tile("light.a", 0), tile("climate.b", 1)), grid, 0, "console", rules(), []));
    const shares = layout.tiles.map((one) => ringOf(layout, one, 25));
    expect(shares.map((share) => share![1])).toEqual([2, 2]);
    expect(shares.map((share) => share![0]).sort()).toEqual([0, 1]);
  });
  it("refuses what does not belong there, and a click on a full console", () => {
    const layout = made(addPlace(page(tile("light.a", 0), tile("light.b", 1)), grid, 0, "console", rules({ slots: () => 2 }), [])), id = layout.sections![0]!.id;
    expect(putIntoPlace(layout, grid, tile("sensor.x", -1), id, -1, rules({ slots: () => 2 }))).toEqual({ refused: "editor.places.not_in_console" });
    expect(putIntoPlace(layout, grid, tile("climate.x", -1), id, -1, rules({ slots: () => 2 }))).toEqual({ refused: "editor.places.console_full" });
  });
  it("swaps with the ring a tile is dropped on, and loses neither", () => {
    const start = page(tile("light.a", 0), tile("light.b", 1), tile("climate.c", 12)), r = rules({ slots: () => 2 });
    const layout = made(addPlace(start, grid, 0, "console", r, [])), block = layout.sections![0]!;
    const inside = tilesOfPlace(layout, block, grid), out = layout.tiles.find((one) => !inside.includes(one))!;
    const next = made(putIntoPlace(layout, grid, out, block.id, inside[0]!.slot, r));
    sound(next);
    expect(next.tiles).toHaveLength(3);
    expect(tilesOfPlace(next, next.sections![0]!, grid).map((one) => one.entity)).toContain(out.entity);
  });
  it("puts a tile from the page before the ring it is dropped on, or behind it on its right half", () => {
    const layout = made(addPlace(page(tile("light.a", 0), tile("light.b", 1), tile("light.c", 12)), grid, 0, "console", rules({ slots: () => 2 }), [])), block = layout.sections![0]!;
    const inside = tilesOfPlace(layout, block, grid), out = layout.tiles.find((one) => !inside.includes(one))!;
    const order = (after: boolean) => {
      const next = made(putIntoPlace(layout, grid, out, block.id, inside[0]!.slot, rules(), after));
      return tilesOfPlace(next, next.sections![0]!, grid).map((one) => one.entity);
    };
    const [first, second] = inside.map((one) => one.entity);
    expect(order(false)).toEqual([out.entity, first, second]);
    expect(order(true)).toEqual([first, out.entity, second]);
  });
  it("gives a ring its neighbour's seat on whichever half it is let go", () => {
    const layout = made(addPlace(page(tile("light.a", 0), tile("light.b", 1), tile("light.c", 2)), grid, 0, "console", rules(), [])), block = layout.sections![0]!;
    const [a, b] = tilesOfPlace(layout, block, grid);
    const order = (moving: Tile, onto: Tile, after: boolean) => {
      const next = made(putIntoPlace(layout, grid, moving, block.id, onto.slot, rules(), after));
      return tilesOfPlace(next, next.sections![0]!, grid).map((one) => one.entity);
    };
    for (const after of [false, true]) {
      expect(order(a!, b!, after)).toEqual(["light.b", "light.a", "light.c"]);
      expect(order(b!, a!, after)).toEqual(["light.b", "light.a", "light.c"]);
      expect(order(a!, a!, after)).toEqual(["light.a", "light.b", "light.c"]);
    }
  });
  it("takes the seat a ring is let go on, two further too", () => {
    const layout = made(addPlace(page(tile("light.a", 0), tile("light.b", 1), tile("light.c", 2)), grid, 0, "console", rules(), [])), block = layout.sections![0]!;
    const [a, , c] = tilesOfPlace(layout, block, grid);
    const next = made(putIntoPlace(layout, grid, a!, block.id, c!.slot, rules(), false));
    expect(tilesOfPlace(next, next.sections![0]!, grid).map((one) => one.entity)).toEqual(["light.b", "light.c", "light.a"]);
  });
  it("makes the console as wide as the page once the column is off", () => {
    const beside = made(addPlace(made(addPlace(page(tile("light.a", 0), tile("sensor.b", 1)), grid, 0, "widgets", rules(), [tile("screen.clock", -1)])), grid, 0, "console", rules(), []));
    const off = { ...beside, sections: beside.sections!.filter((b) => b.place === "console") }, next = made(widened(off, grid, 0, rules())!);
    sound(next);
    expect(next.sections![0]).toMatchObject({ place: "console", row: 0, column: 0, columns: 5 });
    expect(next.tiles).toHaveLength(3);
    expect(widened({ ...off, sections: [] }, grid, 0, rules())).toBeNull();
  });
  describe("a widget moved in its column", () => {
    const start = (...rows: [string, number, string?][]) => ({ ...page(...rows.map(([entity, row, size]) => tile(entity, row * 5, size ?? "wide"))),
      sections: [{ id: "w", title: "", place: "widgets", page: 0, row: 0, column: 0, columns: 2, rows: 5 }] }) as unknown as Layout;
    const move = (layout: Layout, entity: string, to: number, grab = 0) => {
      const next = made(putIntoPlace(layout, grid, layout.tiles.find((one) => one.entity === entity)!, "w", to * 5, rules(), false, Math.max(0, to - grab)));
      sound(next);
      return Object.fromEntries(next.tiles.map((one) => [one.entity, one.slot / 5]));
    };
    const three = start(["sensor.a", 0], ["sensor.b", 1], ["sensor.c", 2]);
    it("goes onto the one above and the rest move down, also with free rows under them", () =>
      expect(move(three, "sensor.c", 0)).toEqual({ "sensor.c": 0, "sensor.a": 1, "sensor.b": 2 }));
    it("goes onto the one below, and leaves no hole where it was", () =>
      expect(move(three, "sensor.a", 2)).toEqual({ "sensor.b": 0, "sensor.c": 1, "sensor.a": 2 }));
    it("goes up to free rows and stays there", () =>
      expect(move(start(["sensor.a", 0], ["sensor.c", 4]), "sensor.c", 2)).toEqual({ "sensor.a": 0, "sensor.c": 2 }));
    it("goes by its own top edge while the pointer is still on it", () => {
      const high = start(["sensor.a", 0], ["sensor.b", 1], ["todo.c", 2, "2x3"]);
      expect(move(high, "todo.c", 3, 2)).toEqual({ "sensor.a": 0, "todo.c": 1, "sensor.b": 4 });
    });
    it("stays where it is let go on itself", () => expect(move(three, "sensor.b", 1)).toEqual({ "sensor.a": 0, "sensor.b": 1, "sensor.c": 2 }));
  });
  describe("the looks in the column", () => {
    it("are a clock's and the weather's, but for those that are a ground themselves", () => {
      expect(looksInPlace("widgets", "screen.clock")).toBe(true);
      expect(looksInPlace("widgets", "calendar.a")).toBe(false);
      expect(looksInPlace("console", "screen.clock")).toBe(false);
      expect(["words", "analog", "digital"].every((look) => lookInColumn("screen.clock", look))).toBe(true);
      expect(["lcd", "pride"].some((look) => lookInColumn("screen.clock", look))).toBe(false);
      expect(lookInColumn("weather.a", "hourly")).toBe(true);
      expect(lookInColumn("weather.a", "sky")).toBe(false);
    });
    it("start with the column's own words, and keep the one chosen there when the tile moves", () => {
      const clock = { ...tile("screen.clock", 20, "wide"), options: { size: "wide", display: "fan" } } as Tile;
      const block = { id: "w", title: "", place: "widgets", page: 0, row: 0, column: 0, columns: 2, rows: 5 };
      const out = { ...page({ ...clock, slot: 2 }, tile("sensor.a", 0, "wide")), sections: [block] } as unknown as Layout;
      const come = made(putIntoPlace(out, grid, out.tiles[0]!, "w", 20, rules()));
      expect(come.tiles.find((one) => one.entity === "screen.clock")!.options!.display).toBe("digital");
      const inside = { ...page(tile("sensor.a", 0, "wide"), clock), sections: [block] } as unknown as Layout;
      const moved = made(putIntoPlace(inside, grid, inside.tiles[1]!, "w", 0, rules()));
      expect(moved.tiles.find((one) => one.entity === "screen.clock")!.options!.display).toBe("fan");
      const weather = { ...tile("weather.a", -1, "wide"), options: { size: "wide", display: "forecast" } } as Tile;
      expect(dressed(weather).options!.display).toBeUndefined();
    });
  });
  it("finds the place under a cell", () => {
    const layout = made(addPlace(page(tile("light.a", 0)), grid, 0, "console", rules(), []));
    expect(placeAt(layout.sections, 3, grid)?.place).toBe("console");
    expect(placeAt(layout.sections, 20, grid)).toBeUndefined();
  });
  it("leaves a place behind on a grid that has no room for it, and keeps the tiles", () => {
    const layout = made(addPlace(full(), grid, 0, "console", rules(), []));
    const hex = (n: number) => n.toString(16).padStart(16, "0");
    const on = (n: number) => ({ id: hex(100 + n), navigation: { excludeFromPagination: false }, topbar: { leading: [], title: { source: "text", text: "Home" }, trailing: [] },
      tiles: layout.tiles.filter((one) => Math.floor(one.slot / 25) === n).map((one) => ({ id: hex(one.slot), content: { kind: "entity", entityId: one.entity }, appearance: { label: "" }, interaction: {},
        placement: { row: Math.floor((one.slot % 25) / 5), column: one.slot % 5, columns: 1, rows: 1 } })),
      sections: layout.sections!.filter((b) => b.page === n).map((b) => ({ id: hex(200 + n), place: b.place, placement: { row: b.row, column: b.column, columns: b.columns, rows: b.rows } })) });
    const next = adaptPlaces({ title: "Home", homePageId: hex(100), pages: [on(0), on(1)] } as never, grid, { columns: 2, rows: 3 }, rules({ rows: 0, columns: 0 }));
    expect(next.pages.flatMap((one) => one.sections ?? []).some((one) => one.place)).toBe(false);
    expect(next.pages.flatMap((one) => one.tiles)).toHaveLength(25);
  });
  it("knows a real glass's room", () => {
    const room = placeRoom({ ...glass, ppi: 149 } as never, grid, false);
    expect(room.columns).toBeGreaterThan(0);
    expect(room.rows).toBeGreaterThan(0);
  });
});

describe("what the library shows for a place", () => {
  it("is one instrument on a console, and a widget over the column's whole width", () => {
    const ring = sampleBlock("console", tile("light.a", -1), grid, rules(), true)!;
    expect(ring.block).toMatchObject({ place: "console", light: true, column: 3, columns: 2, rows: 2 });
    const words = sampleBlock("widgets", tile("weather.a", -1), grid, rules())!;
    expect(words).toMatchObject({ columns: 2, rows: 2 });
    expect(words.block).toMatchObject({ place: "widgets", column: 0, rows: 5 });
    expect(sampleBlock("widgets", tile("weather.a", -1), grid, rules({ columns: 0 }))).toBeNull();
  });
  it("brings a plugin's widget in at a height it reads at, no higher than it goes", () => {
    const news = tile("plugin:news.feed", -1), high = (most: number) => sampleBlock("widgets", news, grid, { ...rules(), most: () => most })!.rows;
    expect([high(6), high(2), high(1)]).toEqual([3, 2, 1]);
  });
});
