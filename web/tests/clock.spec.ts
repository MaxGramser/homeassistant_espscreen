// The editor's clock at one moment (model/clock.ts): the top bar and the screensaver read the same sample, in the screens'
// language.
import { describe, expect, it } from "vitest";
import { clockSample } from "../src/model/clock";

const evening = new Date(2026, 9, 10, 19, 5);

describe("a clock sample", () => {
  it("writes the time and the date as the screens do, on either clock", () => {
    expect(clockSample(evening, true)).toEqual({ time: "19:05", date: "Sa 10 Oct" });
    expect(clockSample(evening.getTime(), false)).toEqual({ time: "7:05 PM", date: "Sa 10 Oct" });
  });
});
