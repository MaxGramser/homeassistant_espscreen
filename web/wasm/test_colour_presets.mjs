// A favourite row reserves its own room without disabling either standing colour view.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const m = await createModule({ wasmBinary });
assert.equal(m._preview_init(480, 480, 170, 3, 4), 1);
const receive = connection(m);
const lamp = { entity: 'light.both', name: 'Both modes', state: 'on', slot: 0,
  o: { controls: 'presets', preset_levels: true, presets: [
    { b: 71, k: 2700 }, { b: 72, h: 120, s: 80 }, { b: 73, k: 4000 }, { b: 74, h: 230, s: 90 }] },
  a: { brightness: 128, color_mode: 'hs', hs_color: [210, 80], min_color_temp_kelvin: 2200,
    max_color_temp_kelvin: 5000, supported_color_modes: ['hs', 'color_temp'] } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const tap = o => { const x = Math.round((o.x1 + o.x2) / 2), y = Math.round((o.y1 + o.y2) / 2); m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(); };
const label = text => { const o = objects().find(o => o.type === 'label' && o.text === text); assert.ok(o, text); return o; };
const select = text => { tap(label(text)); assert.deepEqual(actions(), [], 'view-only selector'); };
const check = rgb => {
  const all = objects(), parent = o => all.find(p => p.id === o.parent);
  const ss = all.filter(o => o.type === 'slider').sort((a, b) => a.x1 - b.x1);
  assert.equal(ss.length, rgb ? 3 : 2);
  const row = parent(label('Presets'));
  assert.ok(row && row.y2 < 480, 'preset row on glass');
  for (const s of ss) {
    assert.ok(s.x2 - s.x1 + 1 >= 48 && s.y2 - s.y1 + 1 >= 96, 'finger-sized vertical track');
    assert.ok(s.y1 > label('White').y2 && parent(s).y2 < row.y1, 'no collision with selector or presets');
  }
  const keys = all.filter(o => o.type === 'label' && ['71', '72', '73', '74'].includes(o.text))
    .map(parent).filter(k => k && k.parent === row.id).sort((a, b) => a.x1 - b.x1);
  assert.equal(keys.length, 4, 'all four presets remain visible');
  for (const [i, k] of keys.entries()) {
    assert.ok(k.x2 - k.x1 + 1 >= 45 && k.y2 - k.y1 + 1 >= 45, 'preset is approximately one finger wide');
    assert.ok(k.y1 > label('Presets').y2 && k.y2 < row.y2 && k.x1 >= row.x1 && k.x2 <= row.x2);
    if (i) assert.ok(keys[i-1].x2 < k.x1, 'preset keys do not overlap');
  }
};
tick(10); assert.equal(m._preview_card(0), 2); tick();
assert.deepEqual(actions(), []); check(true);
select('White'); check(false);
select('Color'); check(true);
m._preview_dark(1); tick(); check(true); select('White'); check(false);
assert.deepEqual(actions(), []);
console.log('PASS colour presets: Guition, both standing views, four finger-sized favourites, no overlap, view-only selector and theme');
