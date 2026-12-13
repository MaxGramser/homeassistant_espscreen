// The white-only light's two standing controls on the square glass: the real LVGL renderer and its actions.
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
const acknowledge = a => { if (a.call_id) m._preview_action_response(a.call_id, 1, 0); };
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
const standing = () => {
  const [ct, level, ...rest] = sliders();
  assert.ok(ct && level && rest.length === 0, 'exactly two sliders');
  assert.ok(ct.x2 < level.x1 && ct.y1 === level.y1 && ct.y2 === level.y2, 'Kelvin left, brightness right');
  for (const s of [ct, level]) {
    const w = s.x2 - s.x1 + 1, h = s.y2 - s.y1 + 1;
    assert.ok(w >= 48 && h >= 96 && h > w, 'two standing tracks with finger-sized touch areas');
    assert.ok(s.x1 >= 0 && s.y1 >= 0 && s.x2 < 480 && s.y2 < 480, 'both on the glass');
  }
  return [ct, level];
};
let [ct, level] = standing();
assert.ok(words().includes('3400 K') && words().includes('50%'));
assert.deepEqual(actions(), []);
// The colour track is visible at both ends, with the blue component greater at the cool top.
const blue = (x, y) => m.HEAPU8[m._preview_frame() + (y * 480 + x) * 4 + 2];
const span = ct.y2 - ct.y1;
assert.ok(blue(centreX(ct), Math.round(ct.y1 + span * .15)) > blue(centreX(ct), Math.round(ct.y1 + span * .85)), 'cool top, warm bottom');

let sent = drag(ct, 0);
assert.equal(+sent.data.color_temp_kelvin, 5000, 'top is the lamp maximum');
assert.equal(sent.data.brightness, undefined, 'Kelvin does not also send brightness');
assert.ok(words().includes('5000 K'), 'new value shown before acknowledgement');
acknowledge(sent); state({ color_temp_kelvin: 5000 });
assert.deepEqual(actions(), []);
sent = drag(ct, 1);
assert.equal(+sent.data.color_temp_kelvin, 2200, 'bottom is the lamp minimum');
acknowledge(sent); state({ color_temp_kelvin: 2200 });
assert.deepEqual(actions(), []);
sent = drag(ct, .25);
const middle = +sent.data.color_temp_kelvin;
assert.ok(middle > 3600 && middle < 5000, 'intermediate position on the cool half');
acknowledge(sent); state({ color_temp_kelvin: middle });
assert.deepEqual(actions(), []);

state({ color_temp_kelvin: 4100, brightness: 77 });
assert.ok(words().includes('4100 K') && words().includes('30%'), 'external state repaints both controls');
assert.deepEqual(actions(), [], 'painting sends nothing');
sent = drag(level, .2);
assert.ok(+sent.data.brightness > 128 && +sent.data.brightness <= 255);
assert.equal(sent.data.color_temp_kelvin, undefined, 'brightness does not send Kelvin');
acknowledge(sent); state({ brightness: +sent.data.brightness, color_temp_kelvin: 4100 });
assert.deepEqual(actions(), []);

// Invalid limits disable only the CT control; no speculative setpoint may be sent.
state({ min_color_temp_kelvin: 0, max_color_temp_kelvin: 0 });
assert.ok(words().includes('Waiting...'));
m._preview_touch(centreX(ct), ct.y1 + Math.round(span * .3), 1); tick(4);
m._preview_touch(centreX(ct), ct.y1 + Math.round(span * .3), 0); tick(4);
assert.deepEqual(actions(), [], 'no Kelvin call without valid limits');
state({ min_color_temp_kelvin: 2700, max_color_temp_kelvin: 4000, color_temp_kelvin: 3500 });
assert.ok(words().includes('3500 K'));
[ct] = standing();
sent = drag(ct, 0);
assert.equal(+sent.data.color_temp_kelvin, 4000, 'new limits used');
acknowledge(sent); state({ min_color_temp_kelvin: 2700, max_color_temp_kelvin: 4000, color_temp_kelvin: 4000 });
assert.deepEqual(actions(), []);
m._preview_dark(1); tick(); standing();
m._preview_dark(0); tick(); standing();
// A capability change rebuilds the card, not the action path. Combined RGB/CT opens the reported HS view.
state({ supported_color_modes: ['color_temp', 'hs'], color_mode: 'hs', hs_color: [180, 90] });
assert.ok(words().includes('Color'));
assert.equal(sliders().length, 3);
assert.ok(words().includes('White') && words().includes('Saturation'));
assert.ok(sliders().every(s => s.x2 - s.x1 < s.y2 - s.y1), 'combined HS view has vertical controls');
assert.deepEqual(actions(), []);
console.log('PASS standing white: Guition 3x4, geometry, gradient, Kelvin limits and release, brightness, state, invalid bounds and capability change');
