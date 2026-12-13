// The - and + of a thermostat's tile fill the room beside the number (climate_tile::wide_key, docs/RESPONSIVE.md): a pill
// on both sides as wide as each other, its sign in the middle, a tap at its inner end counts, a held key keeps stepping,
// a swipe that starts on one turns the page and sets nothing, and neither key moves while the number changes.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const MINUS = '\u{f0374}', PLUS = '\u{f0415}';
const width = (o) => o.x2 - o.x1 + 1, height = (o) => o.y2 - o.y1 + 1;
async function screen(shape, size, attributes, pages = 2) {
  const m = await createModule({ wasmBinary });
  if (shape.inks) m._preview_inks(shape.inks);
  assert.equal(m._preview_init(shape.width, shape.height, shape.dpi, shape.columns, shape.rows), 1);
  let ms = 0;
  const tick = (n) => { for (; n--;) { ms += 64; m._preview_time(ms, 1789401840, 0); m._preview_render(); } };
  configure(connection(m), 'Home', pages, [{ entity: 'climate.living', name: 'Living', state: 'heat', slot: 0, o: { size, controls: 'setpoint_mode' },
    a: { hvac_modes: ['off', 'heat', 'cool'], supported_features: 385, current_temperature: 18, ...attributes } }]);
  tick(20);
  const parts = () => {
    const objects = JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.card === 0);
    const sign = (text) => objects.find((o) => o.text === text), key = (text) => objects.find((o) => o.id === sign(text).parent);
    return { minus: key(MINUS), plus: key(PLUS), signs: [sign(MINUS), sign(PLUS)], number: objects.filter((o) => /^-?\d+([.,]\d)?°$/.test(o.text ?? ''))
      .sort((a, b) => b.line_height - a.line_height)[0] };
  };
  const touch = (x, y, down) => m._preview_touch(Math.round(x), Math.round(y), down);
  const tap = (x, y) => { touch(x, y, 1); tick(2); touch(x, y, 0); tick(8); };
  return { m, tick, parts, touch, tap };
}
const UPRIGHT = { width: 480, height: 800, dpi: 217, columns: 1, rows: 5 };   // a 4.3-inch standing up
const HALVES = { temperature: 9.5, min_temp: 7, max_temp: 35, target_temp_step: 0.5 };

{
  const s = await screen(UPRIGHT, 'tall', HALVES), first = s.parts();
  const { minus, plus, signs } = first;
  assert.ok(width(minus) * 4 >= height(minus) * 5, 'there is room beside the number: the keys are pills');
  assert.equal(width(minus), width(plus), 'both as wide');
  [minus, plus].forEach((key, n) => assert.ok(Math.abs((key.x1 + key.x2) - (signs[n].x1 + signs[n].x2)) <= 2, 'the sign stands in the middle of its key'));
  // The inner end of each key, where there was bare card before.
  s.tap(plus.x1 + 6, (plus.y1 + plus.y2) / 2);
  assert.match(s.parts().number.text, /^10[.,]0°$/, 'a tap at the inner end of + is a step up');
  s.tap(minus.x2 - 6, (minus.y1 + minus.y2) / 2);
  assert.match(s.parts().number.text, /^9[.,]5°$/, 'and at the inner end of - a step down');
  // Held, it keeps stepping, past a number with a digit more: the keys stand still.
  s.touch(plus.x1 + 6, (plus.y1 + plus.y2) / 2, 1); s.tick(40); s.touch(plus.x1 + 6, (plus.y1 + plus.y2) / 2, 0); s.tick(4);
  const after = s.parts();
  assert.ok(parseFloat(after.number.text.replace(',', '.')) >= 11, `a held + keeps stepping (${after.number.text})`);
  for (const key of ['minus', 'plus']) for (const side of ['x1', 'x2', 'y1', 'y2']) assert.equal(after[key][side], first[key][side], 'a key stands still while the number changes');
  assert.ok(after.number.text_width <= width(after.number) && after.number.x1 > minus.x2 && after.number.x2 < plus.x1, 'the number has its room between them');
}
{
  // A swipe over the whole of the wide + turns the page and leaves the temperature alone.
  const s = await screen(UPRIGHT, 'tall', HALVES), { plus } = s.parts(), y = (plus.y1 + plus.y2) / 2;
  s.touch(plus.x2 - 4, y, 1); s.tick(1);
  for (let x = plus.x2 - 4; x > plus.x1 + 4; x -= 24) { s.touch(x, y, 1); s.tick(1); }
  s.touch(plus.x1 + 4, y, 0); s.tick(20);
  assert.equal(s.m._preview_page(), 1, 'the swipe turns the page');
  s.m._preview_show(0); s.tick(20);
  assert.match(s.parts().number.text, /^9[.,]5°$/, 'and sets nothing');
}
{
  // A column of a 4-inch has no room to spare: round, as before.
  const s = await screen({ width: 480, height: 480, dpi: 170, columns: 2, rows: 3 }, 'tall', HALVES), { minus, plus } = s.parts();
  assert.ok(width(minus) === height(minus) && width(plus) === height(plus), 'a narrow card keeps round keys');
}
console.log("PASS a thermostat's wide - and +: mirrored, the sign in the middle, tapped at the inner end, held, swiped over and still");
