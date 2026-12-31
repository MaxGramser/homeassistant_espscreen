// A tap on what stands in a page's side column opens its own full card (components/smart_display/spot_view.cpp): the
// column only shows words, so everything more is behind that tap. A to-do list did nothing there until 2026-12-29: the
// tap that opens it lived in the drawing of its card, which the column does not use.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const width = 1280, height = 800, NOW = 1789401840;
const tiles = {
  'a to-do list': { entity: 'todo.shopping', name: 'Shopping', state: '2', a: {},
    x: { todo: { v: 1, f: 31, n: 2, d: 0, i: [[1, 0, 'Milk'], [2, 0, 'Bread']] } } },
  'a calendar': { entity: 'calendar.home', name: 'Home', state: 'off', a: {} },
  'the weather': { entity: 'weather.home', name: 'Weather', state: 'sunny', a: { temperature: 20, temperature_unit: '°C' } },
  'a sensor': { entity: 'sensor.outside', name: 'Outside', state: '12', a: { unit_of_measurement: '°C' } },
};
const WIDGETS = 8, CARD = 0;  // a section's option bits; an ordinary cell has no section

for (const [what, tile] of Object.entries(tiles)) for (const kind of [WIDGETS, CARD]) {
  const m = await createFirmware();
  m._preview_still(1);
  assert.equal(m._preview_init(width, height, 170, 4, 4), 1);
  let ms = 0;
  const run = (time) => { for (const end = ms + time; ms < end;) { ms += 16; m._preview_time(ms, NOW, 7200); m._preview_render(); } };
  configure(connection(m), 'Column', 1, [{ ...tile, slot: 0, o: { size: '1x3' } }],
    kind ? [[0, 0, 1, 4, '', '', '', kind]] : undefined);
  run(1500);
  const frame = () => { const p = m._preview_frame(); return Buffer.from(m.HEAPU8.slice(p, p + width * height * 4)); };
  const before = frame(), x = 150, y = 300;
  m._preview_touch(x, y, 1); run(100); m._preview_touch(x, y, 0); run(1500);
  const after = frame();
  let changed = 0;
  for (let i = 0; i < after.length; i += 4) if (!after.subarray(i, i + 3).equals(before.subarray(i, i + 3))) changed++;
  const part = changed / (width * height);
  console.log(`${what} ${kind ? 'in the column' : 'as a card'}: ${Math.round(part * 100)} % of the glass changed`);
  assert.ok(part > 0.2, `a tap on ${what} ${kind ? 'in the side column' : 'on its card'} opens it`);
}
console.log('PASS a tap on what stands in the side column opens its card');
