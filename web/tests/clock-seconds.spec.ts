// A clock's seconds (docs/CLOCK_FACES.md, "Seconds"): stored as true on a clock tile whose face has them, and nowhere
// else, as core.validate_layout keeps them.
import { describe, expect, it } from "vitest";
import { canonicalOptions } from "../src/model/tile-options";
import { hasSeconds } from "../src/model/clock-faces";

describe("a clock's seconds", () => {
  it("are the choice of the faces with hands, Stack and LCD", () => {
    for (const face of ["analog", "dial", "fan", "onedot", "pride", "stack", "lcd"]) expect(hasSeconds(face)).toBe(true);
    for (const face of ["digital", "ring", "sun", "dots", "words", "wander", "corner", undefined]) expect(hasSeconds(face)).toBe(false);
  });
  it("stay on a face that has them and leave everywhere else", () => {
    expect(canonicalOptions("screen.clock", { display: "lcd", seconds: true })).toEqual({ display: "lcd", seconds: true });
    expect(canonicalOptions("screen.clock", { display: "lcd", seconds: false })).toEqual({ display: "lcd" });
    expect(canonicalOptions("screen.clock", { display: "ring", seconds: true })).toEqual({ display: "ring" });
    expect(canonicalOptions("light.a", { seconds: true })).toEqual({});
  });
});
