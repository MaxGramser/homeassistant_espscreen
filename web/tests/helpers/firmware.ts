// What a test of the firmware preview needs around a stand-in for the firmware (firmware_preview.js is mocked).
import { vi } from "vitest";
import type { Glass } from "../../src/composables/useScreenGlass";
import type { Screen } from "../../src/types";

/** The glass of a 4-inch panel, or what a test says of it (FirmwarePreview's `glass`). */
export const glassWith = (own: Partial<Glass> = {}): Glass => ({ width: 480, height: 480, columns: 3, rows: 3, board: "guition", dpi: 170, look: "standard",
  pictures: true, inks: 0, dark: false, pluginsOf: undefined as unknown as Screen, values: {}, ...own });

/** The preview's files as `npm run dev` serves them, not packed (src/wasm/load.ts unpack), and a browser that compiles them. */
export function serveFirmware() {
  vi.stubGlobal("fetch", vi.fn(async () => new Response(new Uint8Array([0x00, 0x61, 0x73, 0x6d]))));
  vi.stubGlobal("WebAssembly", { compile: vi.fn(async () => ({})), instantiate: vi.fn(async () => ({})) });
}
