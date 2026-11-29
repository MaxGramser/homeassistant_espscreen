// The inks a screen's preview prints with (stores/screen.ts inksOf, docs/PAPER.md): a glass of e-paper shows its
// preview as the panel prints it, a glass that is lit as it always did.
import { describe, expect, it } from "vitest";
import { inksOf } from "../src/stores/screen";
import type { Screen } from "../src/types";

const screen = (shape: Record<string, unknown> | null) => ({ id: "s", name: "s", shape } as unknown as Screen);

describe("inksOf", () => {
  it("takes a screen's own shape, as the add-on gives it from its board", () => {
    expect(inksOf(screen({ width: 800, height: 480, columns: 4, rows: 4, inks: 2 }))).toBe(2);
  });
  it("takes a preview screen's from its board", () => {
    expect(inksOf(screen({ width: 800, height: 480, columns: 2, rows: 2, catalog: { inks: 2 } }))).toBe(2);
  });
  it("is 0 for a glass that is lit, and for no screen at all", () => {
    expect(inksOf(screen({ width: 480, height: 480, columns: 2, rows: 2 }))).toBe(0);
    expect(inksOf(screen(null))).toBe(0);
    expect(inksOf(undefined)).toBe(0);
  });
});
