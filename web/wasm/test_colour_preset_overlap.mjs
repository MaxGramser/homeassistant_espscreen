// A favourite and a direct colour adjustment both write the lamp's colour.
// Exercise their overlap on the production renderer, including independent brightness rollback.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const failures = [];
async function scenario(presetFirst, oldAccepted, finish = "success") {
  const name = `${presetFirst ? 'preset -> hue' : 'hue -> preset'} / ${oldAccepted ? 'older ACK + state' : 'older refusal'} / ${finish}`;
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
  const sliders = () => objects().filter(o => o.type === 'slider' && o.card === -1).sort((a, b) => a.x1 - b.x1);
  const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
  const one = () => { const a = actions(); assert.equal(a.length, 1, `${name}: exactly one call`); assert.equal(a[0].service, 'light.turn_on'); assert.equal(a[0].data.entity_id, lamp.entity); assert.ok(a[0].call_id > 0); return a[0]; };
  const label = text => { const o = objects().find(o => o.type === 'label' && o.text === text && o.card === -1); assert.ok(o, `${name}: ${text}`); return o; };
  const tap = o => { const x = Math.round((o.x1 + o.x2) / 2), y = Math.round((o.y1 + o.y2) / 2); m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(); };
  const preset = () => {
    const all = objects(), row = all.find(o => o.id === label('Presets').parent), key = all.find(o => o.id === label('71').parent);
    assert.ok(row && key && key.parent === row.id, 'target the detail preset, not the underlying tile');
    tap(key); const a = one(); assert.equal(+a.templates.brightness_pct, 71); assert.equal(+a.templates.color_temp_kelvin, 2700); return a;
  };
  const hue = () => {
    assert.equal(sliders().length, 3, 'RGB detail view');
    const s = sliders()[0], x = Math.round((s.x1 + s.x2) / 2), start = Math.round((s.y1 + s.y2) / 2), end = Math.round(s.y2 - .33 * (s.y2 - s.y1));
    m._preview_touch(x, start, 1); tick(2);
    for (let step = 1; step <= 8; ++step) { m._preview_touch(x, Math.round(start + (end - start) * step / 8), 1); tick(2); }
    assert.deepEqual(actions(), [], 'no action during drag');
    m._preview_touch(x, end, 0); tick();
    const a = one(), [h, s2] = JSON.parse(a.templates.hs_color);
    assert.ok(h > 100 && h < 140 && s2 > 0, 'green hue with nonzero saturation'); return a;
  };
  const reply = (a, ok) => { m.ccall('preview_action_response', null, ['number', 'number', 'string'], [a.call_id, +ok, ok ? '' : 'Device unavailable']); tick(); };
  const report = a => {
    const d = { ...a.data, ...a.templates };
    if (d.brightness_pct !== undefined) lamp.a.brightness = Math.round(+d.brightness_pct * 255 / 100);
    if (d.color_temp_kelvin !== undefined) Object.assign(lamp.a, { color_mode: 'color_temp', color_temp_kelvin: +d.color_temp_kelvin });
    if (d.hs_color !== undefined) Object.assign(lamp.a, { color_mode: 'hs', hs_color: JSON.parse(d.hs_color) });
    receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: 'on', a: { ...lamp.a } }); tick();
  };
  const fill = () => { const s = sliders(); assert.equal(s.length, 3); return s.at(-1).fill; };
  const check = (expected, stage) => {
    const actual = fill();
    if (actual !== expected) failures.push(`${name}: ${stage}: wanted #${expected.toString(16).padStart(6, '0')}, got #${actual.toString(16).padStart(6, '0')}`);
  };
  tick(10); assert.equal(m._preview_card(0), 2); tick(); assert.deepEqual(actions(), []);
  const checkLevel = (value, stage) => {
    if (!objects().some(o => o.type === 'label' && o.card === -1 && o.text === `${value}%`))
      failures.push(`${name}: ${stage}: missing brightness ${value}%`);
  };
  const initialFill = fill();
  checkLevel(50, 'initial');
  const first = presetFirst ? preset() : hue();
  const oldFill = fill();
  // Wait beyond the touch debounce, well inside the pending action's timeout.
  tick(20);
  const second = presetFirst ? hue() : preset();
  assert.notEqual(first.call_id, second.call_id, 'two distinct pending calls');
  const newestFill = fill(); assert.notEqual(newestFill, oldFill, 'second operation selects a different colour');
  if (finish === 'latest first') {
    reply(second, true); report(second); check(newestFill, 'latest state before older refusal');
    reply(first, false); check(newestFill, 'older refusal after latest state');
    checkLevel(presetFirst ? 50 : 71, 'independent brightness after older refusal');
    assert.deepEqual(actions(), [], 'no unsolicited call');
    console.log(`Checked ${name}`); return;
  }
  // HA can still report the original state while both actions are on their way.
  receive({ op: 'state', i: 0, entity: lamp.entity, name: lamp.name, state: 'on', a: { ...lamp.a } }); tick();
  check(newestFill, 'original state while both pending');
  reply(first, oldAccepted);
  check(newestFill, oldAccepted ? 'after older ACK' : 'after older refusal');
  checkLevel(presetFirst && !oldAccepted ? 50 : 71, 'independent brightness after older reply');
  if (oldAccepted) { report(first); check(newestFill, 'after older state'); }
  assert.deepEqual(actions(), [], 'no unsolicited call');
  if (finish === 'both refused') {
    reply(second, false); check(initialFill, 'both refusals restore original colour');
    checkLevel(50, 'both refusals restore original brightness');
  } else {
    reply(second, true); report(second); check(newestFill, 'after latest confirmed state');
  }
  assert.deepEqual(actions(), [], 'no unsolicited call after latest state');
  console.log(`Checked ${name}`);
}
for (const presetFirst of [true, false]) for (const oldAccepted of [false, true]) await scenario(presetFirst, oldAccepted);
for (const presetFirst of [true, false]) for (const finish of ['both refused', 'latest first']) await scenario(presetFirst, false, finish);
assert.equal(failures.length, 0, failures.join('\n'));
console.log('PASS colour preset overlap: newer colour survives older refusal or ACK/state in both orders, original state, both refusals, latest state first');
