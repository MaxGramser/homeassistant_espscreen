// The app draws what the browser draws (docs/EMULATOR_ARCHITECTURE.md, "Who draws"). The same layouts, handed to the
// firmware as a browser's preview hands them and to the app's drawer (screen_manager/app/drawer/draw.mjs, its own process, as
// the app starts it), have to come out the same to the pixel, with the same cards in the same places. So a change of the way
// the editor talks with its firmware that the drawer does not follow fails here, and never reaches a tablet.
//
// The drawer reads the files of the editor's build, packed, as static/drawer.json names them (web/vite.config.ts
// packedFirmware). Here they are laid out for it from web/src/wasm, the preview that stands there now: the job that rebuilds
// the preview runs this before the editor is built on it. The build's own files are drawn with in tests/test_face_drawer.py.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, realpathSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { createInterface } from 'node:readline';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gzipSync, inflateSync } from 'node:zlib';
import createFirmware, { profileOf } from './firmware.mjs';
import { connection } from './test_protocol.mjs';

const here = dirname(fileURLToPath(import.meta.url)), script = join(here, '../../screen_manager/app/drawer/draw.mjs'), wasm = join(here, '../src/wasm');
const built = realpathSync(mkdtempSync(join(tmpdir(), 'app-draws-')));
mkdirSync(join(built, 'assets'));
const packed = (from, name) => { writeFileSync(join(built, 'assets', name), gzipSync(readFileSync(join(wasm, from)), { level: 1 })); return `assets/${name}`; };
const { profiles } = JSON.parse(readFileSync(join(wasm, 'renderer.json'), 'utf8'));
writeFileSync(join(built, 'drawer.json'), JSON.stringify({
  firmware: Object.fromEntries(Object.entries({ full: 'firmware_preview', lite: 'firmware_preview_lite' }).map(([tier, name]) => [tier, { binary: packed(`${name}.wasm`, `${name}.bin`), script: packed(`${name}.js`, `${name}-script.bin`) }])),
  fonts: Object.fromEntries(profiles.map(({ key }) => [key, packed(`fonts/${key}.bin`, `fonts-${key}.bin`)])), profiles }));
process.on('exit', () => rmSync(built, { recursive: true, force: true }));
const drawer = spawn(process.execPath, ['--permission', `--allow-fs-read=${built}/*`, `--allow-fs-read=${dirname(script)}/*`, script, built], { stdio: ['pipe', 'pipe', 'inherit'], env: {} });
const answers = createInterface({ input: drawer.stdout })[Symbol.asyncIterator]();
let count = 0;
async function ask(question) {
  drawer.stdin.write(`${JSON.stringify({ ...question, id: ++count })}\n`);
  const { value, done } = await answers.next();
  assert.ok(!done, 'the drawer is there');
  const answer = JSON.parse(value);
  assert.equal(answer.id, count);
  assert.equal(answer.error, undefined);
  return answer;
}
/** The pixels of a PNG the drawer made: one IDAT, no filter, three bytes a pixel. */
function pixelsOf(png, width, height) {
  const body = Buffer.from(png, 'base64');
  assert.deepEqual([body.readUInt32BE(16), body.readUInt32BE(20)], [width, height]);
  const at = body.indexOf('IDAT'), raw = inflateSync(body.subarray(at + 4, at + 4 + body.readUInt32BE(at - 4)));
  return Buffer.concat(Array.from({ length: height }, (_, y) => raw.subarray(y * (width * 3 + 1) + 1, (y + 1) * (width * 3 + 1))));
}

const tiles = (cells) => [
  { entity: 'light.lamp', name: 'Lamp', state: 'on', a: { brightness: 140, supported_color_modes: ['brightness'], color_mode: 'brightness' }, slot: 0 },
  { entity: 'switch.long', name: 'A name that is far too long for the card it stands on', state: 'off', a: {}, slot: 1 },
  { entity: 'climate.room', name: 'Room', state: 'heat', a: { temperature: 20, current_temperature: 19.5, hvac_modes: ['off', 'heat'], min_temp: 7, max_temp: 30, supported_features: 1 }, slot: cells },
  { entity: 'cover.blind', name: 'Blind', state: 'open', a: { current_position: 60, supported_features: 15, device_class: 'blind' }, slot: cells + 1 },
  { entity: 'sensor.power', name: 'Power', state: '412', a: { unit_of_measurement: 'W', device_class: 'power' }, slot: cells + 2 },
].map((tile, i) => ({ ...tile, i, op: 'tile', o: {} }));
const configuration = (cells) => [
  { op: 'begin', title: 'Hall', pages: 2, tiles: 5, home: 0, keepalive: 60 },
  ...[0, 1].map((p) => ({ op: 'page', p, id: String(p + 1).padStart(16, '0'), title: '', home_control: false, excluded: false, items: [] })),
  ...tiles(cells), { op: 'commit' }];

// A board of every kind: a colour glass, a large one, one of the lite tier, one that draws no pictures and one of ink.
const GLASSES = [['guition', 480, 480, 170, 2, 3, 0], ['jc8012p4a1', 1280, 800, 149, 5, 5, 0], ['cyd', 320, 240, 143, 2, 3, 0], ['reterminalsticky', 480, 800, 235, 1, 4, 4]];
for (const [board, width, height, dpi, columns, rows, inks] of GLASSES) for (const dark of [false, true]) {
  if (inks && dark) continue;
  const cells = columns * rows, profile = profileOf(board, dpi), revision = '00000000000000' + (dark ? 'd' : 'a') + String(inks);
  const values = [{ op: 'state', i: 1, entity: 'switch.long', name: 'A name that is far too long for the card it stands on', state: 'on', a: {} }];
  // As a browser's preview (web/src/components/FirmwarePreview.vue).
  const m = await createFirmware({ board });
  m._preview_inks(inks);
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1, board);
  m._preview_pictures(board === 'cyd' ? 0 : 1);
  m.ccall('preview_language', 'number', ['string'], ['nl']);
  m._preview_dark(dark ? 1 : 0);
  m.ccall('preview_settings', null, ['string'], [JSON.stringify({ name: 'Hall', firmware: '', online: true, values: {} })]);
  m._preview_still(1);
  let ms = 1000;
  const step = () => { m._preview_time(ms += 20, Math.floor(Date.now() / 1000), 0); m._preview_render(); };
  step();
  const receive = connection(m, '1111111111111111', revision.padStart(16, '0'));
  for (const packet of [...configuration(cells), ...values]) receive(packet);
  const mine = [0, 1].map((page) => {
    m._preview_show(page);
    for (let i = 0; i < 3; i++) step();
    const from = m._preview_frame(), frame = Buffer.from(m.HEAPU8.subarray(from, from + width * height * 4)), three = Buffer.alloc(width * height * 3);
    for (let i = 0, to = 0; i < frame.length; i += 4) { three[to++] = frame[i]; three[to++] = frame[i + 1]; three[to++] = frame[i + 2]; }
    return { three, cards: JSON.parse(m.ccall('preview_cards', 'string', [], [])), glass: m._preview_glass() };
  });
  const question = { glass: { width, height, dpi, columns, rows, inks, pictures: board !== 'cyd', dark, profile }, language: 'nl', settings: { name: 'Hall', values: {} },
    plugins: [], bundle: { revision: revision.padStart(16, '0'), configuration: configuration(cells), values }, have: [0, 0] };
  const { pages } = await ask(question);
  assert.equal(pages.length, 2);
  pages.forEach((page, at) => {
    const where = `${board}${dark ? ' dark' : ''}, page ${at + 1}`, theirs = pixelsOf(page.png, width, height);
    const off = theirs.findIndex((byte, i) => byte !== mine[at].three[i]);
    assert.equal(off, -1, `${where}: the same to the pixel (first at ${Math.floor(off / 3) % width}, ${Math.floor(off / 3 / width)})`);
    const places = (cards) => cards.map(({ slot, x, y, w, h, r, icon, name }) => ({ slot, x, y, w, h, r, icon, name }));
    assert.deepEqual(places(page.cards), places(mine[at].cards), `${where}: the same cards`);
    assert.equal(page.glass, mine[at].glass, `${where}: the same page around them`);
    assert.ok(page.cards.every((card) => !('moves' in card)), `${where}: nothing in a picture moves`);
  });
  // Asked again with what it has: the same pages, and no picture a second time.
  const again = await ask({ ...question, have: pages.map((page) => page.looks) });
  assert.deepEqual(again.pages.map((page) => [page.looks, 'png' in page]), pages.map((page) => [page.looks, false]), `${board}: nothing is sent twice`);
}
// A card's own picture. What the firmware asks for while nobody answers (a page that is only looked at) stays with it until
// somebody does (`stay`): taken and not answered, it would be asked again only after ten seconds, and a map in the library
// said that it had no picture (2026-12-15).
{
  const camera = { op: 'tile', i: 0, entity: 'camera.door', name: 'Door', state: 'idle', a: {}, slot: 0, o: { display: 'live', size: 'wide' } }, revision = '00000000000000c1';
  const question = { glass: { width: 480, height: 480, dpi: 170, columns: 2, rows: 3, inks: 0, pictures: true, dark: false, profile: 'guition' }, language: 'en', settings: { name: 'Hall', values: {} }, plugins: [],
    bundle: { revision, configuration: [{ op: 'begin', title: 'Hall', pages: 2, tiles: 1, home: 0, keepalive: 60 },
      ...[0, 1].map((p) => ({ op: 'page', p, id: String(p + 1).padStart(16, '0'), title: '', home_control: false, excluded: false, items: [] })), camera, { op: 'commit' }], values: [] }, have: [0, 0] };
  for (let look = 0; look < 3; look++) {
    const quick = await ask(question);
    assert.ok(quick.pages[0].cards[0].wait, 'the camera waits for its picture');
    assert.deepEqual([quick.asks, quick.images], [[], []], 'nothing is handed to who does not answer');
  }
  const patient = await ask({ ...question, only: 0, stay: true });
  assert.equal(patient.pages.length, 1);
  assert.deepEqual(patient.asks.map((asked) => asked.service), ['esphome.screen_camera'], 'at once, and once');
  assert.match(patient.asks[0].data.session, /^[0-9a-f]{16}$/);
  // Another layout: what was asked for the one before is gone with it.
  const other = await ask({ ...question, bundle: { ...question.bundle, revision: '00000000000000c2', configuration: question.bundle.configuration.filter((packet) => packet.op !== 'tile').map((packet) => (packet.op === 'begin' ? { ...packet, tiles: 0 } : packet)) }, only: 0, stay: true });
  assert.deepEqual([other.asks, other.pages[0].cards], [[], []]);
}
drawer.stdin.end();
assert.equal(await new Promise((ended) => { drawer.on('exit', ended); }), 0, 'it goes when the app goes');
console.log('the app draws: the same pages as a browser, to the pixel, on every kind of glass');
