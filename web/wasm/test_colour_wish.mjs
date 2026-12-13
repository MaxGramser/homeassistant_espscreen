// A lit RGB/CT light has one colour Wish, with a full HS pair or a Kelvin value. Real renderer/transport.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const m = await createModule({ wasmBinary });
assert.equal(m._preview_init(480, 480, 170, 3, 4), 1);
const receive = connection(m);
const lamp = { entity: 'light.desk', name: 'Desk', state: 'on', slot: 0, o: {},
  a: { brightness: 128, color_mode: 'hs', hs_color: [210, 40], color_temp_kelvin: 3200,
    min_color_temp_kelvin: 2200, max_color_temp_kelvin: 5000, supported_color_modes: ['hs', 'color_temp'] } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const words = () => objects().filter(o => o.type === 'label').map(o => o.text);
const sliders = () => objects().filter(o => o.type === 'slider').sort((a, b) => a.x1 - b.x1);
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const state = (attrs = {}, on = 'on') => { receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: on, a: { ...lamp.a, ...attrs } }); tick(); };
const reply = (a, ok) => {
  assert.ok(a.call_id > 0);
  m.ccall('preview_action_response', null, ['number', 'number', 'string'], [a.call_id, +ok, ok ? '' : 'Device unavailable']); tick();
};
const select = word => {
  const key = objects().find(o => o.type === 'label' && o.text === word);
  assert.ok(key, word);
  const x = Math.round((key.x1 + key.x2) / 2), y = Math.round((key.y1 + key.y2) / 2);
  m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick();
  assert.deepEqual(actions(), [], 'selecting a view does not send an action');
};
const drag = (row, part) => {
  tick(20);
  const s = sliders()[row];
  assert.ok(s && s.x2 > s.x1 && s.y2 > s.y1);
  const x = Math.floor((s.x1 + s.x2) / 2), start = Math.floor((s.y1 + s.y2) / 2), end = Math.round(s.y2 - part * (s.y2 - s.y1));
  m._preview_touch(x, start, 1); tick(2);
  for (let step = 1; step <= 8; ++step) { m._preview_touch(x, Math.round(start + (end - start) * step / 8), 1); tick(2); }
  assert.deepEqual(actions(), [], 'no call during drag');
  m._preview_touch(x, end, 0); tick();
  return actions();
};
const one = sent => { assert.equal(sent.length, 1); assert.equal(sent[0].service, 'light.turn_on'); assert.equal(sent[0].data.entity_id, lamp.entity); return sent[0]; };
const pair = a => JSON.parse(a.templates.hs_color);

tick(10);
assert.equal(m._preview_card(0), 2); tick();
assert.equal(sliders().length, 3);
// An explicit HS mode wins even if a stale Kelvin attribute is also present. The old hue picker preserves 40 %.
const first = one(drag(0, .28));
const [h, s] = pair(first);
assert.notEqual(h, 210); assert.equal(s, 40);
assert.ok(words().includes(`${h}°`));
select('White');
assert.deepEqual(drag(0, .8), [], 'Kelvin shares the same slot and waits for the HS call');
// A state still showing the original pair keeps the newest wish in front.
state(); assert.deepEqual(actions(), []);
// Reporting the sent pair releases the queued Kelvin value, even before its call answer arrives.
state({ hs_color: [h, s] });
const white = one(actions());
const k = +white.data.color_temp_kelvin;
assert.ok(k >= 2200 && k <= 5000 && k !== 3200);
assert.ok(words().includes(`${k} K`));
reply(first, false);  // older call has already been settled by the report
assert.ok(words().includes(`${k} K`)); assert.deepEqual(actions(), []);
reply(white, false);
select('Color');
assert.ok(words().includes(`${h}°`), 'refusal restores HS, not just Kelvin');
assert.deepEqual(actions(), []);
// A further hue change uses the restored saturation.
const second = one(drag(0, .65)); assert.equal(pair(second)[1], 40);
state({ hs_color: pair(second) }); assert.deepEqual(actions(), []);
// HA can report a real zero-saturation HS pair. This is not a switch to CT.
state({ hs_color: [80, 0] }); assert.deepEqual(actions(), []);
const zero = one(drag(0, .4)); assert.equal(pair(zero)[1], 0);
state({ hs_color: pair(zero) });
// HA can also report a white shade with its HS equivalent. The first deliberate hue change uses 100 % as before.
state({ color_mode: 'color_temp', hs_color: [30, 25], color_temp_kelvin: 3500 });
const fromWhite = one(drag(0, .7)); assert.equal(pair(fromWhite)[1], 100);
reply(fromWhite, false); select('White'); assert.ok(words().includes('3500 K'));
// A Kelvin wish and then another hue request also share the same slot in the other direction.
const ct = one(drag(0, .2));
select('Color');
assert.deepEqual(drag(0, .6), []);
// A capability change must discard the queued RGB request rather than send it after the old call answers.
state({ color_mode: 'color_temp', supported_color_modes: ['color_temp'], color_temp_kelvin: +ct.data.color_temp_kelvin });
reply(ct, true); assert.deepEqual(actions(), []);
assert.equal(sliders().length, 2);
console.log('PASS shared colour wish: active mode, saturation preserved including zero, HS/Kelvin queue, refusal and capability change');
