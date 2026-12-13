// A request that is given up after a while (src/model/within.ts).
import { beforeEach, describe, expect, it, vi } from "vitest";
import { answered, within } from "../src/model/within";

beforeEach(() => { vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] }); });

describe("a request the editor makes by itself", () => {
  it("ends after its time, when its owner ends, and not at all once it was answered", () => {
    const late = within(1000);
    vi.advanceTimersByTime(999);
    expect(late.signal.aborted).toBe(false);
    vi.advanceTimersByTime(1);
    expect(late.signal.aborted).toBe(true);
    const owner = new AbortController(), owned = within(1000, owner.signal);
    owner.abort();
    expect(owned.signal.aborted).toBe(true);
    expect(within(1000, owner.signal).signal.aborted).toBe(true);
    const answeredInTime = within(1000);
    answeredInTime.done();
    vi.advanceTimersByTime(5000);
    expect(answeredInTime.signal.aborted).toBe(false);
  });

  it("answers as its request does, and fails when that never answers, also one that does not notice it was ended", async () => {
    expect(await answered(1000, async () => "here")).toBe("here");
    let ended = false;
    const never = answered(1000, (signal) => new Promise(() => { signal.addEventListener("abort", () => { ended = true; }); }));
    const seen = never.then(() => "answered", (error: Error) => error.name);
    await vi.advanceTimersByTimeAsync(1000);
    expect(await seen).toBe("AbortError");
    expect(ended).toBe(true);
  });
});
