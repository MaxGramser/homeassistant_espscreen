// The - and + of a thermostat's tile fill the room beside the number (climate_tile::wide_key, docs/RESPONSIVE.md): a pill
// on both sides as wide as each other, its sign in the middle, a tap at its inner end counts, a held key keeps stepping,
// a swipe that starts on one turns the page and sets nothing, and neither key moves while the number changes.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const MINUS = '\u{f0374}', PLUS = '\u{f0415}';
const width = (o) => o.x2 - o.x1 + 1, height = (o) => o.y2 - o.y1 + 1;
async function screen(shape, size, attributes, pages = 2) {
  const m = await createFirmware();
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
{
  // The same rule on a card of one row and for a number on a taller card (stepper_keys): three columns of a ten-inch have
  // room for pills, a 4-inch's two columns have not; a number's keys clear both its ends and stand still between them.
  const m = await createFirmware();
  m._preview_init(1280, 800, 149, 5, 5);
  let ms = 0;
  const tick = (n) => { for (; n--;) { ms += 64; m._preview_time(ms, 1789401840, 0); m._preview_render(); } };
  configure(connection(m), 'Home', 1, [
    { entity: 'climate.row', name: 'Row', state: 'heat', slot: 0, o: { size: '3x1', controls: 'setpoint' }, a: { hvac_modes: ['off', 'heat'], supported_features: 385, current_temperature: 18, ...HALVES } },
    { entity: 'number.low', name: 'Low', state: '99', slot: 5, o: { size: '3x2', controls: 'stepper' }, a: { min: 0, max: 100, step: 1, unit_of_measurement: '%' } },
    { entity: 'climate.narrow', name: 'Narrow', state: 'heat', slot: 3, o: { size: 'wide', controls: 'setpoint' }, a: { hvac_modes: ['off', 'heat'], supported_features: 385, current_temperature: 18, ...HALVES } }]);
  tick(20);
  const cardOf = (entity) => JSON.parse(m.ccall('preview_layout', 'string', [], [])).cards.findIndex((c) => c.entity === entity);
  const row = cardOf('climate.row'), low = cardOf('number.low');
  const keys = (card) => {
    const objects = JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.card === card);
    return [MINUS, PLUS].map((sign) => objects.find((o) => o.id === objects.find((s) => s.text === sign).parent));
  };
  for (const card of [row, low]) {
    const [minus, plus] = keys(card);
    assert.ok(width(minus) * 4 >= height(minus) * 5 && width(minus) === width(plus), `card ${card}: pills, as wide as each other`);
  }
  const before = keys(low), x = before[1].x1 + 5, y = (before[1].y1 + before[1].y2) / 2;
  m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(8);
  assert.ok(JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.some((o) => o.card === low && /^100 ?%$/.test(o.text ?? '')), 'a tap at the inner end of + is a step');
  assert.deepEqual(keys(low).map((k) => [k.x1, k.x2]), before.map((k) => [k.x1, k.x2]), 'and 100 % moves neither key');
  const [narrow] = keys(cardOf('climate.narrow'));
  assert.ok(width(narrow) < height(narrow) * 5 / 4 || width(narrow) * 4 >= height(narrow) * 5, 'round or clearly a pill');
}
{
  // A tap opens the thermostat's own card: its - and + reach from the ends of the mode keys under them to the number.
  const s = await screen(UPRIGHT, 'tall', { temperature: 19, min_temp: 16, max_temp: 30, target_temp_step: 1 }, 1);
  s.tap(240, 100);
  const objects = () => JSON.parse(s.m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.card === -1);
  const key = (sign) => objects().find((o) => o.id === objects().findLast((g) => g.text === sign).parent);
  const minus = key(MINUS), plus = key(PLUS), number = () => objects().findLast((o) => /^\d+°$/.test(o.text ?? ''));
  assert.ok(width(minus) * 4 >= height(minus) * 5 && width(minus) === width(plus), 'the card has pills, as wide as each other');
  s.tap(plus.x2 - 6, (plus.y1 + plus.y2) / 2);
  assert.match(number().text, /^20°$/, 'a tap at the outer end of + is a step up');
  s.tap(minus.x1 + 6, (minus.y1 + minus.y2) / 2);
  assert.match(number().text, /^19°$/, 'and at the outer end of - a step down');
  assert.equal(key(PLUS).x1, plus.x1, 'the keys stand still');
}
{
  // Off is the first key of the mode bar: a tap sets the mode off, as on Home Assistant's own card, and lights it.
  const s = await screen(UPRIGHT, 'tall', { ...HALVES, hvac_modes: ['off', 'heat', 'cool'] }, 1);
  const POWER = '\u{f0425}', FIRE = '\u{f0238}';
  const segment = (icon) => {
    const objects = JSON.parse(s.m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.card === 0);
    return objects.find((o) => o.id === objects.find((g) => g.text === icon)?.parent);
  };
  const off = segment(POWER), heat = segment(FIRE);
  assert.ok(off && heat && off.x2 <= heat.x1 + 1, 'off stands before the modes');
  while (s.m.ccall('preview_next_action', 'string', [], []));
  s.tap((off.x1 + off.x2) / 2, (off.y1 + off.y2) / 2);
  const sent = [];
  for (let a; (a = s.m.ccall('preview_next_action', 'string', [], []));) sent.push(JSON.parse(a));
  const call = sent.find((a) => a.service.startsWith('climate.'));
  assert.equal(call?.service, 'climate.set_hvac_mode', JSON.stringify(sent));
  assert.equal(call.data.hvac_mode, 'off', 'a tap on it turns the thermostat off');
}
console.log("PASS a thermostat's wide - and +: mirrored, the sign in the middle, tapped at the inner end, held, swiped over and still; off on its mode bar");
