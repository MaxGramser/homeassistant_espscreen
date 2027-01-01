// The Dock under the tiles marks the page on the glass, whoever opened it. A board with PSRAM brings the pages out of
// sight up to date while nobody uses the screen, and one of those can want the Dock in the other look (a player that
// takes its page over). A D1001 then marked three pages at once (2026-12-31): the Dock was made anew for the page out of
// sight. Here one screen keeps its pages and one keeps none, both go the same way, and their Docks show the same.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const NOW = 1789401840, W = 1280, H = 800, CELLS = 25;
const lamp = (page) => ({ entity: `switch.lamp${page}`, name: `Lamp ${page}`, state: 'off', a: {}, slot: page * CELLS, o: {} });
const player = { entity: 'media_player.office', name: 'Office', state: 'playing', slot: 2 * CELLS, o: { size: 'full', takeover: true },
  a: { supported_features: 21437, media_title: 'Midnight Harbour', volume_level: 0.3 },
  x: { pic: 'first', artist: 'Nova Coast', dur: 252, pos: 98, at: NOW } };

function cover(w, h) {
  const stride = Math.ceil(w * 3 / 4) * 4, bytes = Buffer.alloc(54 + stride * h, 10);  // dark all over
  bytes.fill(0, 0, 54);
  bytes.write('BM'); bytes.writeUInt32LE(bytes.length, 2); bytes.writeUInt32LE(54, 10); bytes.writeUInt32LE(40, 14);
  bytes.writeUInt32LE(w, 18); bytes.writeUInt32LE(h, 22); bytes.writeUInt16LE(1, 26); bytes.writeUInt16LE(24, 28);
  return bytes;
}

async function screen(kept) {
  const m = await createFirmware({ board: 'reterminald1001' });
  assert.equal(m._preview_init(W, H, 189, 5, 5), 1);
  m._preview_pictures(1);
  m._preview_keep_pages(kept);
  m.ccall('preview_settings', null, ['string'], [JSON.stringify({ name: 'Hall', firmware: '', online: true, values: { dock_standing: true, swipe_pages: true } })]);
  let ms = 0;
  const wait = (span) => { for (let t = 0; t < span; t += 50) { ms += 50; m._preview_time(ms, NOW + Math.floor(ms / 1000), 7200); m._preview_render(); } };
  const receive = connection(m);
  configure(receive, 'Hall', 4, [lamp(0), lamp(1), player, lamp(3)]);
  wait(6000);
  m._preview_show(2);
  wait(500);
  for (let raw = m.ccall('preview_next_action', 'string', [], []); raw; raw = m.ccall('preview_next_action', 'string', [], [])) {
    const ask = JSON.parse(raw);
    if (!ask.data?.atlas) continue;
    const [[, , w, h]] = JSON.parse(ask.data.atlas);
    receive({ op: 'camera', t: 'live', e: player.entity, u: 'http://firmware-preview.invalid/abcdefghijklmnop.bmp', view: Number(ask.data.view) });
    wait(800);
    const request = JSON.parse(m.ccall('preview_next_image', 'string', [], [])), body = cover(w, h);
    m.HEAPU8.set(body, m._preview_image_buffer(request.id, body.length));
    assert.equal(m._preview_image_ready(request.id, 1), 1);
    wait(1200);
  }
  return {
    wait, show: (page) => { m._preview_show(page); wait(1000); },
    dock: () => { const from = m._preview_frame() + Math.round(H * 0.87) * W * 4; return Buffer.from(m.HEAPU8.subarray(from, m._preview_frame() + W * H * 4)); },
  };
}

const screens = [await screen(4), await screen(0)];
const same = (what) => { const [a, b] = screens.map((s) => s.dock()); assert.ok(a.equals(b), `${what}: the Dock marks another page than the one on the glass`); };
const seen = new Set();
// Between the plain pages: what the player's own page draws under its Dock is not asked here.
for (const [here, to] of [[0, 1], [1, 3], [3, 0]]) {
  for (const s of screens) s.show(here);
  same(`page ${here + 1}`);
  // Over a minute at rest: the pages out of sight are all brought up to date.
  for (const s of screens) s.wait(70000);
  for (const s of screens) s.show(to);
  same(`from page ${here + 1} to ${to + 1}`);
  seen.add(screens[1].dock().toString('base64'));
}
assert.equal(seen.size, 3, 'three pages, three marks');
console.log('the Dock marks the page on the glass: ok');
