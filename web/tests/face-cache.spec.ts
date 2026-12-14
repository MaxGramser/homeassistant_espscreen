// The pictures kept in the browser (model/face-cache.ts) are a help, never something the editor waits for: a database that
// answers late, or not at all, is one that keeps nothing (a library stood still for 54 seconds behind one, 2026-12-14).
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";

beforeEach(() => { vi.resetModules(); vi.useFakeTimers(); });
afterEach(() => { vi.useRealTimers(); });

/** A database of which every request stands still, as behind a long queue. */
function stuck() {
  const request = () => ({}) as any, store = { index: () => ({ getAllKeys: request, openKeyCursor: request }), get: request, put: request, count: request };
  return { open: () => { const opened = request(); queueMicrotask(() => { opened.result = { transaction: () => ({ objectStore: () => store }) }; opened.onsuccess(); }); return opened; } };
}

describe("the pictures kept in the browser", () => {
  it.each([["that answers nothing", stuck()], ["that does not open", { open: () => ({}) }], ["that is not there", undefined]])("are none in a database %s, and soon", async (_what, indexedDB) => {
    vi.stubGlobal("indexedDB", indexedDB);
    const { keptFaces, keptKeys } = await import("../src/model/face-cache");
    let answer: unknown = "still waiting";
    void Promise.all([keptKeys("hall"), keptFaces(["a"])]).then((both) => { answer = both; });
    await vi.advanceTimersByTimeAsync(1600);
    expect(answer).toEqual([[], []]);
  });
});
