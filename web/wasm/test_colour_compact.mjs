// A synthetic narrow compact panel forces horizontal rows; this is not a new board profile.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';
const W = 224, H = 240, touch = 40;
const m = await createModule({ wasmBinary: readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url)) });
assert.equal(m._preview_init(W, H, 143, 2, 2), 1);
const receive = connection(m);
const lamp = { entity: 'light.compact', name: 'Compact', state: 'on', slot: 0, o: {},
  a: { brightness: 128, color_mode: 'hs', hs_color: [210, 80], color_temp_kelvin: 3200,
    min_color_temp_kelvin: 2200, max_color_temp_kelvin: 5000, supported_color_modes: ['hs', 'color_temp'] } };
configure(receive, 'Room', 1, [lamp]);
let ms = 0;
const tick = (n = 4) => { for (let i = 0; i < n; ++i) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
const sliders = () => objects().filter(o => o.type === 'slider' && o.card === -1).sort((a,b) => a.y1-b.y1);
const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
const label = text => { const o = objects().find(o => o.type === 'label' && o.text === text); assert.ok(o, text); return o; };
const centre = (a,b) => Math.round((a+b)/2);
const tap = o => { tick(16); const x = centre(o.x1,o.x2), y = centre(o.y1,o.y2); m._preview_touch(x,y,1); tick(2); m._preview_touch(x,y,0); tick(); };
const select = text => { tap(label(text)); assert.deepEqual(actions(), [], 'selector alone sends nothing'); };
const check = rgb => {
  const ss = sliders(); assert.equal(ss.length, rgb ? 3 : 2);
  const words = rgb ? ['Hue', 'Saturation', 'Brightness'] : ['Color temperature', 'Brightness'];
  for (const [i,s] of ss.entries()) {
    const w = s.x2-s.x1+1, h = s.y2-s.y1+1;
    assert.ok(w >= 2*touch && h >= touch-2 && w > h, 'compact finger-sized horizontal track');
    const card = objects().find(o=>o.id===s.parent), name = label(words[i]);
    assert.ok(card && card.y1 > label('White').y2 && card.y2 < H && card.x1 >= 0 && card.x2 < W);
    assert.ok(name.x2 < s.x1 && name.y1 >= card.y1 && name.y2 <= card.y2, 'label beside track');
    assert.ok(s.x1>=card.x1 && s.x2<=card.x2 && s.y1>=card.y1 && s.y2<=card.y2);
    if(i) assert.ok(ss[i-1].y2 < s.y1, 'tracks do not overlap');
    const rings = objects().filter(o=>o.parent===s.parent && o.type==='object' && !o.clickable && o.x2-o.x1===o.y2-o.y1 && o.x2-o.x1+1 >= h*.55 && o.x2-o.x1+1 <= h*.60);
    assert.equal(rings.length, i===ss.length-1 ? 0 : 1, 'gradient ring, fill-only brightness');
  }
  return ss;
};
const drag = (i, fraction) => {
  tick(16); const s=sliders()[i], y=centre(s.y1,s.y2), start=centre(s.x1,s.x2), end=Math.round(s.x1+(s.x2-s.x1)*fraction);
  m._preview_touch(start,y,1); tick(2); m._preview_touch(end,y,1); tick(2);
  assert.deepEqual(actions(), [], 'no action while dragging');
  m._preview_touch(end,y,0); tick(); const a=actions(); assert.equal(a.length,1); return a[0];
};
const state = attrs => { Object.assign(lamp.a,attrs); receive({op:'state',i:0,entity:lamp.entity,name:lamp.name,state:'on',a:{...lamp.a}}); tick(); };
const accept = (a,attrs) => { m.ccall('preview_action_response',null,['number','number','string'],[a.call_id,1,'']); state(attrs); assert.deepEqual(actions(),[]); };
tick(10); assert.equal(m._preview_card(0),2); tick();
const [hue] = check(true);
const huePixel = (x, y) => {
  const p = m._preview_frame() + (y * W + x) * 4;
  return Array.from(m.HEAPU8.subarray(p, p + 3));
};
for (const x of [hue.x1 + 2, hue.x2 - 2]) {
  const [red, green, blue] = huePixel(x, centre(hue.y1, hue.y2));
  assert.ok(red > 220 && green < 50 && blue < 50, 'red hue endpoint');
}
// The left corner is inside CARD. The right corner is in the rounded card's
// antialiased rim: CARD (255), LINE (221) and PAGE_SOFT (248) are all neutral.
assert.deepEqual(huePixel(hue.x1, hue.y1), [255, 255, 255], 'rounded left hue corner shows the card');
const [cornerR, cornerG, cornerB] = huePixel(hue.x2, hue.y1);
assert.ok(cornerR === cornerG && cornerG === cornerB && cornerR >= 221 && cornerR <= 255,
  'rounded right hue corner shows only the neutral card or its antialiased rim');
const before = sliders().at(-1).fill;
let a=drag(1,.3); const hs=JSON.parse(a.templates.hs_color);
assert.equal(hs[0],210); assert.ok(hs[1]>15 && hs[1]<50); assert.notEqual(sliders().at(-1).fill,before);
accept(a,{hs_color:hs});
select('White'); check(false);
a=drag(0,.3); const k=+a.data.color_temp_kelvin; assert.ok(k>2200 && k<5000);
accept(a,{color_mode:'color_temp',color_temp_kelvin:k});
a=drag(1,.8); assert.ok(+a.data.brightness>128); assert.equal(a.data.color_temp_kelvin,undefined);
accept(a,{brightness:+a.data.brightness});
select('Color'); check(true); m._preview_dark(1); tick(); check(true);
state({supported_color_modes:['hs'],color_mode:'hs'}); assert.equal(sliders().length,3); assert.ok(!objects().some(o=>o.type==='label'&&o.text==='White'));
assert.deepEqual(actions(),[]);
console.log('PASS compact colour card: narrow panel, horizontal HS/Kelvin views, rings, geometry, release, state and theme');
