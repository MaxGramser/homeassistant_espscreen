// The editor starts in the Safari of an iPad that gets no newer one (iPadOS 15; docs/EMULATOR_ARCHITECTURE.md, "Who draws"):
// the app draws its tiles there, which helps nobody when the editor's own script does not run. The build writes newer ways
// of writing in older ones (vite.config.ts `target`). What it cannot rewrite is held here: a pattern that looks behind itself
// is an error in Safari before 16.4, and for a while one such pattern kept the whole editor from starting (2026-12-15).
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";

const SRC = join(__dirname, "..", "src");
const sources = (readdirSync(SRC, { recursive: true }) as string[]).filter((name) => /\.(ts|vue)$/.test(name));
// What came after Safari 15.4, and is neither rewritten nor asked for before it is used.
const LATER: [what: RegExp, since: string][] = [
  [/\(\?<[=!]/, "16.4"], [/\/[a-z]*v[a-z]*\.(test|exec)\(/, "17"],
  [/\.(toSorted|toReversed|toSpliced)\(/, "16"], [/\b(Object|Map)\.groupBy\(/, "17.4"], [/Promise\.withResolvers\(/, "17.4"],
  [/AbortSignal\.any\(/, "17.4"], [/AbortSignal\.timeout\(/, "16"], [/URL\.canParse\(/, "17"], [/new OffscreenCanvas\(/, "16.4"],
];

describe("the Safari of an older iPad", () => {
  it("knows every way of writing and every function the editor uses", () => {
    expect(sources.length).toBeGreaterThan(200);
    const found = sources.flatMap((name) => {
      const text = readFileSync(join(SRC, name), "utf8");
      return LATER.filter(([what]) => what.test(text)).map(([what, since]) => `${name}: ${what.source} (Safari ${since})`);
    });
    expect(found).toEqual([]);
  });
});
