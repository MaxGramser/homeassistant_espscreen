// A screen built with a theme (docs/THEMES.md, "In the editor"): the glass the editor draws has the theme's colours and its
// cards the theme's corner, and a picture of it is another picture than the same screen without.
import { describe, expect, it } from "vitest";
import { glassOf } from "../src/composables/useScreenGlass";
import { questionOf } from "../src/model/app-question";
import { glassColours, rolesOf } from "../src/model/glass-colours";
import { frameOf, wornShape } from "../src/model/ui-scale";
import type { ScreenTheme } from "../src/model/preview";
import type { Screen } from "../src/types";

const theme: ScreenTheme = { key: "paper@1.0.0-abc", live: { stroke: 80 }, letters: true, colors: { PAGE: [0xe9e1ce, 0x1d1b17] }, states: {}, corners: { card: 4 } };
const shape = { width: 480, height: 480, columns: 3, rows: 3, dpi: 170, look: "standard", board: "guition", spacing: { margin: 16, gap: 12, tile_pad: 12, radius: 22 } };
const screen = (worn: ScreenTheme | null) => ({ id: "text.hall", name: "Hall", online: true, layout: {}, shape, theme: worn } as unknown as Screen);

describe("a screen's theme in the editor", () => {
  it("gives the glass its colours, in the light and the dark look, and leaves the others", () => {
    expect(glassColours(false, 0, theme)["--glass-page"]).toBe("#e9e1ce");
    expect(glassColours(true, 0, theme)["--glass-page"]).toBe("#1d1b17");
    expect(glassColours(false, 0, theme)["--glass-ink"]).toBe(glassColours()["--glass-ink"]);
  });
  it("leaves a glass of ink its own tones", () => {
    expect(rolesOf(4, theme)).toBe(rolesOf(4));
  });
  it("gives the cards its corner, at the board's scale", () => {
    expect(frameOf(wornShape(shape, theme)).radius).toBe(4);
    expect(frameOf(wornShape({ ...shape, dpi: 340 }, theme)).radius).toBe(8);
    expect(wornShape(shape, null)).toBe(shape);
    expect(wornShape(shape, { corners: {} })).toBe(shape);
  });
  it("is what the preview and the app draw with", () => {
    const glass = glassOf(screen(theme), { columns: 3, rows: 3 })!;
    expect(glass.theme).toMatchObject({ key: theme.key, screen: "text.hall" });
    expect(questionOf(glass, { plugins: [], language: "en", name: "" })).toMatchObject({ theme: { screen: "text.hall", key: theme.key } });
    expect(questionOf(glassOf(screen(null), { columns: 3, rows: 3 })!, { plugins: [], language: "en", name: "" })).not.toHaveProperty("theme");
  });
});
