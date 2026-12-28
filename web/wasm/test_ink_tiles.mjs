// Every word and glyph of the page itself takes the look of its glass, lit and in ink: the title, a tile's, and the keys
// that turn the page (a page key stood in LVGL's own grey in the preview, dark on dark, until 2026-12-14). What every
// card shows in ink is tests/test_ink_layouts.py's.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const tone = (color) => ((color >> 16) & 255) * 0.299 + ((color >> 8) & 255) * 0.587 + (color & 255) * 0.114;
for (const inks of [0, 2, 4]) {
  for (const dark of [0, 1]) {
    const m = await createFirmware();
    m._preview_inks(inks);
    assert.equal(m._preview_init(480, 480, 170, 2, 3), 1);
    if (dark) m._preview_dark(1);
    let ms = 0;
    configure(connection(m), 'Page', 3, [{ entity: 'light.a', name: 'A', state: 'off', a: {}, slot: 0, o: {} }]);
    for (let i = 0; i < 10; ++i) { ms += 64; m._preview_time(ms, 1789401840, 0); m._preview_render(); }
    const labels = JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.type === 'label');
    const keys = labels.filter((o) => ['\u{F0141}', '\u{F0142}'].includes(o.text)), title = labels.find((o) => o.text === 'Page');
    assert.equal(keys.length, 2, 'both page keys stand under the page');
    for (const key of keys) assert.equal(key.color, title.color, `a page key is in the page's ink${dark ? ', dark' : ''}${inks ? `, ${inks} inks` : ''}`);
    if (inks) assert.equal(title.color, dark ? 0xFFFFFF : 0x000000);
    else assert.ok(dark ? tone(title.color) > 180 : tone(title.color) < 80);
  }
}
console.log('PASS the page keys are in the ink of their page, lit and in ink, light and dark');

// A player whose words lie on its cover keeps its icon where the glass shades nothing (tile_picture_lvgl.h keeps_icon): it
// asks for no picture, so it does not say that one is on its way, and the editor takes its card at once.
const waits = {};
for (const inks of [0, 4]) {
  const m = await createFirmware();
  m._preview_inks(inks);
  assert.equal(m._preview_init(480, 480, 170, 2, 3), 1);
  configure(connection(m), 'Page', 3, [{ entity: 'media_player.a', name: 'A', state: 'paused', a: {}, x: { title: 'Song', artist: 'Band', pic: 'abc123' }, slot: 0, o: { display: 'cover', size: 'wide' } }]);
  let ms = 0;
  for (let i = 0; i < 10; ++i) { ms += 64; m._preview_time(ms, 1789401840, 0); m._preview_render(); }
  waits[inks] = Boolean(JSON.parse(m.ccall('preview_cards', 'string', [], []))[0].wait);
}
assert.deepEqual(waits, { 0: true, 4: false }, 'a cover is waited for where it is drawn, and only there');
console.log('PASS a player on paper waits for no cover');
