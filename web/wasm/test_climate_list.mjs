// A thermostat's row with more choices than its six segments hold (tile_controls::ClimateRow::listed): an air
// conditioner with nine fan speeds showed 1 to 6 and nothing lit while it ran on 7. Its fan row is now one key, "Fan
// mode" and the speed it is on; a tap opens every speed as a list in the select card's rows under a bar named Fan
// mode, a speed sends climate.set_fan_mode and brings the card back with it, and Back from the list returns to the card.
// Its swing row of four stays segments. On the smallest glass, the Guition, the Tab5 and the 10.1 inch.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const BACK = 0xf004d, PREVIOUS = 0xf0141, NEXT = 0xf0142;
const SHAPES = [
  { key: 'cyd', width: 320, height: 240, dpi: 143, columns: 3, rows: 2 },
  { key: 'guition', width: 480, height: 480, dpi: 170, columns: 2, rows: 3 },
  { key: 'tab5', width: 1280, height: 720, dpi: 294, columns: 3, rows: 3 },
  { key: 'jc8012p4a1', width: 1280, height: 800, dpi: 149, columns: 5, rows: 5 },
];
const SPEEDS = ['1', '2', '3', '4', '5', '6', '7', '8', '9'];
// 425: a temperature, the fan, the swing, off and on.
const split = { entity: 'climate.split', name: 'Split unit', state: 'cool', slot: 0, o: {},
  a: { supported_features: 425, hvac_modes: ['off', 'cool', 'heat', 'dry', 'fan_only'], fan_modes: SPEEDS, fan_mode: '7',
       swing_modes: ['off', 'vertical', 'horizontal', 'both'], swing_mode: 'off', temperature: 21, current_temperature: 23,
       min_temp: 16, max_temp: 30, target_temp_step: 0.5, hvac_action: 'cooling' } };

for (const shape of SHAPES) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(shape.width, shape.height, shape.dpi, shape.columns, shape.rows), 1);
  configure(connection(m), 'Room', 1, [split]);
  let ms = 0;
  const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const press = (o) => { tick(10); const x = (o.x1 + o.x2) / 2, y = (o.y1 + o.y2) / 2; m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(6); };
  const action = () => { const a = m.ccall('preview_next_action', 'string', [], []); return a ? JSON.parse(a) : null; };
  const actions = () => { const out = []; for (let a = action(); a; a = action()) out.push(a); return out; };
  // The card over the page: its words, and the key a word or an icon stands in.
  const over = () => {
    const l = layout(), labels = l.objects.filter((o) => o.card < 0 && o.type === 'label' && o.text);
    const keyOf = (label) => { for (let o = label; o; o = l.objects.find((p) => p.id === o.parent)) if (o.clickable) return o; return undefined; };
    return { words: labels.filter((o) => !o.icon).map((o) => o.text),
      key: (t) => { const label = labels.find((o) => (o.icon ? o.text.codePointAt(0) === t : o.text === t)); return label && keyOf(label); } };
  };
  tick();
  const l = layout();
  press(l.objects.find((o) => o.id === l.cards[0].object));
  let card = over();
  assert.ok(card.key(BACK), `${shape.key}: the card is open`);
  assert.ok(card.words.includes('Fan mode') && card.words.includes('7'), `${shape.key}: the fan row's key says Fan mode and 7 (${card.words.join(' | ')})`);
  assert.ok(!card.words.includes('3') && !card.words.includes('9'), `${shape.key}: no segments of speeds on the card (${card.words.join(' | ')})`);
  assert.ok(card.words.includes('Vertical'), `${shape.key}: the swing row's four segments stay (${card.words.join(' | ')})`);

  // The key opens the list: every speed, the one it is on among them, under a bar that names the row.
  press(card.key('Fan mode'));
  let list = over();
  assert.ok(list.words.includes('Fan mode') && !list.words.includes('Split unit'), `${shape.key}: the bar names the row (${list.words.join(' | ')})`);
  assert.ok(!list.words.includes('Vertical'), `${shape.key}: the list, not the card (${list.words.join(' | ')})`);
  assert.ok(list.words.includes('7'), `${shape.key}: the list opens where 7 is (${list.words.join(' | ')})`);
  const seen = new Set(list.words.filter((w) => SPEEDS.includes(w)));
  // Through the pages one way until a press shows the same page again (the pager keeps its arrows at its ends).
  const look = (key) => {
    for (let n = 0; n < 10 && list.key(key); n++) {
      const before = list.words.join('|');
      press(list.key(key)); list = over();
      list.words.filter((w) => SPEEDS.includes(w)).forEach((w) => seen.add(w));
      if (list.words.join('|') === before) break;
    }
  };
  look(PREVIOUS); look(NEXT);
  assert.deepEqual([...seen].sort(), SPEEDS, `${shape.key}: all nine speeds in the list`);
  actions();
  press(list.key('9'));
  const sent = actions();
  assert.equal(sent.length, 1, `${shape.key}: one tap, one action (${JSON.stringify(sent)})`);
  assert.equal(sent[0].service, 'climate.set_fan_mode');
  assert.deepEqual(sent[0].data, { entity_id: 'climate.split', fan_mode: '9' });
  card = over();
  assert.ok(card.words.includes('Vertical') && card.words.includes('9'), `${shape.key}: back on the card with 9 on the key (${card.words.join(' | ')})`);

  // Back from the list returns to the card, which stays open.
  press(card.key('Fan mode'));
  assert.ok(!over().words.includes('Vertical'), `${shape.key}: the list opened again`);
  press(over().key(BACK));
  card = over();
  assert.ok(card.key(BACK) && card.words.includes('Vertical') && card.words.includes('Fan mode'), `${shape.key}: Back returns to the card (${card.words.join(' | ')})`);
  assert.equal(actions().length, 0, `${shape.key}: Back sends nothing`);
  console.log(`  ${shape.key}: key, list of nine, a choice and Back`);
}
console.log(`PASS climate list: a fan of nine speeds on ${SHAPES.map((s) => s.key).join(', ')}`);
