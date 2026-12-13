// Reproduce the local browser preview's ACK-then-state sequence, including retained inactive attributes.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const m = await createModule({ wasmBinary });
assert.equal(m._preview_init(480, 480, 170, 3, 4), 1);
const receive = connection(m);
const lamp = { entity: 'light.t24_ambient', name: 'Ambient', state: 'on', slot: 0,
  o: { size: 'tall', controls: 'brightness_vertical' },
  a: { brightness: 115, color_mode: 'hs', hs_color: [205, 80], color_temp_kelvin: 3500,
    min_color_temp_kelvin: 2000, max_color_temp_kelvin: 6500, supported_color_modes: ['hs', 'color_temp'] } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const sliders = () => objects().filter(o => o.type === 'slider' && o.card === -1).sort((a, b) => a.x1 - b.x1);
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const centre = o => Math.round((o.x1 + o.x2) / 2);
const level = () => sliders().at(-1);
const fill = () => level().fill;
const rgb = n => [n >> 16 & 255, n >> 8 & 255, n & 255];
const pixel = () => {
  const s = level(), x = centre(s), y = s.y2 - Math.round((s.y2 - s.y1) * .15);
  const p = m._preview_frame() + (y * 480 + x) * 4;
  return Array.from(m.HEAPU8.subarray(p, p + 3));
};
const painted = (why) => assert.ok(pixel().every((v, i) => Math.abs(v - rgb(fill())[i]) <= 4), `${why}: rendered ${pixel()} vs fill ${rgb(fill())}`);
const red = why => { const [r, g, b] = rgb(fill()); assert.ok(r > g && r > b, why); painted(why); };
const blue = why => { const [r, g, b] = rgb(fill()); assert.ok(b > r && b > g, why); painted(why); };
const green = why => { const [r, g, b] = rgb(fill()); assert.ok(g > r && g > b, why); painted(why); };
const select = text => {
  tick(20);
  const o = objects().find(o => o.type === 'label' && o.text === text); assert.ok(o, text);
  const x = centre(o), y = Math.round((o.y1 + o.y2) / 2);
  m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick();
  assert.deepEqual(actions(), [], 'view-only selector');
};
const drag = (row, part, check) => {
  tick(20);
  const s = sliders()[row], x = centre(s), start = Math.round((s.y1 + s.y2) / 2), end = Math.round(s.y1 + (s.y2 - s.y1) * part);
  m._preview_touch(x, start, 1); tick(2);
  for (let i = 1; i <= 8; ++i) { m._preview_touch(x, Math.round(start + (end - start) * i / 8), 1); tick(2); }
  assert.deepEqual(actions(), [], 'no action while dragging'); check('while dragging');
  m._preview_touch(x, end, 0); tick();
  const sent = actions(); assert.equal(sent.length, 1); assert.equal(sent[0].service, 'light.turn_on');
  check('optimistic release'); return sent[0];
};
const state = (attrs = {}) => {
  Object.assign(lamp.a, attrs);
  receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: 'on', a: { ...lamp.a } }); tick();
};
const reply = (a, ok) => m.ccall('preview_action_response', null, ['number', 'number', 'string'], [a.call_id, +ok, ok ? '' : 'Device unavailable']);
const accept = a => {
  // The actual browser's apply() retains the inactive HS/Kelvin attribute and acknowledges before publishing state.
  reply(a, true);
  if (a.data.color_temp_kelvin !== undefined) state({ color_mode: 'color_temp', color_temp_kelvin: +a.data.color_temp_kelvin });
  else state({ color_mode: 'hs', hs_color: JSON.parse(a.templates.hs_color) });
  assert.deepEqual(actions(), []);
};
tick(10); assert.equal(m._preview_card(0), 2); tick();
blue('initial blue HS');
const initial = fill(); select('White'); assert.equal(fill(), initial, 'a tab alone retains the actual accent');
let a = drag(0, 1, red); assert.equal(+a.data.color_temp_kelvin, 2000);
assert.equal(fill(), 0xff9c32, 'warm endpoint after release');
accept(a); assert.deepEqual(lamp.a.hs_color, [205, 80], 'old blue HS still present');
assert.equal(fill(), 0xff9c32, 'stale HS cannot repaint warm light blue'); painted('confirmed warm');
a = drag(0, 0, blue); assert.equal(+a.data.color_temp_kelvin, 6500); assert.equal(fill(), 0xc6e6ff);
reply(a, false); tick(); assert.equal(fill(), 0xff9c32, 'refusal restores warm accent'); painted('restored warm');
a = drag(0, 0, blue); accept(a); assert.equal(fill(), 0xc6e6ff, 'confirmed cool');
select('Color'); assert.equal(fill(), 0xc6e6ff, 'view alone retains Kelvin accent');
a = drag(0, 1, red); assert.deepEqual(JSON.parse(a.templates.hs_color), [0, 100]); accept(a);
assert.equal(fill(), 0xff0000, 'confirmed RGB beats retained Kelvin'); painted('confirmed red');
a = drag(0, 2 / 3, green); accept(a); green('confirmed new hue');
const greenFill = fill(), greenHue = JSON.parse(a.templates.hs_color)[0];
assert.equal(sliders().length, 3, 'three detail sliders');
a = drag(1, .6, why => { assert.notEqual(fill(), greenFill, why); painted(why); });
const [hue, saturation] = JSON.parse(a.templates.hs_color);
assert.equal(hue, greenHue, 'saturation drag preserves hue');
assert.ok(saturation > 0 && saturation < 100, 'saturation drag sends an intermediate value');
accept(a); assert.notEqual(fill(), greenFill, 'saturation changes confirmed brightness colour');
state({ hs_color: [205, 80] }); blue('external RGB');
state({ color_mode: 'color_temp', color_temp_kelvin: 2000 }); assert.equal(fill(), 0xff9c32, 'external Kelvin in RGB view');
m._preview_dark(1); tick(); assert.equal(fill(), 0xff9c32, 'theme redraw retains colour');
state({ supported_color_modes: ['color_temp'] }); assert.equal(sliders().length, 2);
a = drag(0, 0, blue); accept(a); assert.equal(fill(), 0xc6e6ff, 'pure CT uses same accent'); painted('confirmed pure CT');
console.log('PASS colour accent: RGB and Kelvin during drag, release, ACK/state, stale attributes, refusal, external state, view and theme');
