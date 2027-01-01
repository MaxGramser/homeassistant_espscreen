import { describe, expect, it } from "vitest";
import boardShapes from "../../screen_manager/app/boards.json";
import { cardHeight, energyFits, footHeight, uiScale } from "../src/model/ui-scale";

describe("the firmware's sizes in the editor (app 0.4.32)", () => {
  it("scales as ui::px does, from the board's density and look", () => {
    expect(uiScale({ dpi: 170, look: "standard" }).px(46)).toBe(46);
    expect(uiScale({ dpi: 143, look: "compact" }).px(34)).toBe(34);
    // A 7-inch at 133 dpi draws the standard look at 78 %: (46 x 78 + 50) / 100.
    expect(uiScale({ dpi: 133, look: "standard" }).px(46)).toBe(36);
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

describe("what stands under the tiles", () => {
  const seven = (boardShapes as Record<string, any>).waveshare7;
  it("takes its own height from them: the page bar, the Dock of the glass as it hangs, or the margin", () => {
    const { spacing } = seven, standing = { ...seven, width: seven.height, height: seven.width };
    expect(footHeight(seven, "bar")).toBe(spacing.page_bar);
    expect(footHeight(seven, null)).toBe(spacing.margin);
    expect([footHeight(seven, "dock"), footHeight(standing, "dock")]).toEqual(spacing.dock);
    expect(cardHeight(seven, 1, 1, 0, "bar") - cardHeight(seven, 1, 1, 0, "dock")).toBe(spacing.dock[0] - spacing.page_bar);
  });
});
