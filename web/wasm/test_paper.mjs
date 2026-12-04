// The preview of a glass of e-paper (docs/PAPER.md, "Seeing it without a screen"): told its inks before it boots
// (preview_inks), the real firmware draws on paper, the ink stylesheet, the still glass and the settings of a glass
// without light, and every frame goes through the paper glass's own ink step (paper_ink.h) as on the screen. Read
// from the firmware's frame and layout, no line of it quoted.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
// The reTerminal E1001: 800 x 480 at 124 dpi, a grid of four by four (boards.json).
const W = 800, H = 480, DPI = 124, NOW = 1789401840;
const TILES = [
  { entity: 'light.desk', name: 'Desk lamp in the corner of the living room by the window', state: 'on', slot: 0,
    o: { size: 'wide' }, a: { supported_color_modes: ['hs'], brightness: 128, hs_color: [200, 80] } },
  { entity: 'climate.living', name: 'Living', state: 'heat', slot: 2, o: { size: 'wide' },
    a: { hvac_modes: ['off', 'heat'], temperature: 20, current_temperature: 19, min_temp: 7, max_temp: 30, target_temp_step: 0.5 } },
  { entity: 'sun.sun', name: 'Sun', state: 'above_horizon', slot: 4, o: { size: 'wide', display: 'sunpath' }, a: { elevation: 30 }, x: { rise: '07:12', set: '19:40' } },
  { entity: 'cover.blind', name: 'Blind', state: 'open', slot: 6, o: { size: 'wide' }, a: { supported_features: 15, current_position: 60 } },
  { entity: 'screen.settings', name: '', state: 'ok', slot: 8, o: {}, a: {} },
];

async function screen(inks, { dark = false } = {}) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_inks(inks), 1, 'the inks are taken before the preview starts');
  assert.equal(m._preview_init(W, H, DPI, 4, 4), 1);
  assert.equal(m._preview_inks(2), 0, 'a preview that runs keeps the glass it started with');
  let ms = 0;
  const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, NOW, 3600); m._preview_render(); } };
  const frame = () => { const p = m._preview_frame(); return new Uint8Array(m.HEAPU8.subarray(p, p + W * H * 4)).slice(); };
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const press = (o) => { tick(10); const x = (o.x1 + o.x2) / 2, y = (o.y1 + o.y2) / 2; m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(20); };
  if (dark) m._preview_dark(1);
  configure(connection(m), 'Paper', 1, TILES);
  tick(20);
  return { m, tick, frame, layout, press };
}
// The greys of a frame, and how many of its pixels are not grey at all.
function tones(pixels) {
  const greys = new Set(); let coloured = 0;
  for (let i = 0; i < pixels.length; i += 4) {
    if (pixels[i] !== pixels[i + 1] || pixels[i] !== pixels[i + 2]) ++coloured;
    else greys.add(pixels[i]);
  }
  return { greys, coloured };
}
const differ = (a, b) => { let n = 0; for (let i = 0; i < a.length; i += 4) if (a[i] !== b[i] || a[i + 1] !== b[i + 1] || a[i + 2] !== b[i + 2]) ++n; return n; };

// A glass that is lit, the board's own density, as every preview was until now: colours, and a name that rolls.
const lit = await screen(0);
const litFirst = lit.frame();
assert.ok(tones(litFirst).coloured > 1000, 'a glass that is lit shows colours');
lit.tick(60);
assert.ok(differ(litFirst, lit.frame()) > 0, 'on a glass that is lit the long name rolls');

// Two inks: every pixel is black or white, the page is the paper's, and nothing moves by itself.
for (const dark of [false, true]) {
  const look = dark ? 'Dark mode' : 'the light look';
  const paper = await screen(2, { dark });
  const first = paper.frame();
  const { greys, coloured } = tones(first);
  assert.equal(coloured, 0, `${look}: a glass of two inks shows no colour`);
  assert.deepEqual([...greys].sort((a, b) => a - b), [0, 255], `${look}: black and white, nothing between`);
  const white = [...first].filter((v, i) => i % 4 === 0 && v === 255).length;
  assert.ok(dark ? white < W * H / 2 : white > W * H / 2, `${look}: the page is ${dark ? 'ink' : 'paper'}`);
  paper.tick(60);
  assert.equal(differ(first, paper.frame()), 0, `${look}: a still glass runs nothing by itself, the long name stands`);
}

// The settings of a glass without a light of its own: no brightness to set (settings_screen::lit).
const paper = await screen(2);
let l = paper.layout();
paper.press(l.objects.find((o) => o.id === l.cards[l.cards.findIndex((c) => c.entity === 'screen.settings')].object));
l = paper.layout();
assert.ok(l.objects.some((o) => o.card < 0 && o.text), 'the settings page is open');
assert.ok(!l.objects.some((o) => o.card < 0 && o.text === 'Brightness'), 'a glass of ink has no Brightness to set');
assert.equal(tones(paper.frame()).coloured, 0, 'the settings page is printed in ink too');

// Four inks: the panel's four greys and nothing between, in both looks, read back as the host render reads them
// (tools/render/paper_ink_tool.cpp), so the Preview and a render of the board show the same pixels. A tile's tone that
// lies between the paper and the ink prints as one of the two greys between, not as a raster.
for (const dark of [false, true]) {
  const look = dark ? 'Dark mode' : 'the light look';
  const paper = await screen(4, { dark });
  const first = paper.frame();
  const four = tones(first);
  assert.equal(four.coloured, 0, `${look}: a glass of four inks shows no colour`);
  const greys = [...four.greys].sort((a, b) => a - b);
  assert.ok(greys.every((g) => [0, 91, 204, 255].includes(g)), `${look}: only the four greys of the panel (${greys})`);
  assert.ok(greys.includes(91) || greys.includes(204), `${look}: a grey between paper and ink is printed (${greys})`);
  paper.tick(60);
  assert.equal(differ(first, paper.frame()), 0, `${look}: a still glass of four inks runs nothing by itself`);
}

// The reTerminal Sticky standing up: one column of four, 480 x 800 at 235 dpi. Every wide tile's control is drawn, and a
// blind's level on its card says what its slider on the tile says: how far it is closed, filled from the top.
async function sticky(inks, position) {
  const w = 480, h = 800;
  const m = await createModule({ wasmBinary });
  m._preview_inks(inks);
  assert.equal(m._preview_init(w, h, 235, 1, 4), 1);
  let ms = 0;
  const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, NOW, 3600); m._preview_render(); } };
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const pixel = (x, y) => m.HEAPU8[m._preview_frame() + (Math.round(y) * w + Math.round(x)) * 4];
  configure(connection(m), 'Sticky', 1, [
    { entity: 'climate.living', name: 'Living', state: 'cool', slot: 0, o: { size: 'wide', controls: 'setpoint' },
      a: { hvac_modes: ['off', 'cool'], temperature: 20, current_temperature: 22, min_temp: 16, max_temp: 30, target_temp_step: 1, supported_features: 425 } },
    { entity: 'light.desk', name: 'Desk', state: 'on', slot: 1, o: { size: 'wide', controls: 'brightness' }, a: { supported_color_modes: ['brightness'], brightness: 128 } },
    { entity: 'cover.blind', name: 'Blind', state: position ? 'open' : 'closed', slot: 2, o: { size: 'wide', controls: 'position' }, a: { supported_features: 15, current_position: position } },
  ]);
  tick(30);
  return { tick, layout, pixel, touch: (x, y) => { m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(40); } };
}
for (const inks of [0, 2, 4]) {
  const s = await sticky(inks, 100), page = s.layout();
  const modes = Object.fromEntries(page.cards.map((c) => [c.entity, c.mode]));
  const parts = (entity) => { const root = page.cards.find((c) => c.entity === entity).object, card = page.objects.find((o) => o.id === root);
    return page.objects.filter((o) => o.id !== root && o.x1 >= (card.x1 + card.x2) / 2 - 2 && o.x2 <= card.x2 && o.y1 >= card.y1 && o.y2 <= card.y2); };
  assert.ok(parts('climate.living').some((o) => /20/.test(o.text ?? '')), `${inks} inks: the thermostat's - 20 + stand in the right half (${JSON.stringify(modes)})`);
  assert.ok(parts('light.desk').length > 0, `${inks} inks: the lamp's slider stands in the right half`);
}
for (const position of [100, 0, 30]) {
  const s = await sticky(2, position), page = s.layout();
  const card = page.objects.find((o) => o.id === page.cards.find((c) => c.entity === 'cover.blind').object);
  // The tile's level fills from the left, between its two keys.
  const at = (share) => s.pixel(card.x1 + 98 + 250 * share, card.y1 + 100);
  const tile = [0.05, 0.6, 0.95].map(at);
  s.touch(card.x1 + 60, card.y1 + 30);
  const panel = [0.05, 0.6, 0.95].map((share) => s.pixel(240, 250 + 250 * share));  // clear of the marks at the left
  const want = [0.05, 0.6, 0.95].map((share) => (share * 100 < 100 - position ? 0 : 255));
  assert.deepEqual(tile, want, `${position} %: the tile's level`);
  assert.deepEqual(panel, want, `${position} %: the card's level, from the top`);
}

console.log('paper: two inks black and white in both looks, still, no brightness; four inks the four greys of the panel as a render shows them, still; one column keeps its controls, the card of a blind fills as its tile; lit unchanged');
