// The editor lays its pages out with the glass's own numbers (model/ui-scale.ts) and shows on them what the firmware drew,
// so both must put a card at the same place on every board there is, whatever its pixels, density, look and grid, standing
// up or lying down, with the page bar and without. Asked of the real firmware (src/wasm/firmware_preview.wasm), for every
// board of the catalogue (screen_manager/app/boards.json): a board that gets a size of its own is held to it here.
import { readFileSync } from "node:fs";
import { describe, expect, it } from "vitest";
import { profileOf } from "../src/model/preview";
import { cardContent, cardHeight, frameOf, type Shape } from "../src/model/ui-scale";
// @ts-expect-error A helper of the preview's own tests, without types.
import createFirmware from "../wasm/firmware.mjs";
// @ts-expect-error As above.
import { configure, connection } from "../wasm/test_protocol.mjs";

type Board = { board: string; width: number; height: number; dpi?: number; look?: string; form?: "round" | "rectangle"; columns: number; rows: number; spacing?: unknown };
const boards = JSON.parse(readFileSync("../screen_manager/app/boards.json", "utf8")) as Record<string, any>;
const shapes = new Map<string, Board>();
for (const entry of Object.values(boards)) {
  for (const shape of [entry, ...Object.values(entry.orientations ?? {}) as any[]]) {
    const full = { ...entry, ...shape };
    if (full.width && full.columns) shapes.set(`${full.board} ${full.width}x${full.height} ${full.columns}x${full.rows}`, full);
  }
}

async function cardsOf(shape: Board, pages: number) {
  const module = await createFirmware({ board: shape.board });
  module._preview_shape(shape.form === "round" ? 1 : 0);
  expect(module._preview_init(shape.width, shape.height, shape.dpi ?? 170, shape.columns, shape.rows)).toBe(1);
  const cells = shape.columns * shape.rows;
  configure(connection(module), "Board", pages, Array.from({ length: cells }, (_, slot) => ({ entity: `light.l${slot}`, name: `L${slot}`, state: "on", a: {}, slot })));
  for (let i = 1; i < 4; i++) { module._preview_time(i * 40, 1789401840, 0); module._preview_render(); }
  return JSON.parse(module.ccall("preview_cards", "string", [], [])) as { slot: number; x: number; y: number; w: number; h: number }[];
}

describe("every board's cards stand where the firmware draws them", () => {
  it("has a profile of its own sizes for each", () => {
    expect(shapes.size).toBeGreaterThan(20);
    expect([...shapes.values()].filter((shape) => !(profileOf(shape)?.boards as string[] | undefined)?.includes(shape.board)).map((shape) => shape.board)).toEqual([]);
  });

  it.each([...shapes.entries()])("%s", async (_name, board) => {
    const shape = board as unknown as Shape, frame = frameOf(shape);
    for (const pages of [1, 2]) {
      const cards = await cardsOf(board, pages);
      expect(cards).toHaveLength(board.columns * board.rows);
      const wrong = cards.map(({ slot, x, y, w, h }) => {
        const column = slot % board.columns, row = Math.floor(slot / board.columns);
        const wide = (columns: number) => (columns ? cardContent(shape, board.columns, columns, 0) + 2 * frame.tile_pad + 2 + frame.gap : 0);
        const high = (rows: number) => (rows ? cardHeight(shape, board.rows, rows, 0, pages > 1) + frame.gap_y : 0);
        const at = { x: frame.margin + wide(column), y: frame.top + high(row),
          w: cardContent(shape, board.columns, 1, column) + 2 * frame.tile_pad + 2, h: cardHeight(shape, board.rows, 1, row, pages > 1) };
        return Math.max(Math.abs(at.x - x), Math.abs(at.y - y), Math.abs(at.w - w), Math.abs(at.h - h)) > 0 ? { slot, firmware: [x, y, w, h], editor: [at.x, at.y, at.w, at.h] } : null;
      }).filter(Boolean);
      expect({ pages, wrong: wrong.slice(0, 2) }).toEqual({ pages, wrong: [] });
    }
  }, 30000);
});
