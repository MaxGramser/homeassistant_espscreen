// A setting draws only what it changes (runtime_tiles::mark_settings, docs/SETTINGS.md): a step of the brightness draws no
// card, the clock's 12 or 24 hours draws every card that says a time, on the glass and on a kept page, and the screen is
// then, pixel for pixel, the one that started with that setting.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const W = 800, H = 480, NOW = 1789401840;
const SUN = { elevation: 30 }, TIMES = { rise: '07:12', set: '19:40' };
const TILES = [
  { entity: 'screen.clock', name: 'Clock', state: '', slot: 0, o: { display: 'digital' }, a: {} },
  { entity: 'sun.sun', name: 'Sun', state: 'above_horizon', slot: 1, o: {}, a: SUN, x: TIMES },
  { entity: 'light.desk', name: 'Desk', state: 'on', slot: 2, o: {}, a: { supported_color_modes: ['brightness'], brightness: 128 } },
  // The second page, kept while it is out of sight: a card with the sun's times, and one without any.
  { entity: 'sun.garden', name: 'Garden', state: 'above_horizon', slot: 6, o: { size: 'wide', display: 'sunpath' }, a: SUN, x: TIMES },
  { entity: 'switch.fan', name: 'Fan', state: 'off', slot: 8, o: {}, a: {} },
];

async function screen(values) {
  const m = await createFirmware();
  m._preview_still(1);
  assert.equal(m._preview_init(W, H, 133, 3, 2), 1);
  m._preview_keep_pages(4);  // as a board with PSRAM: a page out of sight keeps its cards
  let ms = 0;
  const tick = (n = 12) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, NOW, 7200); m._preview_render(); } };
  const settings = (changed) => { m.ccall('preview_settings', null, ['string'], [JSON.stringify({ name: 'Panel', values: changed })]); tick(); };
  const drawn = () => JSON.parse(m.ccall('preview_diagnostics', 'string', [], [])).drawn;
  const frame = () => { const p = m._preview_frame(); return Buffer.from(m.HEAPU8.slice(p, p + W * H * 4)); };
  const show = (page) => { m._preview_show(page); tick(24); };
  settings(values);
  configure(connection(m), 'Room', 2, TILES);
  tick(24);
  return { settings, drawn, frame, show };
}

const START = { clock_24h: true, brightness: 100, standby_brightness: 20 };
const s = await screen(START), twelve = await screen({ ...START, clock_24h: false });
s.show(1); s.show(0); twelve.show(1); twelve.show(0);

const glass = s.frame();
for (const [key, value] of [['brightness', 95], ['brightness', 90], ['standby_brightness', 10], ['standby_seconds', 900],
  ['night_brightness', 5], ['auto_home_seconds', 300], ['home_on_standby', true], ['loop_pages', false]]) {
  const before = s.drawn();
  s.settings({ [key]: value });
  assert.equal(s.drawn() - before, 0, `${key} to ${value} draws no card`);
}
s.settings({ loop_pages: true });
assert.ok(s.frame().equals(glass), 'and the page stands as it did');

const before = s.drawn();
s.settings({ clock_24h: false });
assert.ok(s.drawn() - before >= 3, 'another clock draws every card on the glass');
assert.ok(!s.frame().equals(glass), 'the clock says another time');
assert.ok(s.frame().equals(twelve.frame()), 'the glass is that of a screen that started with 12 hours');
s.show(1); twelve.show(1);
assert.ok(s.frame().equals(twelve.frame()), 'and so is a kept page that comes back');
console.log('A setting draws no card again, but the 12 or 24 hours of the clock');
