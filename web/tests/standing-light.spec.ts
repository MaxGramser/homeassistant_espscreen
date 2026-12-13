import { describe, expect, it } from "vitest";
import { cardLook } from "../src/model/card-layout";
import { tallCard, standingLight, type TallInput } from "../src/model/tall-layout";
import { lineOf, touchMin, uiScale } from "../src/model/ui-scale";

const shape = { width: 480, height: 480, dpi: 170, look: "standard" };
const look = cardLook(shape);
const input: TallInput = { domain: "light", name: "Lamp", line: "70 %", code: "F0335", controls: "brightness_vertical",
  panel: true, keys: 0, modes: 0, bigKey: false, action: false, full: false, volume: false };

describe("the standing light mockup", () => {
  it("uses the common geometry for the slider and power key", () => {
    const width = 120, height = 250;
    const layout = standingLight({ width, height, nameH: lineOf(look.label), stateH: lineOf(look.sublabel), icon: look.circle,
      gap: uiScale(shape).px(8), touch: touchMin(shape), reach: 740, rows: [] })!;
    expect(layout).not.toBeNull();
    const card = tallCard(shape, look, width, height, input)!;
    expect(card.standingLight).toEqual({ slider: layout.slider, power: layout.power });
    expect(card.circle).toBeNull();
    expect(card.panel).toBeNull();
    expect(card.title?.align).toBe("center");
    expect(card.value?.text).toBe("70 %");
  });
  it("fits the measured dense Guition content without shrinking either touch target", () => {
    const m = { width: 115, height: 172, nameH: 21, stateH: 19, icon: 54, gap: 8, touch: 48, reach: 400, rows: [] };
    const l = standingLight(m)!;
    expect(l.state.h).toBe(19);
    expect(l.slider).toEqual({ x: 29, y: 44, w: 57, h: 76 });
    expect(l.power).toEqual({ x: 29, y: 124, w: 57, h: 48 });
    const roomy = standingLight({ ...m, height: 242 })!;
    expect(roomy.slider).toEqual({ x: 9, y: 48, w: 96, h: 138 });
    expect(tallCard(shape, look, 115, 172, input)?.standingLight).toBeDefined();
  });
  it("keeps the normal heading where the two controls do not fit", () => {
    const card = tallCard(shape, look, 120, 110, input)!;
    expect(card.standingLight).toBeUndefined();
    expect(card.panel).toBeNull();
    expect(card.title?.text).toBe("Lamp");
  });
  it("does not change the ordinary horizontal slider", () => {
    const card = tallCard(shape, look, 120, 250, { ...input, controls: "brightness" })!;
    expect(card.standingLight).toBeUndefined();
    expect(card.panel?.kind).toBe("brightness");
  });
});
