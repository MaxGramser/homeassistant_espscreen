// The firmware preview's binary ships gzipped (vite.config.ts packedFirmware) and the editor unpacks it itself
// (src/wasm/load.ts unpack): the download does not depend on what Home Assistant's ingress compresses, and the bundle
// carries a third of it. `npm run dev` and the tests hand the file as it is.
import { readFileSync } from "node:fs";
import { gzipSync } from "node:zlib";
import { describe, expect, it, vi } from "vitest";
import { unpack } from "../src/wasm/load";

vi.mock("../src/wasm/firmware_preview.js", () => ({ default: vi.fn() }));

const wasm = () => { const bytes = readFileSync("src/wasm/firmware_preview.wasm"); return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength); };

describe("The firmware preview's binary, packed", () => {
  it("unpacks the gzipped binary a build ships to the very bytes of the firmware", async () => {
    // The binary's first 2 MB, packed as the build packs it: all 18 MB takes seconds while the other tests run.
    const raw = new Uint8Array(wasm(), 0, 2 * 1024 * 1024);
    const packed = gzipSync(raw, { level: 9 });
    expect(packed.byteLength).toBeLessThan(raw.byteLength / 2);
    const unpacked = new Uint8Array(await unpack(packed.buffer.slice(packed.byteOffset, packed.byteOffset + packed.byteLength)));
    expect(unpacked.byteLength).toBe(raw.byteLength);
    expect(Buffer.from(unpacked).equals(Buffer.from(raw))).toBe(true);
  });
  it("hands a binary that is not packed on as it is", async () => {
    const raw = wasm();
    expect(await unpack(raw)).toBe(raw);
    expect([...new Uint8Array(raw, 0, 4)]).toEqual([0x00, 0x61, 0x73, 0x6d]);
  });
  it("says so when the browser cannot unpack it", async () => {
    vi.stubGlobal("DecompressionStream", undefined);
    const packed = gzipSync(Buffer.from("firmware"));
    await expect(unpack(packed.buffer.slice(packed.byteOffset, packed.byteOffset + packed.byteLength))).rejects.toThrow(/cannot unpack/);
    vi.unstubAllGlobals();
  });
  it("builds the bundle with the binary packed, and without it unpacked", () => {
    const config = readFileSync("vite.config.ts", "utf8");
    expect(config).toMatch(/plugins: \[[^\]]*packedFirmware\(\)/);
    expect(readFileSync("src/wasm/load.ts", "utf8")).toContain('from "virtual:firmware-preview-wasm"');
  });
});
