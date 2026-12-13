// A pure RGB light's standing hue, saturation and brightness controls, using the real renderer and shared wish.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const m = await createModule({ wasmBinary });
assert.equal(m._preview_init(480, 480, 170, 3, 4), 1);
const receive = connection(m);
const lamp = { entity: 'light.rgb', name: 'RGB light', state: 'on', slot: 0, o: {},
  a: { brightness: 128, color_mode: 'hs', hs_color: [210, 40], supported_color_modes: ['hs'] } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const words = () => objects().filter(o => o.type === 'label').map(o => o.text);
const sliders = () => objects().filter(o => o.type === 'slider').sort((a, b) => a.x1 - b.x1);
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const state = (attrs = {}, on = 'on') => { Object.assign(lamp.a, attrs); receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: on, a: lamp.a }); tick(); };
const reply = (a, ok = true) => { assert.ok(a.call_id > 0); m.ccall('preview_action_response', null, ['number', 'number', 'string'], [a.call_id, +ok, ok ? '' : 'Device unavailable']); tick(); };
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
const pair = a => JSON.parse(a.templates.hs_color);
const standing = () => {
  const ss = sliders(); assert.equal(ss.length, 3, 'exactly three sliders');
  const [hue, sat, level] = ss;
  assert.ok(hue.x2 < sat.x1 && sat.x2 < level.x1, 'hue, saturation, brightness left to right');
  for (const s of ss) {
    const w = s.x2 - s.x1 + 1, h = s.y2 - s.y1 + 1;
    assert.ok(w >= 48 && h >= 96 && h > w, 'finger-sized vertical tracks');
    assert.ok(s.y1 === hue.y1 && s.y2 === hue.y2 && s.x1 >= 0 && s.y1 >= 0 && s.x2 < 480 && s.y2 < 480);
  }
  return ss;
};
tick(10); assert.equal(m._preview_card(0), 2); tick();
let [hue, sat] = standing();
for (const word of ['Hue', 'Saturation', 'Brightness', '210°', '40%', '50%']) assert.ok(words().includes(word), word);
assert.deepEqual(actions(), []);
// The hue capsule has two red ends, not square gradient corners, with no change to its native slider.
const huePixel = (x, y) => {
  const p = m._preview_frame() + (y * 480 + x) * 4;
  return Array.from(m.HEAPU8.subarray(p, p + 3));
};
for (const y of [hue.y1 + 2, hue.y2 - 2]) {
  const [red, green, blue] = huePixel(centreX(hue), y);
  assert.ok(red > 220 && green < 50 && blue < 50, 'red hue endpoint');
}
for (const y of [hue.y1, hue.y2]) {
  assert.deepEqual(huePixel(hue.x1, y), huePixel(hue.x1 - 2, y), 'rounded hue corner shows the card');
}
// Sample the saturation spectrum above its marker. It follows the active hue even if saturation is zero.
const pixel = (s, part) => {
  const p = m._preview_frame() + (Math.round(s.y1 + part * (s.y2 - s.y1)) * 480 + centreX(s)) * 4;
  return Array.from(m.HEAPU8.subarray(p, p + 3));
};
let [r, g, b] = pixel(sat, .15); assert.ok(b > r && b > g, 'blue saturation track');
let a = drag(sat, 1); assert.deepEqual(pair(a), [210, 0]); assert.ok(words().includes('0%'));
assert.equal(standing().at(-1).fill, 0xffffff, 'optimistic zero saturation is neutral white');
reply(a); state({ hs_color: [210, 0] }); assert.deepEqual(actions(), []);
assert.equal(standing().at(-1).fill, 0xffffff, 'confirmed zero saturation stays white');
assert.notEqual(standing().at(-1).bg, 0xffffff, 'light look keeps a visible track');
m._preview_dark(1); tick(); assert.equal(standing().at(-1).fill, 0xffffff); assert.notEqual(standing().at(-1).bg, 0xffffff);
m._preview_dark(0); tick();
const refreshed = standing();
[hue, sat] = refreshed;
const level = refreshed[2];
a = drag(hue, .65); let [h, s] = pair(a); assert.ok(h > 90 && h < 170); assert.equal(s, 0);
assert.ok(words().includes(`${h}°`));
[r, g, b] = pixel(sat, .15); assert.ok(g > r && g > b, 'saturation gradient follows the new hue');
reply(a); state({ hs_color: [h, 0] });
a = drag(sat, 0); assert.deepEqual(pair(a), [h, 100]); assert.ok(words().includes('100%'));
reply(a, false); assert.ok(words().includes('0%'), 'refusal restores saturation');
assert.equal(standing().at(-1).fill, 0xffffff, 'refusal restores neutral white');
assert.deepEqual(actions(), []);
// Hue is circular: both red endpoints encode zero, with the other component preserved.
state({ hs_color: [180, 65] });
a = drag(hue, 0); assert.deepEqual(pair(a), [0, 65]); reply(a); state({ hs_color: [0, 65] });
state({ hs_color: [120, 65] });
a = drag(hue, 1); assert.deepEqual(pair(a), [0, 65]); reply(a); state({ hs_color: [0, 65] });
a = drag(level, .2); assert.ok(+a.data.brightness > 128 && +a.data.brightness <= 255); assert.equal(a.templates?.hs_color, undefined);
reply(a); state({ brightness: +a.data.brightness });
state({ hs_color: [300, 75], brightness: 77 });
assert.ok(words().includes('300°') && words().includes('75%') && words().includes('30%'));
assert.deepEqual(actions(), [], 'external state produces no command');
m._preview_dark(1); tick(); standing(); m._preview_dark(0); tick(); standing();
// A combined lamp opens the reported HS view with the selector.
state({ supported_color_modes: ['hs', 'color_temp'], min_color_temp_kelvin: 2200, max_color_temp_kelvin: 5000 });
assert.equal(sliders().length, 3);
assert.ok(words().includes('White') && words().includes('Saturation'));
assert.ok(sliders().every(s => s.x2 - s.x1 < s.y2 - s.y1)); assert.deepEqual(actions(), []);
console.log('PASS standing RGB: Guition 3x4, geometry, hue, saturation, endpoints, gradient, refusal, brightness, state, theme, capabilities');
