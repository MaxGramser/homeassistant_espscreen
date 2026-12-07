// A wide card draws its control where the glass has the room beside a name (card-layout.ts panelFits, the firmware's
// with_panel in runtime_tiles.h; web/wasm/test_controls_drawn.mjs holds the firmware to the same boards).
import { describe, expect, it } from "vitest";
import boards from "../../screen_manager/app/boards.json";
import { panelFits } from "../src/model/card-layout";

describe("a wide card's control", () => {
  it("fits on every grid of every board but the densest of a 4-inch 480 x 320", () => {
    const narrow = new Set<string>();
    for (const [key, board] of Object.entries(boards as Record<string, any>)) {
      if (!key.startsWith("packages/")) continue;
      for (const [way, own] of Object.entries((board.orientations ?? { landscape: board }) as Record<string, any>)) {
        const shape = { ...board, ...own }, most = own.max ?? [shape.columns];
        for (let columns = 1; columns <= most[0]; columns++)
          for (const control of ["setpoint", "brightness", "toggle"])
            if (!panelFits(shape, columns, Math.min(2, columns), control)) narrow.add(`${key.slice(9, -5)} ${way} ${columns} ${control}`);
      }
    }
    expect([...narrow].sort()).toEqual(["hosyond40 landscape 5 brightness", "hosyond40 landscape 5 setpoint", "hosyond40 portrait 3 brightness", "hosyond40 portrait 3 setpoint"]);
  });
});
