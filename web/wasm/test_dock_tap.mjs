// A tap on the Dock as a hand makes it: beside the middle of an icon, on the strip between the shelf and the foot of the
// glass, and with a finger that rolls a few millimetres. Every one of them opens the page it is meant for.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection } from './test_protocol.mjs';

const hex = (number) => number.toString(16).padStart(16, '0');

async function screen([board, width, height, dpi, columns, rows], pages, standing) {
  const m = await createFirmware({ board });
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1, board);
  let ms = 1000;
  const step = (n) => { while (n-- > 0) { m._preview_time(ms += 16, 1789401840 + Math.floor(ms / 1000), 0); m._preview_render(); } };
  const touch = (points) => { for (const [x, y] of points) { m._preview_touch(Math.round(x), Math.round(y), 1); step(2); } m._preview_touch(...points.at(-1).map(Math.round), 0); step(40); };
  m.ccall('preview_settings', null, ['string'], [JSON.stringify({ name: 'Hall', firmware: '', online: true, values: { dock_standing: standing, page_buttons: true, swipe_pages: true } })]);
  const receive = connection(m, hex(4096), hex(1));
  receive({ op: 'begin', title: 'Hall', pages, tiles: 0, home: 0, keepalive: 60 });
  for (let p = 0; p < pages; ++p) receive({ op: 'page', p, id: hex(p + 1), title: `Page ${p + 1}`, home_control: false, excluded: false, items: [] });
  receive({ op: 'commit' });
  step(20);
  const up = () => { const from = height - 3, way = height * 0.3; touch(Array.from({ length: 7 }, (_, i) => [width / 2, from - way * i / 6])); step(40); };
  return { m, width, height, mm: dpi / 25.4, touch, up };
}

const LARGE = ['reterminald1001', 1280, 800, 187, 5, 5], SMALL = ['guition', 480, 480, 170, 2, 3];
// Three pages 120 px wide in the middle of a D1001; three over the whole of a 4-inch.
for (const [glass, standing, middles, inside] of [[LARGE, true, [480, 640, 800], 60], [SMALL, false, [90, 240, 390], 60]]) {
  const { m, width, height, mm, touch, up } = await screen(glass, 3, standing);
  const hands = {
    'on the icon': (x) => [[x, height - inside]],
    'beside its middle': (x) => [[x + 5 * mm, height - inside]],
    'under the shelf': (x) => [[x, height - 4]],
    'at the very edge': (x) => [[x - 4 * mm, height - 1]],
    'with a finger that rolls': (x) => [[x, height - inside], [x + 1.5 * mm, height - inside], [x + 3 * mm, height - inside - mm]],
    'rolling under the shelf': (x) => [[x, height - 6], [x - 2 * mm, height - 5], [x - 3.5 * mm, height - 5]],
  };
  for (const [how, points] of Object.entries(hands))
    for (const page of [1, 2, 0]) {
      if (!standing) up();
      touch(points(middles[page]));
      assert.equal(m._preview_page(), page, `${glass[0]}: a tap ${how} opens page ${page + 1}`);
    }
  // Beside the shelf no page is meant.
  if (standing) { touch([[width / 8, height - 4]]); assert.equal(m._preview_page(), 0, 'beside the shelf nothing opens'); }
}
console.log("a hand's taps on the Dock: ok");
