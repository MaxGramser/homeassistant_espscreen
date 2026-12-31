// A plugin's own code in the preview (docs/EMULATOR_ARCHITECTURE.md, "Plugins"): the preview probe
// (tests/fixtures/plugins/preview_probe) is built into a module (web/wasm/build_plugin.py), written into the preview's
// file system, linked and started, and the test reads back what only that plugin's code can have drawn: a word of its
// own translations in the screen's language, its option, its data, the ticks it counted, and the card a tap opens.
// Without the module the same tile is the plain card of a screen that lacks the plugin.
// Building a module needs Emscripten: where em++ is not on the PATH (tools/check.sh on a computer without it) the test
// says so and passes; CI's preview job, which has just built the preview with it, runs it whole.
import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { appDrawer } from './app_drawer.mjs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

if (spawnSync('em++', ['--version']).status !== 0) {
  console.log('SKIP a plugin\'s module in the preview: no Emscripten here to build the probe with');
  process.exit(0);
}
const ROOT = fileURLToPath(new URL('../..', import.meta.url));
const work = mkdtempSync(join(tmpdir(), 'preview-probe-'));
const file = join(work, 'preview_probe.wasm');
const built = JSON.parse(execFileSync(process.env.PYTHON || 'python3',
  [join(ROOT, 'web/wasm/build_plugin.py'), join(ROOT, 'tests/fixtures/plugins/preview_probe'), '--out', file],
  { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim().split('\n').pop());
const code = readFileSync(file);
rmSync(work, { recursive: true });

const SHAPE = { width: 480, height: 480, dpi: 170, columns: 3, rows: 3 };
const TILE = { entity: 'plugin:preview_probe.note', name: 'Note', state: 'ok', a: {}, slot: 0,
  o: { size: 'wide', plugin: { word: 'Proef' } }, x: { value: '42' } };

async function screen(withCode, language) {
  const m = await createFirmware();
  if (withCode) {
    m.FS.writeFile('/plugin-preview_probe.wasm', code);
    await m.loadDynamicLibrary('/plugin-preview_probe.wasm', { loadAsync: true, global: true, nodelete: true });
  }
  assert.equal(m._preview_init(SHAPE.width, SHAPE.height, SHAPE.dpi, SHAPE.columns, SHAPE.rows), 1);
  const start = (id) => m.ccall('preview_plugin', 'number', ['string', 'string', 'string'], ['/plugin-preview_probe.wasm', id, language]);
  if (withCode) {
    assert.equal(start('someone_else'), 0, 'a module starts only the plugin it is');
    assert.equal(start('preview_probe'), 1, 'the probe starts');
    assert.equal(start('preview_probe'), 1, 'and starting it again changes nothing');
  }
  m.ccall('preview_language', 'number', ['string'], [language]);
  let ms = 0, epoch = 1789401840;
  const tick = (span = 512) => { for (let t = 0; t < span; t += 64) { ms += 64; m._preview_time(ms, epoch + Math.floor(ms / 1000), 7200); m._preview_render(); } };
  configure(connection(m), 'Probe', 1, [TILE]);
  tick();
  const labels = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.type === 'label').map((o) => o.text);
  const cards = () => JSON.parse(m.ccall('preview_cards', 'string', [], []));
  return { m, tick, labels, cards };
}

// The number the module carries is the preview's own: the two were built from the same headers.
{
  const m = await createFirmware();
  assert.equal(m.ccall('preview_plugin_abi', 'string', [], []), built.abi, 'the module was built for this preview');
  const renderer = JSON.parse(readFileSync(new URL('../src/wasm/renderer.json', import.meta.url)));
  assert.equal(renderer.plugin_abi, built.abi, 'renderer.json names the same number');
}

// Without its code: the plain card of a screen that lacks the plugin, and the frame says no plugin drew it.
{
  const s = await screen(false, 'en');
  const [card] = s.cards();
  assert.equal(card.plugin, false, 'no plugin code drew the card');
  assert.equal(card.slot, 0);
  assert.ok(s.labels().includes('Plugin missing'), `the card says the plugin is missing: ${s.labels().join(' | ')}`);
}

// With its code, in Dutch: the plugin's own line, from its translation, its option and its data, at the card's place.
{
  const s = await screen(true, 'nl');
  const [card] = s.cards();
  assert.equal(card.plugin, true, 'the plugin\'s own code drew the card');
  assert.ok(card.w > SHAPE.width / 2 && card.h > 0 && card.r > 0, 'the card has its box and its corners');
  assert.ok(s.labels().includes('Hallo Proef 42'), `the plugin wrote its own line: ${s.labels().join(' | ')}`);
  assert.ok(!s.labels().includes('Plugin missing'));
  // Once a second while the card is on the glass: the tile counts its ticks in English, the text Dutch lacks.
  s.tick(3200);
  const ticks = s.labels().find((text) => / ticks$/.test(text));
  assert.ok(ticks && parseInt(ticks, 10) >= 2, `the tile was ticked: ${ticks}`);
  // New data for the tile: the line follows without the card being made again.
  // A tap on the tile reaches the plugin's on_tap, which opens its card.
  const x = card.x + Math.floor(card.w / 2), y = card.y + Math.floor(card.h / 2);
  s.tick(250); s.m._preview_touch(x, y, 1); s.tick(120); s.m._preview_touch(x, y, 0); s.tick(600);
  assert.ok(s.labels().includes('Meer van de proef'), `a tap opened the plugin's card: ${s.labels().join(' | ')}`);
}

// A plugin's card over the tiles keeps the page under it where it is, as a card of the screen's own does
// (test_covered_swipe.mjs): up to app 0.4.132 a swipe from a side edge turned the pages behind it.
{
  const m = await createFirmware();
  m.FS.writeFile('/plugin-preview_probe.wasm', code);
  await m.loadDynamicLibrary('/plugin-preview_probe.wasm', { loadAsync: true, global: true, nodelete: true });
  assert.equal(m._preview_init(SHAPE.width, SHAPE.height, SHAPE.dpi, SHAPE.columns, SHAPE.rows), 1);
  assert.equal(m.ccall('preview_plugin', 'number', ['string', 'string', 'string'], ['/plugin-preview_probe.wasm', 'preview_probe', 'en']), 1);
  let ms = 0;
  const tick = (span = 512) => { for (let t = 0; t < span; t += 64) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
  configure(connection(m), 'Swipe', 2, [TILE, { entity: 'switch.garden', name: 'Garden', state: 'off', a: {}, slot: SHAPE.columns * SHAPE.rows, o: {} }]);
  tick(2048);
  const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
  const labels = () => objects().filter((o) => o.type === 'label').map((o) => o.text);
  const swipe = (from) => {
    const at = (step) => (from === 'right' ? SHAPE.width - 2 - step * 25 : 2 + step * 25);
    tick(640); m._preview_touch(at(0), SHAPE.height / 2, 1);
    for (let step = 1; step <= 6; ++step) { tick(64); m._preview_touch(at(step), SHAPE.height / 2, 1); }
    m._preview_touch(at(6), SHAPE.height / 2, 0); tick(768);
  };
  swipe('right');
  assert.ok(labels().includes('Garden'), 'over the tiles a swipe turns the page');
  swipe('left');
  assert.ok(!labels().includes('Garden'), 'and back');
  const card = JSON.parse(m.ccall('preview_cards', 'string', [], []))[0];
  const x = card.x + Math.floor(card.w / 2), y = card.y + Math.floor(card.h / 2);
  tick(640); m._preview_touch(x, y, 1); tick(120); m._preview_touch(x, y, 0); tick(600);
  const opened = labels().filter((text) => /probe/i.test(text));
  assert.ok(opened.length, `the plugin's card is open: ${labels().join(' | ')}`);
  swipe('right');
  assert.ok(!labels().includes('Garden'), 'no page turns behind a plugin\'s card');
  swipe('left');
  assert.ok(labels().some((text) => opened.includes(text)), 'and the card stays open');
}

// A tile that takes the page over (plugin API 0.38, module takeover): it draws to every edge of the glass, the bars take
// the ink that reads on what it drew, and nothing it draws there ever has the finger of the page.
{
  const [W, H] = [480, 480], LIGHT = 170, DARK = 90;
  const m = await createFirmware();
  m.FS.writeFile('/plugin-preview_probe.wasm', code);
  await m.loadDynamicLibrary('/plugin-preview_probe.wasm', { loadAsync: true, global: true, nodelete: true });
  assert.equal(m._preview_init(W, H, SHAPE.dpi, SHAPE.columns, SHAPE.rows), 1);
  assert.equal(m.ccall('preview_plugin', 'number', ['string', 'string', 'string'], ['/plugin-preview_probe.wasm', 'preview_probe', 'en']), 1);
  let ms = 0, sent = 0;
  const tick = (span = 512) => { for (let t = 0; t < span; t += 64) { ms += 64; m._preview_time(ms, 1789401840 + Math.floor(ms / 1000), 7200); m._preview_render(); } };
  const LAMP = { entity: 'switch.garden', name: 'Garden', state: 'off', a: {}, slot: SHAPE.columns * SHAPE.rows, o: {} };
  const show = (ground, takeover = true) => {
    const id = (++sent).toString(16).padStart(16, '0');
    configure(connection(m, id, id), 'Radar', 2, [{ entity: 'plugin:preview_probe.over', name: 'Over', state: 'ok', a: {}, slot: 0,
      o: { size: 'full', ...(takeover ? { takeover: true } : {}), plugin: { ground } }, x: {} }, LAMP]);
    tick(2560);
  };
  // The frame is RGBA, and brightness is all that is asked of it here.
  const at = (x, y) => { const p = m._preview_frame() + (y * W + x) * 4; return Math.round((m.HEAPU8[p] * 3 + m.HEAPU8[p + 1] * 6 + m.HEAPU8[p + 2]) / 10); };
  const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
  const labels = () => objects().filter((o) => o.type === 'label').map((o) => o.text);
  const title = () => objects().find((o) => o.type === 'label' && o.text === 'Radar');
  // The lightest and the darkest of a word's box: its ink is the end the ground is not.
  const ends = (o) => { let low = 255, high = 0; for (let y = o.y1; y <= o.y2; ++y) for (let x = o.x1; x <= o.x2; ++x) { const v = at(x, y); low = Math.min(low, v); high = Math.max(high, v); } return { low, high }; };

  // Switched on for the page that is on the glass: the edges are the plugin's at once, and the page's own when off again.
  show('000000', false);
  const plain = at(2, H / 2);
  show('000000');
  assert.ok(at(2, H / 2) < 8 && plain > LIGHT, 'the drawing reaches the edge without a turn of the page');
  assert.ok(ends(title()).high > LIGHT, 'light words on black');
  show('000000', false);
  assert.equal(at(2, H / 2), plain, 'and is gone when it is switched off');

  // One ink reads: the drawing is left as it is, to the edge of the glass.
  show('FFE000');
  assert.ok(ends(title()).low < DARK, 'dark words on yellow');
  assert.equal(at(W / 2, 1), at(W / 2, H / 2), 'and nothing is laid over the drawing');
  // Neither reads: the drawing goes away into the dark towards both edges, under light words, and stays itself between.
  show('FFFFFF 101010');
  assert.ok(at(20, 2) < DARK && at(20, H - 3) < DARK, 'white goes dark at the top and at the foot');
  assert.ok(at(20, H / 2) > 250, 'the middle is as it was drawn');
  assert.ok(ends(title()).high > LIGHT, 'the words are light');

  // A finger: the page key, a swipe and a tap on the card do what they do on any page, over parts that ask for taps.
  const tap = (x, y) => { tick(640); m._preview_touch(x, y, 1); tick(120); m._preview_touch(x, y, 0); tick(768); };
  tap(W / 2, H / 2);
  assert.ok(labels().includes('1 taps'), 'a tap on the card is the plugin\'s');
  tap(W / 2, 14); tap(3, H / 2);
  assert.ok(labels().includes('1 taps'), 'one beside it is not');
  const chevron = objects().filter((o) => o.type === 'label' && o.icon && o.y1 > H * 0.8).sort((a, b) => b.x1 - a.x1)[0];
  tap((chevron.x1 + chevron.x2) / 2, (chevron.y1 + chevron.y2) / 2);
  assert.ok(labels().includes('Garden'), `the page key turns the page: ${labels().join(' | ')}`);
  assert.ok(at(2, H / 2) === plain && ends(title()).low < DARK, 'the next page has its own ground and ink');
  const drag = (from, step) => { tick(640); m._preview_touch(from, H / 2, 1); for (let i = 1; i <= 6; ++i) { tick(64); m._preview_touch(from + i * step, H / 2, 1); } m._preview_touch(from + 6 * step, H / 2, 0); tick(768); };
  drag(2, 25);
  assert.ok(!labels().includes('Garden') && ends(title()).high > LIGHT, 'a swipe goes back to it, its words light again');
  drag(W - 2, -25);
  assert.ok(labels().includes('Garden'), 'and a swipe over it goes on');
}

// The frame says which cards look different (preview_cards' `n`), so the editor copies a card only when it changed:
// a card the plugin ticks counts on, a card whose state came in counts once, and the cards beside them stay as they were.
{
  const m = await createFirmware();
  m.FS.writeFile('/plugin-preview_probe.wasm', code);
  await m.loadDynamicLibrary('/plugin-preview_probe.wasm', { loadAsync: true, global: true, nodelete: true });
  assert.equal(m._preview_init(SHAPE.width, SHAPE.height, SHAPE.dpi, SHAPE.columns, SHAPE.rows), 1);
  assert.equal(m.ccall('preview_plugin', 'number', ['string', 'string', 'string'], ['/plugin-preview_probe.wasm', 'preview_probe', 'en']), 1);
  let ms = 0;
  // The same minute throughout: the top bar's clock stays as it is, so only the cards can change the frame.
  const tick = (span = 512) => { for (let t = 0; t < span; t += 64) { ms += 64; m._preview_time(ms, 1789401840 + Math.floor(ms / 1000) % 50, 7200); m._preview_render(); } };
  const lamp = (name, slot) => ({ entity: `light.${name}`, name, state: 'off', a: { supported_color_modes: ['onoff'] }, slot, o: {} });
  const receive = connection(m);
  configure(receive, 'Counts', 1, [TILE, lamp('desk', 3), lamp('shelf', 4)]);
  tick(2048);
  const counts = () => Object.fromEntries(JSON.parse(m.ccall('preview_cards', 'string', [], [])).map((card) => [card.slot, card.n]));
  const first = counts();
  assert.ok(first[0] > 0 && first[3] > 0 && first[4] > 0, `every card on the glass was drawn: ${JSON.stringify(first)}`);
  // Two seconds go by: the plugin's tile counts its ticks, the lamps stand still.
  tick(2048);
  const later = counts();
  assert.ok(later[0] > first[0], 'the card the plugin ticks was drawn again');
  assert.deepEqual([later[3], later[4]], [first[3], first[4]], 'the cards nothing happened to were not');
  // One lamp goes on: its card alone changed.
  receive({ op: 'state', i: 1, entity: 'light.desk', name: 'desk', state: 'on', a: { supported_color_modes: ['onoff'] } });
  tick(256);
  const lit = counts();
  assert.ok(lit[3] > later[3], 'the card whose state came in was drawn again');
  assert.equal(lit[4], later[4], 'and the lamp beside it was not');
}
// A glass on which nothing happens says so: no card's count moves, whatever number of frames go by.
{
  const m = await createFirmware();
  assert.equal(m._preview_init(SHAPE.width, SHAPE.height, SHAPE.dpi, SHAPE.columns, SHAPE.rows), 1);
  let ms = 0;
  const tick = (span = 512) => { for (let t = 0; t < span; t += 64) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
  const lamp = (name, slot) => ({ entity: `light.${name}`, name, state: 'off', a: { supported_color_modes: ['onoff'] }, slot, o: {} });
  configure(connection(m), 'Still', 1, [lamp('desk', 0), lamp('shelf', 1)]);
  tick(2048);
  const read = () => m.ccall('preview_cards', 'string', [], []);
  const before = read();
  tick(4096);
  assert.equal(read(), before, 'nothing changed, so nothing is to be copied');
}

// What the plugin is wired to (plugin_wiring.py, host_include/host_entities.h): its to_code handed it an entity of each
// kind, which start as on a screen, take the values the app sends in the order the module names them, and keep what the
// plugin set itself. Its question goes out and the answer comes in as on a screen.
{
  const s = await screen(true, 'en');
  const receive = connection(s.m, '3333333333333333', '4444444444444444');
  configure(receive, 'Wired', 1, [{ entity: 'plugin:preview_probe.wired', name: 'Wired', state: 'ok', a: {}, slot: 0, o: { size: 'wide' } }]);
  s.tick();
  const line = () => s.labels().filter((text) => /^(message|days|door|bar|ahead|color|said|answer) /.test(text)).map((text) => text.split(' ').slice(1).join(' ')).join('|');
  assert.ok(s.labels().includes('calendar calendar.not_chosen'), 'a plain value of plugin.yaml too, by its default');
  assert.equal(line(), 'none|none|none|yes|2|Green|set up|unasked', 'every entity starts as on a screen');
  assert.deepEqual(built.reads, [
    { kind: 'text_sensor', entity: '${CALENDAR}', default: 'calendar.not_chosen', attribute: 'message' },
    { kind: 'sensor', entity: 'sensor.days', default: 'sensor.days' },
    { kind: 'binary_sensor', entity: 'binary_sensor.door', default: 'binary_sensor.door' },
    { kind: 'text_sensor' },
    { kind: 'switch', own: 'probe_in_bar' }, { kind: 'number', own: 'probe_days_ahead' }, { kind: 'select', own: 'probe_color' },
  ], 'and the module says where the value of each comes from');
  const say = (...v) => { receive({ op: 'plugin', p: 'preview_probe:in', m: { v } }); s.tick(64); };
  say('Paper', '4', 'on', null, 'off', '5', 'Blue');
  assert.equal(line(), 'Paper|4|open|no|5|Blue|set up|unasked', 'the values of the screen');
  // A text a kind cannot read changes nothing; no value any more is how the entity began.
  say('Glass', '4', 'ajar', null, null, 'many', 'Purple');
  assert.equal(line(), 'Glass|4|open|yes|5|Blue|set up|unasked');
  say(null, null, null, null, null, null, null);
  assert.equal(line(), 'none|none|none|yes|2|Green|set up|unasked');
  let asked = null;
  for (let next; (next = s.m.ccall('preview_next_action', 'string', [], []));) {
    const request = JSON.parse(next);
    if (request.service === 'esphome.screen_plugin') asked = request.data;
  }
  assert.equal(asked?.plugin, 'preview_probe', 'its question went out');
  const body = JSON.parse(asked.body);
  assert.deepEqual([body.ask, body.data.entity_id], ['call_service:calendar.get_events', 'calendar.not_chosen']);
  receive({ op: 'plugin', p: 'preview_probe', m: { re: body.re, ok: true, result: { first: 'Friday' } } });
  s.tick(64);
  assert.ok(line().endsWith('|Friday'), `and the answer came in: ${line()}`);
}
// The editor looks at a page for a moment and keeps what it sees: a plugin's card has had its tick by then, on a page
// that just came and after a message for the plugin, without a second going by.
{
  const s = await screen(true, 'en');
  const receive = connection(s.m, '5555555555555555', '6666666666666666');
  const wired = { entity: 'plugin:preview_probe.wired', name: 'Wired', state: 'ok', a: {}, o: { size: 'wide' } };
  configure(receive, 'Pages', 2, [{ ...wired, slot: 0 }, { ...wired, slot: 9 }]);
  s.tick(64);
  receive({ op: 'plugin', p: 'preview_probe:in', m: { v: ['Paper'] } });
  const passes = () => { s.m._preview_render(); s.m._preview_render(); };
  passes();
  assert.ok(s.labels().includes('message Paper'), 'the card on the glass');
  assert.equal(s.m._preview_show(1), 1); passes();
  receive({ op: 'plugin', p: 'preview_probe:in', m: { v: ['Glass'] } }); passes();
  assert.equal(s.m._preview_show(0), 1); passes();
  assert.ok(s.labels().includes('message Glass'), `the card of a page that comes back: ${s.labels().join(' | ')}`);
}

// In a language the plugin has no translation for, it speaks English, as a screen built in that language.
{
  const s = await screen(true, 'fr');
  assert.ok(s.labels().includes('Hello Proef 42'), `English where the plugin lacks the language: ${s.labels().join(' | ')}`);
}
// The app draws it as well, for a browser that cannot (screen_manager/app/drawer/draw.mjs): the same module under Node, which
// gets its code once. Without it the same tile is the plain card there too.
{
  const app = appDrawer(), revision = '0000000000000abc';
  const packets = [{ op: 'begin', title: 'Probe', pages: 1, tiles: 1, home: 0, keepalive: 60 }, { op: 'page', p: 0, id: '0'.repeat(15) + '1', title: '', home_control: false, excluded: false, items: [] }, { op: 'tile', i: 0, ...TILE }, { op: 'commit' }];
  const asked = (plugins) => app.ask({ glass: { ...SHAPE, inks: 0, pictures: true, dark: false, profile: 'guition' }, language: 'nl', settings: { name: 'Hall', values: {} }, plugins,
    bundle: { revision, configuration: packets, values: [] }, have: [0] });
  const plain = (await asked([])).pages[0], own = (await asked([{ id: 'preview_probe', key: 'probe@1', module: code.toString('base64') }])).pages[0];
  assert.deepEqual([plain.cards[0].plugin, own.cards[0].plugin], [false, true], 'its own code draws the card in the app');
  assert.notEqual(own.looks, plain.looks);
  assert.equal((await asked([{ id: 'preview_probe', key: 'probe@1' }])).pages[0].cards[0].plugin, true, 'its code is sent once');
  // What it asks, the app answers. The question is out as long as nobody did: its card waits, and it is handed to the first who
  // answers, also when another layout came meanwhile. One that was dropped left a rain forecast empty for minutes (2026-12-15).
  const wired = (revision, more) => app.ask({ glass: { ...SHAPE, inks: 0, pictures: true, dark: false, profile: 'guition' }, language: 'en', settings: { name: 'Hall', values: {} },
    plugins: [{ id: 'preview_probe', key: 'probe@1', module: code.toString('base64') }], have: [0], ...more,
    bundle: { revision, configuration: [...packets.slice(0, 2), { op: 'tile', i: 0, entity: 'plugin:preview_probe.wired', name: 'Wired', state: 'ok', a: {}, slot: 0, o: { size: 'wide' } }, { op: 'commit' }], values: [] } });
  const first = await wired('0000000000000a01');
  assert.deepEqual([first.pages[0].cards[0].wait, first.asks], [true, []], 'its card waits, and nobody who only looks is handed the question');
  const stands = await wired('0000000000000a02', { only: 0, stay: true });
  assert.deepEqual(stands.asks.map(({ service, data }) => [service, data.plugin, JSON.parse(data.body).ask]), [['esphome.screen_plugin', 'preview_probe', 'call_service:calendar.get_events']]);
  assert.equal(stands.pages[0].cards[0].wait, true);
  const [{ to }] = stands.asks, answer = { op: 'plugin', p: 'preview_probe', m: { re: JSON.parse(stands.asks[0].data.body).re, ok: true, result: { first: 'Friday' } } };
  // However long the answer takes, and whatever another firmware (another language) is asked meanwhile.
  assert.equal((await wired('0000000000000a02', { only: 0, stay: true })).pages[0].cards[0].wait, true, 'the answer is still on its way');
  assert.equal((await wired('0000000000000a02', { packets: [{ to: 'somebody else', packet: answer }] })).pages[0].cards[0].wait, true);
  await asked([{ id: 'preview_probe', key: 'probe@1' }]);
  // By then there may be another layout again, and a question about another firmware brings it: the answer is the plugin's.
  await app.ask({ glass: { ...SHAPE, inks: 0, pictures: true, dark: false, profile: 'guition' }, language: 'nl', settings: { name: 'Hall', values: {} }, plugins: [{ id: 'preview_probe', key: 'probe@1' }], have: [0],
    bundle: { revision, configuration: packets, values: [] }, packets: [{ to, packet: answer }] });
  const answered = await wired('0000000000000a03');
  assert.ok(!answered.pages[0].cards[0].wait, 'answered, it waits no more');
  assert.notEqual(answered.pages[0].looks, stands.pages[0].looks, 'and shows what it was told');
  assert.equal(await app.end(), 0);
}
console.log(`PASS a plugin's module in the preview: ${built.id} ${built.version} (${code.length} bytes), its own line, its ticks, its card, the plain card without it, and a count per card that moves only when that card changed`);
