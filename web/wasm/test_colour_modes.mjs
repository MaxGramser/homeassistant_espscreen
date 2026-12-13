// The selector changes the local view, never Home Assistant's active colour mode.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const m = await createModule({ wasmBinary });
assert.equal(m._preview_init(480, 480, 170, 3, 4), 1);
const receive = connection(m);
const lamp = { entity: 'light.both', name: 'Both modes', state: 'on', slot: 0, o: {},
  a: { brightness: 128, color_mode: 'color_temp', hs_color: [35, 40], color_temp_kelvin: 3200,
    min_color_temp_kelvin: 2200, max_color_temp_kelvin: 5000, supported_color_modes: ['hs', 'color_temp'] } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const words = () => objects().filter(o => o.type === 'label').map(o => o.text);
const sliders = () => objects().filter(o => o.type === 'slider').sort((a, b) => a.x1 - b.x1);
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const state = (attrs = {}, on = 'on') => { Object.assign(lamp.a, attrs); receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: on, a: lamp.a }); tick(); };
const touch = (o) => { const x = Math.round((o.x1 + o.x2) / 2), y = Math.round((o.y1 + o.y2) / 2); m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(); };
const label = text => { const o = objects().find(o => o.type === 'label' && o.text === text); assert.ok(o, text); return o; };
const select = text => { touch(label(text)); assert.deepEqual(actions(), [], 'selector sends nothing'); };
const standing = rgb => {
  const ss = sliders(); assert.equal(ss.length, rgb ? 3 : 2);
  assert.ok(words().includes('White') && words().includes('Color') && words().includes('Brightness'));
  assert.equal(words().includes('Hue'), rgb); assert.equal(words().includes('Saturation'), rgb);
  assert.equal(words().includes('Color temperature'), !rgb);
  for (const [i, s] of ss.entries()) {
    const w = s.x2 - s.x1 + 1, h = s.y2 - s.y1 + 1;
    assert.ok(w > 96 && h > 220 && h > w, 'Guition mode tracks use more of the cards than before');
    const parent = objects().find(o => o.id === s.parent);
    assert.ok(parent && (!rgb || w * 5 >= (parent.x2 - parent.x1 + 1) * 4), 'RGB track occupies at least 80% of its card width');
    assert.ok(s.x1 >= 0 && s.y1 > label('White').y2 && s.x2 < 480 && s.y2 < 480);
    assert.ok(s.y1 === ss[0].y1 && s.y2 === ss[0].y2);
    if (i) assert.ok(ss[i - 1].x2 < s.x1);
  }
  return ss;
};
// Read the actual rendered pixels, not just the configured radius: the hue stripes used to fill the corners.
const pixel = (x, y) => {
  const p = m._preview_frame() + (y * 480 + x) * 4;
  return Array.from(m.HEAPU8.subarray(p, p + 3));
};
const pills = ss => {
  for (const s of ss) {
    for (const y of [s.y1 + 2, s.y2 - 2]) {
      for (const [x, outside] of [[s.x1 + 2, s.x1 - 3], [s.x2 - 2, s.x2 + 3]]) {
        const a = pixel(x, y), b = pixel(outside, y);
        assert.ok(a.every((v, i) => Math.abs(v - b[i]) <= 3), `rounded track corner at ${x},${y}: ${a} vs card ${b}`);
      }
    }
    const midX = Math.floor((s.x1 + s.x2) / 2), midY = Math.round(s.y1 + (s.y2 - s.y1) * .2);
    assert.notDeepEqual(pixel(midX, midY), pixel(s.x1 - 3, midY), 'track is visible inside the pill');
  }
};
tick(10); assert.equal(m._preview_card(0), 2); tick();
pills(standing(false)); assert.ok(words().includes('3200 K') && words().includes('50%'));
const whiteAccent = sliders().at(-1).fill;
select('Color'); pills(standing(true));
assert.equal(sliders().at(-1).fill, whiteAccent, 'view selection does not change actual lamp accent');
select('Color'); standing(true); // selecting the active tab is also inert
select('White'); standing(false);
// An external mode change updates the model and brightness, not the user's open view.
state({ color_mode: 'hs', hs_color: [210, 0], brightness: 77 });
standing(false); assert.ok(words().includes('30%')); assert.deepEqual(actions(), []);
select('Color'); standing(true); assert.ok(words().includes('210°') && words().includes('0%'));
assert.equal(standing(true).at(-1).fill, 0xffffff, 'HS zero ignores stale Kelvin');
// A cold white report followed by a deliberate zero-saturation wish: the old Kelvin value is not the HS colour.
state({ color_mode: 'color_temp', color_temp_kelvin: 5000 });
assert.equal(standing(true).at(-1).fill, 0xc6e6ff, 'cold white while HS view is open');
const zeroSat = standing(true)[1], sx = Math.round((zeroSat.x1 + zeroSat.x2) / 2);
m._preview_touch(sx, Math.round((zeroSat.y1 + zeroSat.y2) / 2), 1); tick(2);
m._preview_touch(sx, zeroSat.y2, 1); tick(2);
assert.equal(standing(true).at(-1).fill, 0xffffff, 'live drag previews neutral white');
assert.deepEqual(actions(), [], 'drag does not send an action');
m._preview_touch(sx, zeroSat.y2, 0); tick();
const zeroCalls = actions(); assert.equal(zeroCalls.length, 1);
assert.equal(JSON.parse(zeroCalls[0].templates.hs_color)[1], 0);
assert.equal(standing(true).at(-1).fill, 0xffffff, 'HS wish overrides cold Kelvin');
m.ccall('preview_action_response', null, ['number', 'number', 'string'], [zeroCalls[0].call_id, 1, '']); tick();
state({ color_mode: 'hs', hs_color: [210, 0] });
assert.equal(standing(true).at(-1).fill, 0xffffff, 'confirmed HS ignores cold Kelvin');
state({ color_mode: 'color_temp', hs_color: [30, 20], color_temp_kelvin: 4100 });
standing(true); assert.deepEqual(actions(), []);
m._preview_dark(1); tick(); pills(standing(true)); m._preview_dark(0); tick(); pills(standing(true));
select('White'); const [, level] = standing(false); assert.ok(words().includes('4100 K'));
// Brightness remains independent of the selected view and colour state.
const x = Math.round((level.x1 + level.x2) / 2), y = Math.round(level.y1 + (level.y2 - level.y1) * .2);
m._preview_touch(x, Math.round((level.y1 + level.y2) / 2), 1); tick(2);
m._preview_touch(x, y, 1); tick(2); assert.deepEqual(actions(), []);
m._preview_touch(x, y, 0); tick();
const sent = actions(); assert.equal(sent.length, 1); assert.equal(sent[0].service, 'light.turn_on');
assert.ok(+sent[0].data.brightness > 128); assert.equal(sent[0].data.color_temp_kelvin, undefined);
assert.equal(sent[0].templates?.hs_color, undefined);
m.ccall('preview_action_response', null, ['number', 'number', 'string'], [sent[0].call_id, 1, '']); tick();
state({ brightness: +sent[0].data.brightness }); standing(false);
// Reopening chooses actual HS rather than the previous local selection.
state({ color_mode: 'hs', hs_color: [100, 75] }); standing(false);
const back = objects().filter(o => o.type === 'label' && o.text === '\u{F004D}').at(-1); assert.ok(back); touch(back);
assert.ok(!words().includes('White')); assert.equal(m._preview_card(0), 2); tick(); standing(true);
assert.ok(words().includes('100°') && words().includes('75%')); assert.deepEqual(actions(), []);
// Removing a capability removes both selector keys and the obsolete controls.
state({ color_mode: 'color_temp', supported_color_modes: ['color_temp'], color_temp_kelvin: 3600 });
assert.ok(!words().includes('White') && !words().includes('Color') && words().includes('3600 K'));
assert.equal(sliders().length, 2); assert.deepEqual(actions(), []);
// Gradient tracks have non-interactive rings; brightness uses its fill alone.
const marker = s => {
  const matches = objects().filter(o => o.parent === s.parent && o.type === 'object' && !o.clickable &&
    o.x2 - o.x1 === o.y2 - o.y1 && o.x2 - o.x1 + 1 >= (s.x2 - s.x1 + 1) * .55 && o.x2 - o.x1 + 1 <= (s.x2 - s.x1 + 1) * .60 && o.radius > 0);
  assert.ok(matches.length <= 1, 'one marker per standing control');
  return matches[0];
};
const ring = s => {
  const o = marker(s); assert.ok(o, 'round marker exists');
  const w = s.x2 - s.x1 + 1, h = s.y2 - s.y1 + 1;
  const d = o.x2 - o.x1 + 1, cy = (o.y1 + o.y2) / 2 - s.y1;
  assert.equal(d, Math.floor(w * 58 / 100), 'ring scales with track width');
  assert.ok(Math.abs((o.x1 + o.x2) - (s.x1 + s.x2)) <= 1, 'centred across track');
  assert.ok(o.y1 >= s.y1 + 2 && o.y2 <= s.y2 - 2, 'outline stays inside track');
  assert.ok(Math.abs(cy - Math.max(w / 2, Math.min(h - w / 2, cy))) + d / 2 + 1 <= w / 2, 'ring fits capsule');
  return o;
};
state({ color_mode: 'hs', supported_color_modes: ['hs', 'color_temp'], hs_color: [180, 50], brightness: 128 });
select('Color');
const gradientRings = ss => {
  assert.equal(marker(ss.at(-1)), undefined, 'brightness has no ring');
  return ss.slice(0, -1).map(ring);
};
let ss = standing(true), rings = gradientRings(ss);
const hueRing = rings[0], rx = Math.round((hueRing.x1 + hueRing.x2) / 2), ry = Math.round((hueRing.y1 + hueRing.y2) / 2);
assert.ok(pixel(hueRing.x1 + 1, ry).every(v => v >= 220), 'rendered white circular ring');
assert.ok(pixel(rx, ry).some(v => v < 100), 'hue remains visible at ring centre');
state({ hs_color: [0, 0], brightness: 3 }); ss = standing(true); rings = gradientRings(ss);
for (const [i, o] of rings.entries()) assert.ok(o.y1 > (ss[i].y1 + ss[i].y2) / 2, 'minimum near bottom');
state({ hs_color: [359, 100], brightness: 255 }); ss = standing(true); rings = gradientRings(ss);
for (const [i, o] of rings.entries()) assert.ok(o.y1 - ss[i].y1 <= 4, 'maximum near top');
state({ hs_color: [0, 100], brightness: 128 }); ss = standing(true); gradientRings(ss);
// The centre of a red brightness track must not acquire a white knob or ring at mid-level.
const redLevel = ss.at(-1), lx = Math.round((redLevel.x1 + redLevel.x2) / 2);
const inset = Math.ceil((redLevel.x2 - redLevel.x1 + 1) / 2);
for (let ly = redLevel.y1 + inset; ly <= redLevel.y2 - inset; ++ly)
  assert.ok(!pixel(lx, ly).every(v => v >= 220), 'no white marker over red brightness fill');
state({}, 'off'); assert.equal(marker(standing(true).at(-1)), undefined, 'off level has no ring');
state({ color_mode: 'color_temp', color_temp_kelvin: 2200 }, 'on'); select('White');
ss = standing(false); assert.ok(gradientRings(ss)[0].y1 > (ss[0].y1 + ss[0].y2) / 2);
state({ color_temp_kelvin: 5000 }); ss = standing(false); assert.ok(gradientRings(ss)[0].y1 - ss[0].y1 <= 4);
state({ min_color_temp_kelvin: 0 }); assert.equal(marker(standing(false)[0]), undefined, 'unknown Kelvin range has no ring');
assert.deepEqual(actions(), [], 'state paints send nothing');
console.log('PASS colour modes: initial active mode, view-only selector, larger pill tracks, rendered corners, large gradient rings, fill-only brightness, endpoints, external state, theme, brightness, reopening and capabilities');
