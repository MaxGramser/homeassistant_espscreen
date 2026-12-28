// The built preview as the tests and the layout audit start one in Node: the binary and its font packs read from
// web/src/wasm, as the editor fetches them (web/src/wasm/load.ts). A module from here takes `_preview_init` at once: the
// pack of the glass's profile is handed over first, by the density, or by the `board` a test names, whose tier it then is
// too (the full one where none is named).
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import createFull from '../src/wasm/firmware_preview.js';
import createLite from '../src/wasm/firmware_preview_lite.js';

const built = (name) => join(dirname(fileURLToPath(import.meta.url)), '../src/wasm', name);
// Each tier with its own binary (toolchain.TIERS): a board of 4 MB runs the lite firmware, whose cards differ.
const TIERS = { full: [createFull, readFileSync(built('firmware_preview.wasm'))], lite: [createLite, readFileSync(built('firmware_preview_lite.wasm'))] };
const { profiles } = JSON.parse(readFileSync(built('renderer.json'), 'utf8'));

/** The profile a board is drawn with, or the one that stands for a density. */
const profile = (board, dpi) => profiles.find((made) => made.boards.includes(board)) ?? profiles.find((made) => made.dpi === dpi);
export const profileOf = (board, dpi) => profile(board, dpi)?.key;

export default async function createFirmware({ board } = {}) {
  const [createModule, wasmBinary] = TIERS[profile(board)?.tier ?? 'full'];
  const module = await createModule({ wasmBinary }), init = module._preview_init;
  module._preview_init = (width, height, dpi, columns, rows) => {
    const key = profileOf(board, dpi);
    if (!key) return 0;
    const pack = readFileSync(built(`fonts/${key}.bin`));
    const room = module.ccall('preview_fonts', 'number', ['string', 'number'], [key, pack.length]);
    if (!room) return 0;
    module.HEAPU8.set(pack, room);
    return init(width, height, dpi, columns, rows);
  };
  return module;
}
