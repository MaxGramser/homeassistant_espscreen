// Used today and Solar today in the editor (docs/ENERGY_HISTORY.md, "Tiles of today"): offered only for a screen whose
// board has the module energy_history, started two cells wide, and with no face, second line or action of their own.
import { describe, expect, it } from "vitest";
import { canonicalOptions } from "../src/model/tile-options";
import { libraryBase } from "../src/model/library";
import { newTile } from "../src/model/layout";
import { BUILTIN_CARDS, ENERGY_TODAY_TILES } from "../src/types";

describe("the tiles of today", () => {
  it("are built-in cards", () => {
    for (const id of ENERGY_TODAY_TILES) expect(BUILTIN_CARDS).toContain(id);
  });

  it("are offered in the library only for a screen whose board draws them", () => {
    const entries = [{ id: "screen.energy_today", name: "Used today" }, { id: "screen.solar_today", name: "Solar today" },
      { id: "light.desk", name: "Desk" }];
    const base = { query: "", pages: [], pictures: true, hidePlaced: false, counts: new Map<string, number>() } as any;
    expect(libraryBase(entries, { ...base, energyTiles: true }).map((e) => e.id)).toEqual(["screen.energy_today", "screen.solar_today", "light.desk"]);
    expect(libraryBase(entries, { ...base, energyTiles: false }).map((e) => e.id)).toEqual(["light.desk"]);
    expect(libraryBase(entries, base).map((e) => e.id)).toEqual(["light.desk"]);
  });

  it("start two cells wide", () => {
    for (const id of ENERGY_TODAY_TILES) expect(newTile(id).options?.size).toBe("wide");
  });

  it("keep no face, second line or action", () => {
    expect(canonicalOptions("screen.energy_today", { display: "graph", sub: "state", tap: "toggle", size: "wide" })).toEqual({ size: "wide" });
  });
});
