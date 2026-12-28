// The editor's own service worker (src/own-worker.ts): registered for the page's own address, and only where a browser
// has workers.
import { describe, expect, it, vi } from "vitest";
import { standApart } from "../src/own-worker";

describe("own worker", () => {
  it("registers the app's worker for the page's own address", () => {
    const register = vi.fn(async () => ({}));
    standApart({ serviceWorker: { register } } as unknown as Navigator, true);
    expect(register).toHaveBeenCalledWith("sw.js", { scope: "./" });
  });
  it("does nothing where a browser has no workers", () => {
    const register = vi.fn(async () => ({}));
    standApart({ serviceWorker: { register } } as unknown as Navigator, false);
    standApart({} as Navigator, true);
    expect(register).not.toHaveBeenCalled();
  });
});
