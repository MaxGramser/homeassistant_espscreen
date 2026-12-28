// A clock face on a tile stays on its card: outside the card's rounded corners stands the page, whatever the face fills
// (docs/CLOCK_FACES.md). The fan's field ran on to beyond the corners, and its tint stood on the page at the card's right
// corners on every screen, as a raster on a glass of e-paper (seen 2026-12-14). Every face of the tile, at three sizes,
// at ten to the hour, when a face that fills with the hour reaches three of the four corners.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const W = 480, H = 480;
const library = readFileSync(new URL('../../screen_manager/app/screen_saver.py', import.meta.url), 'utf8').match(/^LIBRARY_FACES = \(([^)]*)\)/m)[1].match(/\w+/g);
const FACES = [...new Set(['digital', 'analog', 'dial', 'flip', 'rim', 'round', 'corner', ...library])];
let looked = 0, asked = 0;
const next = () => (++asked).toString(16).padStart(16, '0');
for (const inks of [0, 4]) {
  const m = await createFirmware();
  m._preview_inks(inks);
  assert.equal(m._preview_init(W, H, 170, 3, 3), 1);
  let ms = 0;
  // 10:50 UTC.
  const tick = (span) => { for (let t = 0; t < span; t += 64) { ms += 64; m._preview_time(ms, 1789382400 - 1789382400 % 86400 + 10 * 3600 + 50 * 60, 0); m._preview_render(); } };
  for (const face of FACES) {
    const clock = (slot, size) => ({ entity: 'screen.clock', name: 'Clock', state: '', a: {}, slot, o: { display: face, size } });
    configure(connection(m, next(), next()), face, 1, [clock(0, 'wide'), clock(2, 'single'), clock(3, 'square')]);
    tick(640);
    const frame = new Uint32Array(m.HEAPU8.buffer, m._preview_frame(), W * H);
    const cards = JSON.parse(m.ccall('preview_cards', 'string', [], []));
    assert.equal(cards.length, 3, face);
    for (const { x, y, w, h, r } of cards) {
      if (r < 4) continue;
      const page = frame[(y + (h >> 1)) * W + x - 3];
      for (const [cx, cy, sx, sy] of [[x + r, y + r, -1, -1], [x + w - 1 - r, y + r, 1, -1], [x + r, y + h - 1 - r, -1, 1], [x + w - 1 - r, y + h - 1 - r, 1, 1]]) {
        for (let i = 0; i <= r; ++i) for (let j = 0; j <= r; ++j) {
          // Past the curve by two pixels: its own soft edge, and the button's and card's line, are the card's.
          if (Math.hypot(i, j) < r + 2) continue;
          const at = (cy + sy * j) * W + cx + sx * i;
          assert.equal(frame[at], page, `${face} ${w}x${h}${inks ? ' in ink' : ''}: ${(frame[at] >>> 0).toString(16)} on the page, ${i},${j} out of the middle of a corner of ${r}`);
        }
      }
      looked += 1;
    }
  }
}
assert.ok(looked > FACES.length * 4, `cards with rounded corners were looked at: ${looked}`);
console.log(`PASS every clock face stays within its card's rounded corners: ${FACES.length} faces, ${looked} cards, lit and in ink`);
