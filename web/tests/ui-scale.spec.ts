import { describe, expect, it } from "vitest";
import boardShapes from "../../screen_manager/app/boards.json";
import { energyFits, labelWeight, pillMetrics, uiScale } from "../src/model/ui-scale";

describe("the firmware's sizes in the mockup (app 0.4.32)", () => {
  it("scales as ui::px does, from the board's density and look", () => {
    expect(uiScale({ dpi: 170, look: "standard" }).px(46)).toBe(46);
    expect(uiScale({ dpi: 143, look: "compact" }).px(34)).toBe(34);
    // A 7-inch at 133 dpi draws the standard look at 78 %: (46 x 78 + 50) / 100.
    expect(uiScale({ dpi: 133, look: "standard" }).px(46)).toBe(36);
    expect(pillMetrics({ dpi: 170, look: "standard", fonts: { watch_value: 38, sublabel_big: 21 } })).toEqual({ height: 48, inset: 4, key: 40, faces: [38, 21] });
  });
});

describe("the sizes the energy card is offered (app 0.4.77)", () => {
  // The boards' own shapes, as the editor gets them: energy_card::offered on the glass with a page bar.
  const boards = boardShapes as Record<string, any>;
  const shape = (board: string, side = "landscape") => {
    const entry = Object.values(boards).find((b) => b.board === board)!, o = entry.orientations[side];
    return { shape: { ...entry, width: o.width, height: o.height }, across: o.columns, down: o.rows };
  };
  const fits = (board: string, columns: number, rows: number, side = "landscape") => {
    const { shape: s, across, down } = shape(board, side);
    return energyFits(s, across, down, columns, rows);
  };
  it("takes 2 x 2 where the diagram fits it, and a page of its own on a small glass", () => {
    expect(fits("guition", 2, 2)).toBe(true);
    expect(fits("waveshare7", 2, 2)).toBe(true);
    expect(fits("cyd", 2, 2)).toBe(false);
    expect(fits("cyd", 2, 3)).toBe(true);
    expect(fits("waveshare43", 2, 2)).toBe(false);
    expect(fits("cyd", 1, 3, "portrait")).toBe(true);
    expect(fits("cyd", 1, 2, "portrait")).toBe(false);
  });
});

describe("a tile's name weight (TILE_NAME_FONT_FILE of the look)", () => {
  it("is the board's own: medium on the compact look, bold elsewhere, and the look's for a shape without it", () => {
    const boards = boardShapes as Record<string, any>;
    expect([boards.cyd.label_weight, boards.hosyond40.label_weight, boards.guition.label_weight]).toEqual([500, 500, 700]);
    expect(labelWeight(boards.cyd)).toBe(500);
    expect(labelWeight({ dpi: 143, look: "compact" })).toBe(500);
    expect(labelWeight({ dpi: 170, look: "standard" })).toBe(700);
  });
});
