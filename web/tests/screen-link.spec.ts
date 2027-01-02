// A screen's Wi-Fi in the editor (model/screen-link.ts): the mark of now beside its name, and words only for what lasts.
import { describe, expect, it } from "vitest";
import { t } from "../src/i18n";
import { linkMark, linkTrouble } from "../src/model/screen-link";
import { screenPlace } from "../src/model/screen-status";
import { CABLE_GLYPH, WIFI_GLYPHS, glyph } from "../src/model/topbar";
import type { Screen } from "../src/types";

const screen = (link: Screen["link"], more: Partial<Screen> = {}) => ({ id: "s", name: "S", online: true,
  layout: { title: "", tiles: [] }, link, ...more }) as Screen;
const good = { signal: -62, bars: 3, falls: 0, trouble: null };

describe("a screen's Wi-Fi", () => {
  it("is a quiet mark with the signal in its words", () => {
    expect(linkMark(screen(good))).toEqual({ glyph: glyph(WIFI_GLYPHS[3]!), label: t("editor.link.label"), text: `${t("editor.link.quality.good")} · −62 dBm`, warn: false });
    expect(linkTrouble(screen(good))).toBeNull();
  });
  it("does not warn about a weak moment, only about what lasts", () => {
    const weak = { signal: -83, bars: 1, falls: 2, trouble: null };
    expect(linkMark(screen(weak))?.warn).toBe(false);
    expect(linkTrouble(screen(weak))).toBeNull();
    expect(linkMark(screen({ ...weak, trouble: "weak" }))?.warn).toBe(true);
    expect(linkTrouble(screen({ ...weak, trouble: "weak" }))?.text).toBe(t("editor.link.trouble.weak"));
  });
  it("says how often a connection fell away, without colouring a good signal", () => {
    const falls = screen({ ...good, falls: 9, trouble: "falls" });
    expect(linkMark(falls)?.warn).toBe(false);
    expect(linkTrouble(falls)?.why).toContain("9");
  });
  it("says a screen on its network cable, with the speed", () => {
    const cable = { signal: null, bars: 0, falls: 0, trouble: null, cable: "100 Mbit/s" };
    expect(linkMark(screen(cable))).toEqual({ glyph: glyph(CABLE_GLYPH), label: "Ethernet", text: "100 Mbit/s", warn: false });
    expect(linkMark(screen({ ...cable, cable: "" }))?.text).toBe(t("editor.common.online"));
    expect(linkMark(screen(cable, { online: false }))).toBeNull();
  });
  it("has no mark for a screen that is away, not measured, of an older app or of the editor alone", () => {
    for (const none of [screen(good, { online: false }), screen({ signal: null, bars: 0, falls: 0, trouble: null }), screen(null), screen(undefined), screen(good, { virtual: true })])
      expect(linkMark(none)).toBeNull();
  });
  it("stands beside the room and the board", () => {
    expect(screenPlace(screen(good, { area: "Hall" }))).toBe("Hall");
    expect(screenPlace(screen(good))).toBe("");
  });
});
