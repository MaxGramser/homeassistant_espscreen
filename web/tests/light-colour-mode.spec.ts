import { describe, expect, it } from "vitest";
import { lampColor, tilePalette } from "../src/model/tile-palette";
import { fromLight, lampNow, lightNow, shown } from "../src/model/light-presets";
import { reportedColour } from "../src/model/light-colour-value";

// The active mode, not the mere presence of an attribute, decides a light's colour.
// A report may retain the other mode's last value.
const attributes = {
  supported_color_modes: ["color_temp", "hs"],
  min_color_temp_kelvin: 2200,
  max_color_temp_kelvin: 6500,
  brightness: 153,
  color_temp_kelvin: 2200,
  hs_color: [240, 100],
};
const live = (a: Record<string, unknown> = {}, state = "on") => ({ state, a: { ...attributes, ...a } });
const accent = (a: Record<string, unknown> = {}, state = "on") => tilePalette("light.a", live(a, state)).accent;
const white = { b: 60, k: 2200 }, colour = { b: 60, h: 240, s: 100 };

describe("active light colour mode in the editor", () => {
  it("paints the warm endpoint rather than a stale HS colour", () => {
    expect(accent({ color_mode: "color_temp" })).toBe("#ff9c32");
  });
  it("paints the cool endpoint without needing an HS equivalent", () => {
    expect(accent({ color_mode: "color_temp", color_temp_kelvin: 6500, hs_color: null })).toBe("#c6e6ff");
  });
  it("uses HS when it is active, even with an old Kelvin value", () => {
    expect(accent({ color_mode: "hs" })).toBe(`#${lampColor(240, 100).toString(16).padStart(6, "0")}`);
  });
  it("matches the active colour preset rather than the old white preset", () => {
    expect(shown([white, colour], lightNow(live({ color_mode: "hs" })))).toBe(1);
  });
  it("captures the active HS pair, including zero saturation, when creating a preset", () => {
    expect(fromLight(live({ color_mode: "hs", hs_color: [240, 0] }))).toEqual({ b: 60, h: 240, s: 0 });
  });
  it("still matches a white preset when white is active", () => {
    expect(shown([white, colour], lightNow(live({ color_mode: "color_temp" })))).toBe(0);
  });
  it("keeps the existing Kelvin-first preset inference when no mode is reported", () => {
    expect(shown([white, colour], lightNow(live()))).toBe(0);
  });
  it("uses the native Kelvin gradient between its endpoints and clamps the reported value to the lamp's range", () => {
    expect(accent({ color_mode: "color_temp", color_temp_kelvin: 4350 })).toBe("#e2c098");
    expect(accent({ color_mode: "color_temp", color_temp_kelvin: 2000 })).toBe("#ff9c32");
    expect(accent({ color_mode: "color_temp", min_color_temp_kelvin: 6500 })).toBe("#ffc107");
  });
  it("accepts every HA chromatic mode and normalises hue 360 without losing saturation zero", () => {
    for (const mode of ["hs", "rgb", "rgbw", "rgbww", "xy"])
      expect(fromLight(live({ color_mode: mode, hs_color: [360, 0] }))).toEqual({ b: 60, h: 0, s: 0 });
  });
  it("does not capture a stale or incomplete active colour", () => {
    expect(fromLight(live({ color_mode: "hs", hs_color: [240, null] }))).toEqual({ b: 60 });
    expect(fromLight(live({ color_mode: "color_temp", color_temp_kelvin: null }))).toEqual({ b: 60 });
    expect(fromLight(live({ color_mode: "brightness" }))).toEqual({ b: 60 });
    expect(reportedColour("off", attributes)).toEqual({ kind: "unknown" });
  });
  it("keeps the existing lamp-group member payload rules", () => {
    expect(lampNow(live({ color_mode: "hs" }))).toMatchObject({ kelvin: 2200, hue: 240, saturation: 100 });
  });
  it("does not paint an off light in its last active colour", () => {
    expect(accent({ color_mode: "hs" }, "off")).toBe("#9e9e9e");
  });
});
