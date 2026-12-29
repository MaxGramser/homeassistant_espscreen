// A plugin's tile that takes the page over (docs/PLUGINS.md "Takeover"): the option is a whole page's alone.
import { describe, expect, it } from "vitest";
import { canonicalOptions } from "../src/model/tile-options";

describe("takeover", () => {
  it("is kept on a plugin's tile over the whole page", () => {
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "full", takeover: true })).toMatchObject({ size: "full", takeover: true });
  });
  it("goes with the size, and off is no word at all", () => {
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "2x2", takeover: true })).not.toHaveProperty("takeover");
    expect(canonicalOptions("plugin:plane_radar.radar", { size: "full", takeover: false })).not.toHaveProperty("takeover");
    expect(canonicalOptions("light.desk", { size: "full", takeover: true })).not.toHaveProperty("takeover");
  });
});
