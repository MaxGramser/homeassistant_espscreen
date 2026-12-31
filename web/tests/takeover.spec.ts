// A tile that takes the page over, a plugin's (docs/PLUGINS.md "Takeover") or a player (docs/MEDIA_SHOW.md): a whole page
// does by itself, and keeps only a no.
import { describe, expect, it } from "vitest";
import { coversPage } from "../src/model/sizes";
import { canonicalOptions } from "../src/model/tile-options";

describe("takeover", () => {
  it("keeps that a plugin's tile over the whole page does not", () => {
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "full", takeover: false })).toMatchObject({ size: "full", takeover: false });
  });
  it("keeps it of a player, not of a favourite", () => {
    expect(canonicalOptions("media_player.office", { size: "full", takeover: false })).toMatchObject({ takeover: false });
    expect(canonicalOptions("media_player.office", { size: "full", display: "favorite", takeover: false })).not.toHaveProperty("takeover");
  });
  it("is the whole page on every cell of it too", () => {
    expect(coversPage("full", { columns: 3, rows: 3 })).toBe(true);
    expect(coversPage("square", { columns: 2, rows: 2 })).toBe(true);
    expect(coversPage("3x2", { columns: 3, rows: 2 })).toBe(true);
    expect(coversPage("square", { columns: 2, rows: 3 })).toBe(false);
  });
  it("goes with the size, and on is no word at all", () => {
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "2x2", takeover: false })).not.toHaveProperty("takeover");
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "full", takeover: true })).not.toHaveProperty("takeover");
    expect(canonicalOptions("light.desk", { size: "full", takeover: false })).not.toHaveProperty("takeover");
  });
});
