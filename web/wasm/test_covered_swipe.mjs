// A page never turns out of sight: a swipe in from a side edge turns the tiles while they are seen, and nothing while a
// card, the lamps of a group or the settings page lies over them. Up to app 0.4.132 the pages went on turning behind a
// plugin's card (told on Discord, 2026-12-26); that case is in test_plugin_module.mjs, which has the plugin. Swiped with
// a finger on the real firmware (touch_input_lvgl.h, covered).
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const BACK = 0xF004D, LAMPS = 0xF1253;
const [W, H] = [1280, 800];
const dims = { brightness: 128, color_mode: 'brightness', supported_color_modes: ['brightness'] };
const m = await createFirmware();
assert.equal(m._preview_init(W, H, 149, 4, 3), 1);
let ms = 0;
const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
configure(connection(m), 'Lights', 2, [
  { entity: 'light.kitchen', name: 'Kitchen', state: 'on', slot: 0, a: dims,
    x: { lamps: [{ e: 'light.pendant', n: 'Pendant', s: 1, d: 1, b: 50 }, { e: 'light.spots', n: 'Spots', s: 0, d: 1 }] } },
  { entity: 'light.garden', name: 'Garden', state: 'on', slot: 12, a: dims },
]);
tick();
const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
const words = () => layout().objects.filter((o) => o.type === 'label' && !o.icon).map((o) => o.text);
const key = (code) => {
  const l = layout(), label = l.objects.find((o) => o.card < 0 && o.type === 'label' && o.icon && o.text.codePointAt(0) === code);
  for (let o = label; o; o = l.objects.find((p) => p.id === o.parent)) if (o.clickable) return o;
  return null;
};
const press = (o, hold = 2) => {
  const x = (o.x1 + o.x2) / 2, y = (o.y1 + o.y2) / 2;
  tick(10); m._preview_touch(x, y, 1);
  for (let i = 0; i < hold; ++i) { tick(1); m._preview_touch(x, y, 1); }
  m._preview_touch(x, y, 0); tick(8);
};
const tile = (slot) => { const l = layout(); return l.objects.find((o) => o.id === l.cards[slot].object); };
// In from the right edge (the next page) or from the left one (the page before).
const swipe = (from) => {
  const at = (step) => (from === 'right' ? W - 2 - step * 40 : 2 + step * 40);
  tick(10); m._preview_touch(at(0), H / 2, 1);
  for (let step = 1; step <= 6; ++step) { tick(1); m._preview_touch(at(step), H / 2, 1); }
  m._preview_touch(at(6), H / 2, 0); tick(12);
};
const page = () => (words().includes('Garden') ? 2 : 1);

assert.equal(page(), 1);
swipe('right');
assert.equal(page(), 2, 'over the tiles a swipe turns the page');
swipe('left');
assert.equal(page(), 1, 'and the other way back');

press(tile(0), 12);
assert.ok(key(BACK) && key(LAMPS), 'the group\'s light card is open');
swipe('right');
assert.equal(page(), 1, 'no page turns behind a light\'s card');
press(key(LAMPS));
assert.ok(words().includes('Pendant'), 'the lamps of the group are open');
swipe('right');
assert.equal(page(), 1, 'no page turns behind the lamps of a group');
for (let left = 3; left && key(BACK); --left) press(key(BACK));
assert.ok(!key(BACK), 'everything is closed');
assert.equal(page(), 1, 'the same page as before is there again');
swipe('right');
assert.equal(page(), 2, 'the swipe turns the page again once the tiles are seen');
console.log('A page turns under a swipe while its tiles are seen, and never behind a card or a list over them');
