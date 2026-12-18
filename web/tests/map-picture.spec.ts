// A floor plan of one's own over a robot's map: where it lies by itself, moved and scaled.
import { describe, expect, it } from "vitest";
import { asFitted, moved, percent, scaled } from "../src/model/map-picture";

const close = (a: number[], b: number[]) => a.forEach((value, i) => expect(value).toBeCloseTo(b[i], 5));
describe("a floor plan of one's own", () => {
  it("lies over the whole frame when it has the shape of the download, and whole in its middle otherwise", () => {
    close(asFitted(1536, 1024), [0, 0, 1, 1]);
    close(asFitted(1530, 1024), [0, 0, 1, 1]);
    close(asFitted(1024, 1024), [1 / 6, 0, 2 / 3, 1]);
    close(asFitted(1792, 1024), [0, (1 - 1.5 / 1.75) / 2, 1, 1.5 / 1.75]);
  });
  it("moves with the pointer and scales around its middle in its own shape", () => {
    const own = asFitted(1024, 1024), there = moved(own, 0.1, -0.05), large = scaled(there, own, 150);
    expect(percent(large, own)).toBe(150);
    expect(large[2] / large[3]).toBeCloseTo(own[2] / own[3], 6);
    expect(large[0] + large[2] / 2).toBeCloseTo(there[0] + there[2] / 2, 6);
    expect(large[1] + large[3] / 2).toBeCloseTo(there[1] + there[3] / 2, 6);
    close(scaled(large, own, 100), there);
  });
});
