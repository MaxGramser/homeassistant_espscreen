// Turns for heavy work (model/turns.ts): a few at a time, the rest in line, and a place in line can be given up.
import { describe, expect, it } from "vitest";
import { turns } from "../src/model/turns";

describe("turns", () => {
  it("runs two at a time and starts the next when one is done", () => {
    const take = turns(2), started: string[] = [];
    const leave = ["a", "b", "c", "d"].map((name) => take(() => started.push(name)));
    expect(started).toEqual(["a", "b"]);
    leave[0]!();
    expect(started).toEqual(["a", "b", "c"]);
    // Given back twice counts once.
    leave[0]!();
    expect(started).toEqual(["a", "b", "c"]);
  });
  it("lets a place in line go without a turn", () => {
    const take = turns(1), started: string[] = [];
    const first = take(() => started.push("a")), second = take(() => started.push("b"));
    take(() => started.push("c"));
    second();
    first();
    expect(started).toEqual(["a", "c"]);
  });
});
