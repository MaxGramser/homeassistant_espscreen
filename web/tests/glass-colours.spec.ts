// The screen's own colours where the editor draws its glass (model/glass-colours.ts): the firmware's roles, in the look
// the chosen screen is set to (App.vue follows its Dark mode), set on the page's root. The stylesheet takes them from there (.device, the library's strip).
import { readFileSync } from "node:fs";
import { describe, expect, it } from "vitest";
import { mount } from "@vue/test-utils";
import { applyGlassColours, glassColours } from "../src/model/glass-colours";
import UiSegmented from "../src/components/ui/UiSegmented.vue";

const theme = readFileSync("../components/smart_display/theme.h", "utf8");
const role = (name: string, dark = false) =>
  `#${theme.match(new RegExp(`/\\* ${name} \\*/\\s+\\{0x([0-9A-F]{6}), 0x([0-9A-F]{6})`))![dark ? 2 : 1].toLowerCase()}`;

describe("the glass's colours", () => {
  it("are the firmware's page and word roles, light or dark as the screen is set", () => {
    for (const dark of [false, true]) {
      expect(glassColours(dark)).toMatchObject({ "--glass-page": role("PAGE", dark), "--glass-page-soft": role("PAGE_SOFT", dark),
        "--glass-ink": role("INK", dark), "--glass-ink-soft": role("INK_SOFT", dark), "--glass-muted": role("MUTED", dark) });
    }
  });
  it("are the tones of a panel of e-paper where the screen has one, as its preview shows them", () => {
    // Four greys: the page is the panel's light grey, a card its paper, and words, lines and quiet words all ink.
    expect(glassColours(false, 4)).toMatchObject({ "--glass-page": "#cccccc", "--glass-card": "#ffffff", "--glass-ink": "#000000",
      "--glass-ink-soft": "#000000", "--glass-muted": "#000000", "--glass-line": "#000000", "--glass-tick": "#5b5b5b" });
    // Dark trades paper and ink.
    expect(glassColours(true, 4)).toMatchObject({ "--glass-page": "#5b5b5b", "--glass-card": "#000000", "--glass-ink": "#ffffff" });
    // Two inks: the page is a raster, here the grey its dots come to.
    expect(glassColours(false, 2)).toMatchObject({ "--glass-page": "#e0e0e0", "--glass-card": "#ffffff", "--glass-ink": "#000000" });
    expect(glassColours(false, 0)).toEqual(glassColours());
  });
  it("are set on the root, and the stylesheet writes no colour of its own for the page mockup", () => {
    applyGlassColours(document.documentElement, true);
    expect(document.documentElement.style.getPropertyValue("--glass-page")).toBe(role("PAGE", true));
    expect(document.documentElement.dataset.glass).toBe("dark");
    applyGlassColours();
    expect(document.documentElement.style.getPropertyValue("--glass-page")).toBe(role("PAGE"));
    const css = readFileSync("src/styles/app.css", "utf8");
    expect(css).toMatch(/\.device \{ background: var\(--glass-page\);[^}]*color: var\(--glass-ink\);/);
    // The glass has one colour in the stylesheet: no rule writes the page's own number.
    const page = role("PAGE"), ink = role("INK");
    expect(css.toLowerCase()).not.toContain(`background: ${page}`);
    expect(css.toLowerCase()).not.toContain(`${page};`);
    expect(css.toLowerCase()).not.toMatch(new RegExp(`\\.(bar-strip|mini-page|strip-slot)[^{]*\\{[^}]*${ink}`));
  });
});

describe("a segmented choice (UiSegmented)", () => {
  const segments = [{ value: "tiles", label: "Tiles" }, { value: "list", label: "List" }];
  it("takes another choice, and never goes off on a second press", async () => {
    const view = mount(UiSegmented, { props: { modelValue: "tiles", segments, label: "View" } });
    const [tiles, list] = view.findAll("button");
    expect(tiles.attributes("data-state")).toBe("on");
    await list.trigger("click");
    expect(view.emitted("update:modelValue")).toEqual([["list"]]);
    await tiles.trigger("click");
    expect(view.emitted("update:modelValue")).toEqual([["list"]]);
  });
});
