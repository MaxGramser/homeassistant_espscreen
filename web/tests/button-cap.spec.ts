// A button's key in the mockup (model/button-cap.ts), as the glass paints it (theme_lit.h cap, tests/test_button_cap.cpp):
// the same colours get the same words, and every coloured key reads at 3:1 at least. And a button's presses as the
// inspector makes and reads them (model/button.ts).
import { describe, expect, it } from "vitest";
import { buttonColor, cap, contrast, NEUTRAL } from "../src/model/button-cap";
import { kindOf, pressOf, withEntity } from "../src/model/button";

describe("a button's key", () => {
  const cases: [string, number][] = [["red", 0xffffff], ["deep-orange", 0xffffff], ["green", 0xffffff], ["blue", 0xffffff], ["indigo", 0xffffff],
    ["purple", 0xffffff], ["teal", 0xffffff], ["amber", 0x1c1c1c], ["yellow", 0x1c1c1c], ["lime", 0x1c1c1c], ["orange", 0x1c1c1c], ["light-blue", 0xffffff]];
  it.each(cases)("%s bold takes the words the glass gives it, and soft and bold read", (name, ink) => {
    const key = cap(buttonColor(name), false, true);
    expect(key.ink).toBe(ink);
    expect(contrast(key.ink, key.face)).toBeGreaterThanOrEqual(3);
    // Soft, the default: ink words at 4.5:1 and the icon at 3:1 on a pastel of the colour.
    const soft = cap(buttonColor(name));
    expect(contrast(soft.ink, soft.face)).toBeGreaterThanOrEqual(4.5);
    expect(contrast(soft.icon, soft.face)).toBeGreaterThanOrEqual(3);
  });
  it("pure white and pure black are themselves, with words that read", () => {
    for (const name of ["white", "black"]) for (const bold of [false, true]) {
      const key = cap(buttonColor(name), false, bold);
      expect(key.face).toBe(name === "white" ? 0xffffff : 0);
      expect(contrast(key.ink, key.face)).toBeGreaterThanOrEqual(7);
    }
  });
  it("a neutral key has ink words and a line", () => {
    const key = cap(NEUTRAL);
    expect(contrast(key.ink, key.face)).toBeGreaterThanOrEqual(4.5);
    expect(key.rim).toBe(1);
  });
  it("every key has a card's hairline, and white's shows on a light page", () => {
    for (const name of [undefined, "white", "black", "red", "yellow"]) for (const bold of [false, true]) {
      expect(cap(buttonColor(name), false, bold).rim).toBe(1);
    }
    expect(cap(buttonColor("white")).line).not.toBe(0xffffff);
  });
});

describe("a button's presses", () => {
  it("reads what it stores", () => {
    expect(kindOf({ page: "p1" })).toBe("page");
    expect(kindOf({ local: "standby" })).toBe("standby");
    expect(kindOf({ action: "scene.turn_on", target: "scene.movie" })).toBe("scene");
    expect(kindOf({ action: "homeassistant.toggle", target: "light.desk", page: "p2" })).toBe("toggle");
    expect(kindOf({ action: "light.turn_on", target: "light.desk", data: { brightness_pct: 30 } })).toBe("custom");
    expect(kindOf(undefined)).toBe("none");
  });
  it("waits for an entity, keeps the page after an action, and leaves a page for the screen's own", () => {
    expect(pressOf("scene", { local: "home" }, "p1")).toBeNull();
    const press = withEntity("toggle", { action: "scene.turn_on", target: "scene.movie", page: "p2" }, "light.desk");
    expect(press).toEqual({ action: "homeassistant.toggle", target: "light.desk", page: "p2" });
    expect(pressOf("page", { local: "home" }, "p1")).toEqual({ page: "p1" });
    expect(pressOf("back", { page: "p2" }, "p1")).toEqual({ local: "back" });
    expect(withEntity("press", undefined, "input_button.bell")).toEqual({ action: "input_button.press", target: "input_button.bell" });
  });
});
