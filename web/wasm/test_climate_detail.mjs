// The climate card's state line ("Heat · Now 65° · 48%") stands clear of the setpoint card under it. The layout
// reserves the line's height (climate_card::Metrics::status_h); until dev it was a fixed 25 px while the line is
// written in the card's text font, taller on the larger glass, so a thermostat with many modes and a fan row ran its
// state line into the card once the gaps had given way. On the smallest glass, the Guition, the dense P4 and Tab5,
// and the largest glass.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const SHAPES = [
  { key: 'cyd', width: 320, height: 240, dpi: 143, columns: 3, rows: 2 },
  { key: 'guition', width: 480, height: 480, dpi: 170, columns: 2, rows: 3 },
  // The dense glass where the line ran into the card: the Waveshare P4 and the Tab5.
  { key: 'wavesharep4', width: 720, height: 720, dpi: 255, columns: 2, rows: 3 },
  { key: 'tab5', width: 1280, height: 720, dpi: 294, columns: 3, rows: 3 },
  { key: 'jc8012p4a1', width: 1280, height: 800, dpi: 149, columns: 5, rows: 5 },
];
// A heat pump with every mode and a fan row: the card that has to give up the most room.
const heatPump = { entity: 'climate.heat_pump', name: 'Heat pump', state: 'heat', slot: 0, o: {}, unit: '°F',
  a: { supported_features: 9, hvac_modes: ['off', 'heat_cool', 'cool', 'heat', 'fan_only', 'dry'],
       fan_modes: ['auto', 'low', 'medium', 'high'], fan_mode: 'low', temperature: 70, current_temperature: 65,
       current_humidity: 48, min_temp: 45, max_temp: 95, target_temp_step: 1, hvac_action: 'heating' } };

for (const shape of SHAPES) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(shape.width, shape.height, shape.dpi, shape.columns, shape.rows), 1);
  const receive = connection(m);
  configure(receive, 'Room', 1, [heatPump]);
  let ms = 0;
  const tick = (n = 4) => { for (let i = 0; i < n; i++) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
  const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
  tick(10);
  const tile = JSON.parse(m.ccall('preview_diagnostics', 'string', [], [])).tiles[0];
  m._preview_touch(tile.x + tile.width / 2, tile.y + tile.height / 2, 1); tick(2);
  m._preview_touch(tile.x + tile.width / 2, tile.y + tile.height / 2, 0); tick(6);

  const all = objects();
  const labels = all.filter((o) => o.type === 'label');
  // The card's own labels: the page stays under the card, and the tile's own line there says "Now" too since it rolls
  // and keeps all its words. A tile's labels belong to its card on the page (`card` 0 and up), the open card's to none.
  const status = labels.findLast((o) => o.card === -1 && /Now/.test(o.text ?? ''));
  if (!status) {  // glass with no room for the line puts the state under the number instead
    assert.ok(labels.some((o) => /Heat/.test(o.text ?? '')), `${shape.key}: the state somewhere (${labels.map((o) => o.text).join(' | ')})`);
    console.log(`  ${shape.key}: the state under the number`);
    continue;
  }
  const number = labels.findLast((o) => o.text === '70°');
  assert.ok(number, `${shape.key}: the setpoint drawn`);
  // The setpoint stands on the glass's ground (no card since 2026-12): the number and its - and +, the keys that hold
  // the minus and plus glyphs. Its top is the highest of them.
  const keyOf = (cp) => { const g = labels.find((o) => o.card === -1 && o.icon && o.text?.codePointAt(0) === cp); return g && all.find((o) => o.id === g.parent); };
  const minus = keyOf(0xf0374), plus = keyOf(0xf0415);
  assert.ok(minus && plus, `${shape.key}: the - and + drawn`);
  const card = { y1: Math.min(number.y1, minus.y1, plus.y1) };
  const air = card.y1 - status.y2;
  console.log(`  ${shape.key}: state line ${status.y1}-${status.y2}, setpoint from ${card.y1}, air ${air}`);
  assert.ok(air >= 1, `${shape.key}: the state line (to ${status.y2}) runs into the setpoint (from ${card.y1})`);
  // The - and + beside the number, the same distance on either side, and a mode key's size.
  const glyphs = number.text_width ?? number.x2 - number.x1, left = (number.x1 + number.x2) / 2 - glyphs / 2;
  assert.ok(minus.x2 <= left && Math.abs((left - minus.x2) - (plus.x1 - (left + glyphs))) <= 2, `${shape.key}: the keys beside the number`);
}
console.log(`PASS climate detail: the state line clear of the setpoint on ${SHAPES.map((s) => s.key).join(', ')}`);

// A range with a fan row on the CYD: one page would give the number the small digits, so the fan row has a page of its
// own (climate_card::paged_layout). Page 1: the number at its size and the modes, page 2: the fan row; the pager turns
// them, and the Guition keeps one page.
const range = { entity: 'climate.living', name: 'Living room', state: 'heat_cool', slot: 0, o: {},
  a: { supported_features: 394, hvac_modes: ['off', 'heat_cool', 'cool', 'heat'], fan_modes: ['auto', 'low', 'high'], fan_mode: 'auto',
       target_temp_low: 19, target_temp_high: 24, current_temperature: 21.5, min_temp: 7, max_temp: 35, target_temp_step: 0.5, hvac_action: 'idle' } };
for (const shape of [SHAPES[0], SHAPES[1]]) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(shape.width, shape.height, shape.dpi, shape.columns, shape.rows), 1);
  configure(connection(m), 'Room', 1, [range]);
  let ms = 0;
  const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const press = (o) => { tick(10); const x = (o.x1 + o.x2) / 2, y = (o.y1 + o.y2) / 2; m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(6); };
  const over = () => {
    const l = layout(), labels = l.objects.filter((o) => o.card < 0 && o.type === 'label' && o.text);
    const keyOf = (label) => { for (let o = label; o; o = l.objects.find((p) => p.id === o.parent)) if (o.clickable) return o; return undefined; };
    return { labels, words: labels.filter((o) => !o.icon).map((o) => o.text),
      key: (cp) => { const g = labels.find((o) => o.icon && o.text.codePointAt(0) === cp); return g && keyOf(g); } };
  };
  tick();
  const l = layout(); press(l.objects.find((o) => o.id === l.cards[0].object));
  let card = over();
  const number = card.labels.find((o) => o.text === '19.0°');
  assert.ok(number, `${shape.key} range: the number drawn (${card.words.join(' | ')})`);
  if (shape.key === 'cyd') {
    assert.ok(number.y2 - number.y1 >= 40, `${shape.key} range: the number at its size (${number.y2 - number.y1} px)`);
    assert.ok(!card.words.includes('Auto') && card.key(0xf0142), `${shape.key} range: the fan row on a page of its own (${card.words.join(' | ')})`);
    press(card.key(0xf0142));
    card = over();
    assert.ok(card.words.includes('Auto') && !card.words.includes('19.0°'), `${shape.key} range: page 2 has the fan row (${card.words.join(' | ')})`);
    press(card.key(0xf0141));
    assert.ok(over().words.includes('19.0°'), `${shape.key} range: back on page 1`);
  } else {
    assert.ok(card.words.includes('Auto'), `${shape.key} range: one page (${card.words.join(' | ')})`);
  }
  console.log(`  ${shape.key}: a range with a fan row, ${shape.key === 'cyd' ? 'two pages' : 'one page'}`);
}
console.log('PASS climate detail: a range on the CYD keeps its number on a page of its own');
