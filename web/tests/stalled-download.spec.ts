// A download of the preview's files that stands still (src/wasm/load.ts): it ends by itself and is asked for anew by the next
// preview, while one that is only slow takes as long as it takes. A file of its own: what came in is kept for the page.
import { afterEach, beforeEach, expect, it, vi } from "vitest";
import { t } from "../src/i18n";
import { arrival } from "../src/model/arrival";
import { loadFirmware } from "../src/wasm/load";
import { glassWith } from "./helpers/firmware";

const firmware = { HEAPU8: new Uint8Array(64), ccall: vi.fn(() => 1) };
vi.mock("../src/wasm/firmware_preview.js", () => ({ default: vi.fn(() => Promise.resolve(firmware)) }));

const WASM = new Uint8Array([0x00, 0x61, 0x73, 0x6d]);
/** A file that comes in a byte at a time, `every` so many milliseconds. */
const slowly = (every: number) => { let at = 0; return new Response(new ReadableStream({ async pull(to) {
  await new Promise((next) => setTimeout(next, every));
  if (at < WASM.length) to.enqueue(WASM.slice(at, ++at)); else to.close();
} })); };
/** A server that never answers; the request ends when it is given up, as fetch does. */
const never = (_url: string, options?: RequestInit) => new Promise<Response>((_, fail) => { options?.signal?.addEventListener("abort", () => fail(options.signal!.reason)); });

beforeEach(() => { vi.useFakeTimers(); vi.stubGlobal("WebAssembly", { compile: vi.fn(async () => ({})), instantiate: vi.fn(async () => ({})) }); });
afterEach(() => { vi.useRealTimers(); vi.unstubAllGlobals(); });

it("ends a download that stands still, says why, and asks for it anew; one that is slow is waited for", async () => {
  const fetched = vi.fn(never);
  vi.stubGlobal("fetch", fetched);
  let why = "";
  void loadFirmware(glassWith()).catch((error: Error) => { why = error.message; });
  await vi.advanceTimersByTimeAsync(14000);
  expect(why).toBe("");
  await vi.advanceTimersByTimeAsync(1500);
  expect(why).toBe(t("editor.api.no_answer"));
  expect(arrival.whole).toBe(0);

  vi.stubGlobal("fetch", vi.fn(async () => slowly(10000)));
  let ready = false;
  void loadFirmware(glassWith()).then(() => { ready = true; });
  await vi.advanceTimersByTimeAsync(60000);
  expect(ready).toBe(true);
});
