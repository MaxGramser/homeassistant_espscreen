// A plugin's tile that takes the page over (docs/PLUGINS.md "Takeover"): a whole page does by itself, and keeps only a no.
import { describe, expect, it } from "vitest";
import { canonicalOptions } from "../src/model/tile-options";

describe("takeover", () => {
  it("keeps that a plugin's tile over the whole page does not", () => {
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "full", takeover: false })).toMatchObject({ size: "full", takeover: false });
  });
  it("goes with the size, and on is no word at all", () => {
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "2x2", takeover: false })).not.toHaveProperty("takeover");
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "full", takeover: true })).not.toHaveProperty("takeover");
    expect(canonicalOptions("light.desk", { size: "full", takeover: false })).not.toHaveProperty("takeover");
  });
});
