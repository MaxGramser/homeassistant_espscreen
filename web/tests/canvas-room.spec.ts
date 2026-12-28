// A canvas is emptied once nobody needs it (model/canvas-room.ts), and never before: Safari counts every canvas that was
// only forgotten against the room of the page.
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { hold, letGo } from "../src/model/canvas-room";

const made = () => Object.assign(document.createElement("canvas"), { width: 40, height: 30 });
const pixels = (canvas: HTMLCanvasElement) => canvas.width * canvas.height;

describe("the room canvases take", () => {
  beforeEach(() => { vi.useFakeTimers(); });
  afterEach(() => { vi.runOnlyPendingTimers(); vi.useRealTimers(); document.body.innerHTML = ""; });

  it("empties a canvas its maker let go of, a moment later", () => {
    const canvas = made();
    letGo(canvas);
    expect(pixels(canvas)).toBe(1200);
    vi.advanceTimersByTime(300);
    expect(pixels(canvas)).toBe(0);
  });

  it("leaves one that is shown until the last who shows it is done", () => {
    const canvas = made(), one = hold(canvas), two = hold(canvas);
    letGo(canvas);
    vi.advanceTimersByTime(1000);
    one(); one();
    vi.advanceTimersByTime(1000);
    expect(pixels(canvas)).toBe(1200);
    two();
    vi.advanceTimersByTime(300);
    expect(pixels(canvas)).toBe(0);
  });

  it("empties none that its maker keeps, whoever showed it", () => {
    const canvas = made();
    hold(canvas)();
    vi.advanceTimersByTime(1000);
    expect(pixels(canvas)).toBe(1200);
  });

  it("lets one pass from hand to hand, and one on the page fade out", () => {
    const passed = made(), fading = made();
    document.body.append(fading);
    letGo(passed); letGo(fading);
    const held = hold(passed);
    vi.advanceTimersByTime(1000);
    expect([pixels(passed), pixels(fading)]).toEqual([1200, 1200]);
    held(); fading.remove();
    vi.advanceTimersByTime(300);
    expect([pixels(passed), pixels(fading)]).toEqual([0, 0]);
  });
});
