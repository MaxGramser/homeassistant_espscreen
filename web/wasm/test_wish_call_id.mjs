// A watched action reply belongs to its call ID, not all wishes of the light. The real LVGL/ESPHome preview.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const m = await createModule({ wasmBinary });
assert.equal(m._preview_init(480, 480, 170, 3, 4), 1);
const receive = connection(m);
const lamp = { entity: 'light.white', name: 'White light', state: 'on', slot: 0, o: {},
  a: { brightness: 128, color_mode: 'color_temp', supported_color_modes: ['color_temp'],
       color_temp_kelvin: 3400, min_color_temp_kelvin: 2200, max_color_temp_kelvin: 5000 } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const words = () => objects().filter(o => o.type === 'label').map(o => o.text);
const sliders = () => objects().filter(o => o.type === 'slider').sort((a, b) => a.x1 - b.x1);
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const state = (attrs = {}, on = 'on') => { receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: on, a: { ...lamp.a, ...attrs } }); tick(); };
const reply = (a, ok) => {
  assert.ok(a.call_id > 0, 'watched action');
  m.ccall('preview_action_response', null, ['number', 'number', 'string'], [a.call_id, +ok, ok ? '' : 'Device unavailable']);
  tick();
};
const centreX = s => Math.floor((s.x1 + s.x2) / 2);
const drag = (s, part) => {
  tick(20);
  const x = centreX(s), start = Math.floor((s.y1 + s.y2) / 2), end = Math.round(s.y1 + part * (s.y2 - s.y1));
  m._preview_touch(x, start, 1); tick(2);
  for (let step = 1; step <= 8; ++step) { m._preview_touch(x, Math.round(start + (end - start) * step / 8), 1); tick(2); }
  assert.deepEqual(actions(), [], 'no HA call during a drag');
  m._preview_touch(x, end, 0); tick();
  const sent = actions();
  assert.equal(sent.length, 1, 'one HA call on release');
  assert.equal(sent[0].service, 'light.turn_on');
  assert.equal(sent[0].data.entity_id, lamp.entity);
  return sent[0];
};

tick(10);
assert.equal(m._preview_card(0), 2);
tick();
const [ct, level] = sliders();
assert.ok(ct && level && words().includes('3400 K'));
// A real state can settle a wish before its action response arrives.
const first = drag(ct, 0);
assert.equal(+first.data.color_temp_kelvin, 5000);
state({ color_temp_kelvin: 5000 });
const second = drag(ct, 1);
assert.equal(+second.data.color_temp_kelvin, 2200);
assert.ok(second.call_id !== first.call_id);
assert.ok(words().includes('2200 K'));
reply(first, false);  // late refusal of the already settled call
assert.ok(words().includes('2200 K'), 'a late refusal cannot revert a newer wish');
assert.deepEqual(actions(), []);
// An ordinary brightness action targets the same light but is not the Kelvin wish's answer.
const bright = drag(level, .2);
assert.ok(+bright.data.brightness > 128);
reply(bright, true);
tick(70); // > TAP_HOLD (2 s), still before the Kelvin call's timeout
assert.ok(words().includes('2200 K'), 'the brightness reply must not start the Kelvin hold timeout');
assert.deepEqual(actions(), []);
reply(second, false);
assert.ok(words().includes('5000 K'), 'the matching refusal restores the last reported Kelvin value');
assert.deepEqual(actions(), []);
console.log('PASS wish call IDs: late refusal ignored, brightness reply isolated, matching refusal restores Kelvin');
