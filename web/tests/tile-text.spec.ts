// The unit a card writes after a number (model/tile-text.ts), as the firmware spaces it.
import { describe, expect, it } from "vitest";
import { unitSuffix } from "../src/model/tile-text";

describe("the firmware's number rules", () => {
  it("spaces a unit as Home Assistant does", () => {
    expect([unitSuffix("°"), unitSuffix("%"), unitSuffix("%", true), unitSuffix("kWh"), unitSuffix(undefined)]).toEqual(["°", "%", " %", " kWh", ""]);
  });
});
