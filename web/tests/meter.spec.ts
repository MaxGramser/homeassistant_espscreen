import { describe, expect, it } from "vitest";
import { canonicalOptions } from "../src/model/tile-options";
import { meterColors, meterThresholds, startThresholds, suggestRange } from "../src/model/meter";
import rules from "../src/model/page-rules.json";

describe("the meter's options (meter.validate)", () => {
  it("keeps no default and nothing of the meter on another display or another domain", () => {
    expect(canonicalOptions("sensor.co2", { display: "meter", meter: "ring", segments: 1, colors: undefined, thresholds: [] })).toEqual({ display: "meter" });
    expect(canonicalOptions("sensor.co2", { display: "meter", segments: 2, colors: ["green", "red"], thresholds: [1360] }))
      .toEqual({ display: "meter", segments: 2, thresholds: [1360] });
    expect(canonicalOptions("sensor.co2", { display: "meter", segments: 3, colors: ["red", "orange", "green"], thresholds: [20, 50], min: 0, max: 100, meter: "bar" }))
      .toEqual({ display: "meter", segments: 3, colors: ["red", "orange", "green"], thresholds: [20, 50], min: 0, max: 100, meter: "bar" });
    // One end of a range is no range; a range the wrong way round neither.
    expect(canonicalOptions("sensor.co2", { display: "meter", min: 400 })).toEqual({ display: "meter" });
    expect(canonicalOptions("sensor.co2", { display: "meter", min: 10, max: 5 })).toEqual({ display: "meter" });
    // One segment keeps a colour of its own and no thresholds.
    expect(canonicalOptions("sensor.co2", { display: "meter", colors: ["blue"], thresholds: [5] })).toEqual({ display: "meter", colors: ["blue"] });
    expect(canonicalOptions("sensor.co2", { display: "graph", meter: "tape", min: 0, max: 5, segments: 2, colors: ["green", "red"], thresholds: [4] })).toEqual({ display: "graph" });
    expect(canonicalOptions("light.a", { display: "meter", meter: "tape" })).toEqual({ display: "meter" });
  });

  it("starts the thresholds at 80 % and 90 % of the range, in round numbers of the sensor's unit", () => {
    expect(startThresholds(400, 1600, 3)).toEqual([1360, 1480]);
    expect(startThresholds(16, 26, 3)).toEqual([24, 25]);
    expect(startThresholds(0, 100, 3)).toEqual([80, 90]);
    expect(startThresholds(0, 3000, 3)).toEqual([2400, 2700]);
    expect(startThresholds(0, 100, 2)).toEqual([80]);
    expect(startThresholds(0, 100, 1)).toEqual([]);
    // Without thresholds of its own the screen puts them there too.
    expect(meterThresholds({ display: "meter", segments: 3, min: 400, max: 1600 })).toEqual([1360, 1480]);
    expect(meterColors({ display: "meter", segments: 3 })).toEqual(rules.meter.defaultColors["3"]);
  });

  it("suggests a range of its own that holds the value", () => {
    expect(suggestRange(840)).toEqual([0, 1000]);
    expect(suggestRange(-12)).toEqual([-20, 0]);
    expect(suggestRange(840, [420, 600, null, 1210])).toEqual([400, 1300]);
    const [low, high] = suggestRange(21.4, [19.2, 20.1, 23.8]);
    expect(low).toBeLessThanOrEqual(19.2); expect(high).toBeGreaterThanOrEqual(23.8);
  });
});
