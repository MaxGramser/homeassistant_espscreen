import { describe, expect, it } from "vitest";
import { facesLayout } from "../src/model/faces";
import type { PageGrid, Tile } from "../src/types";

// The layout the editor's hidden firmware draws its cards from (model/faces.ts facesLayout): one tile it cannot hold must
// not leave every other card waiting with its name.
const GRID = { columns: 3, rows: 3, plugins: true } as PageGrid;
const ask = (entity: string, slot: number, options: Tile["options"] = {}) => ({ tile: { id: `t${slot}`, entity, name: "", slot, options } as Tile, slot, keys: [] });
const drawn = (asked: ReturnType<typeof ask>[]) => facesLayout("Home", GRID, asked).pages.flatMap((page) => page.tiles);

describe("the layout the cards are drawn from", () => {
  it("draws a button that goes to a page of the draft, with its looks and without its presses", () => {
    const button = { tap: { page: "f655fe556eec4256" }, hold: { page: "0018da60622f4895" }, color: "blue", icon_size: "l" as const };
    const tiles = drawn([ask("screen.button", 0, { icon: "television", button }), ask("light.a", 1)]);
    expect(tiles).toHaveLength(2);
    expect(tiles[0].interaction.button).toEqual({ tap: { local: "home" }, color: "blue", icon_size: "l" });
    expect(tiles[0].appearance.icon).toBe("television");
  });
  it("draws a Go to page tile of a page further than the faces fill", () => {
    expect(drawn([ask("screen.page_4", 0), ask("light.a", 1)])).toHaveLength(2);
  });
  it("leaves out a tile the pages refuse and draws the others", () => {
    const tiles = drawn([ask("light.a", 0), ask("light.b", 1, { size: "no such size" } as never), ask("light.c", 2)]);
    expect(tiles.map((tile) => (tile.content as { entityId: string }).entityId)).toEqual(["light.a", "light.c"]);
  });
});
