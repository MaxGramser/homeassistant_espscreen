// The Dock under every hand at once: pages, layouts, settings, taps, swipes and drags in any order, on a large glass, a
// square 4-inch and a narrow one. LVGL's checks are on in the preview (lv_conf.h), so a part asked for that is gone stops
// it here, as it stopped the editor's (a swipe up on a screen with no Dock that stands). A seed that fails says its steps:
//
//   node web/wasm/test_dock_walk.mjs [seed] [rounds]
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection } from './test_protocol.mjs';

const GLASSES = [['reterminald1001', 1280, 800, 187, 5, 5], ['guition', 480, 480, 170, 2, 3], ['jc4880p443', 480, 800, 217, 2, 6]];
const [only, rounds = 120] = process.argv.slice(2).map(Number);
const hex = (number) => number.toString(16).padStart(16, '0');

async function walk(seed) {
  let state = (seed * 2654435761) >>> 0;
  const random = () => (state = (Math.imul(state, 1664525) + 1013904223) >>> 0) / 4294967296;
  const upTo = (n) => Math.floor(random() * n), pick = (list) => list[upTo(list.length)];
  const [board, width, height, dpi, columns, rows] = GLASSES[seed % GLASSES.length];
  const m = await createFirmware({ board });
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1, board);
  const values = { dock_standing: seed % 2 === 0, page_buttons: true, swipe_pages: true, loop_pages: true };
  const tell = () => m.ccall('preview_settings', null, ['string'], [JSON.stringify({ name: 'Hall', firmware: '', online: true, values })]);
  let ms = 1000, revision = 1, pages = 1;
  const step = (n) => { while (n-- > 0) { m._preview_time(ms += pick([16, 20, 60, 100]), 1789401840 + Math.floor(ms / 1000), 0); m._preview_render(); } };
  const touch = (points) => { for (const [x, y] of points) { m._preview_touch(x, y, 1); step(1); } m._preview_touch(...points.at(-1), 0); };
  const line = ([x0, y0], [x1, y1]) => Array.from({ length: 7 }, (_, i) => [Math.round(x0 + (x1 - x0) * i / 6), Math.round(y0 + (y1 - y0) * i / 6)]);
  const acts = {
    layout() {
      pages = 1 + upTo(8);
      const tiles = [], receive = connection(m, hex(4096 + revision), hex(revision++));
      for (let p = 0; p < pages; ++p) for (let k = upTo(4); k-- > 0;) tiles.push({ entity: `light.lamp${tiles.length}`, name: 'Lamp', state: pick(['on', 'off']), a: { brightness: 90, supported_color_modes: ['brightness'], color_mode: 'brightness' }, slot: p * columns * rows + k });
      receive({ op: 'begin', title: pick(['Hall', '']), pages, tiles: tiles.length, home: 0, keepalive: 60 });
      for (let p = 0; p < pages; ++p) receive({ op: 'page', p, id: hex(p + 1), title: pick(['', 'Kitchen', 'A very long name of a page']), home_control: false, excluded: random() < 0.15, dock: random() > 0.2, items: [] });
      tiles.forEach((tile, i) => receive({ ...tile, i, op: 'tile', o: {} }));
      receive({ op: 'commit' });
    },
    page() { m._preview_show(upTo(pages)); },
    standing() { values.dock_standing = !values.dock_standing; tell(); },
    setting() { const key = pick(['page_buttons', 'swipe_pages', 'loop_pages']); values[key] = !values[key]; tell(); },
    dark() { m._preview_dark(upTo(2)); },
    still() { m._preview_still(upTo(2)); },
    tap() { touch([[upTo(width), random() < 0.6 ? height - 10 - upTo(90) : upTo(height)]]); },
    up() { const x = upTo(width); touch(line([x, height - 3], [x, height - 150 - upTo(150)])); },
    drag() { const y = random() < 0.5 ? height - 50 : upTo(height); touch(line([upTo(width), y], [upTo(width), y])); },
    cards() { m.ccall('preview_cards', 'string', [], []); },
    cancel() { m._preview_cancel(); },
  };
  const done = [];
  try {
    tell(); acts.layout(); step(3);
    for (let round = 0; round < rounds; ++round) { done.push(pick(Object.keys(acts))); acts[done.at(-1)](); step(upTo(6)); }
  } catch (stopped) {
    assert.fail(`seed ${seed} on ${board}, ${pages} pages, step ${done.length}: ${done.slice(-8).join(', ')}: ${stopped.message}`);
  }
}

for (const seed of only ? [only] : [1, 2, 3, 4, 5, 6]) await walk(seed);
console.log('the Dock under every hand: ok');
