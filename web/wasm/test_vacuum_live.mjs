// What moves of a robot vacuum (docs/VACUUM.md), by the firmware itself with a finger of software: a start that says so
// from the tap, the floor it is dragged over, its place on its own map on a tile and on the open card, and that nothing of
// it runs where nobody looks or on a picture the editor takes. And what a board with 4 MB of flash gets of it: the words.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const NOW = 1789401840, FULL = 4 | 8 | 16 | 32 | 512 | 4096 | 8192 | 16384;
const robot = (controls, vc, state = 'docked') => ({ entity: 'vacuum.robot', name: 'Robot', state, slot: 0, o: { size: 'square', controls },
  a: { supported_features: FULL }, x: { bat: 76, ...(vc ? { vc } : {}) } });
async function screen(tiles, { width = 480, height = 480, dpi = 170, columns = 2, rows = 3, board } = {}) {
  const m = await createFirmware(board ? { board } : undefined);
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1);
  let ms = 0;
  const actions = [], pictures = [];
  const receive = connection(m);
  const tick = (n, step = 33) => { for (let i = 0; i < n; i++) {
    ms += step; m._preview_time(ms, NOW, 3600); m._preview_render();
    for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) { const found = JSON.parse(a); (found.service === 'esphome.screen_camera' ? pictures : actions).push(found); }
  } };
  configure(receive, 'Home', 1, tiles);
  tick(40);
  const said = (state, vc) => { const t = tiles[0]; receive({ op: 'state', i: 0, entity: t.entity, name: t.name, state, a: t.a, x: { ...t.x, ...(vc ? { vc } : {}) } }); };
  const at = (x, y) => receive({ op: 'robot', e: 'vacuum.robot', at: [x, y, 1970] });
  const touch = (x, y, down) => m._preview_touch(Math.round(x), Math.round(y), down);
  const drag = (a, b) => { touch(...a, 1); tick(4); for (let i = 1; i <= 16; i++) { touch(a[0] + (b[0] - a[0]) * i / 16, a[1] + (b[1] - a[1]) * i / 16, 1); tick(1); } tick(8); touch(...b, 0); tick(4); };
  const frame = () => { const p = m._preview_frame(); return new Uint8Array(m.HEAPU8.subarray(p, p + width * height * 4)).slice(); };
  const texts = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.map((o) => o.text).filter(Boolean);
  const services = () => actions.splice(0).map((a) => a.service);
  // A plain picture for what the screen asks.
  const picture = (kind, w, h) => {
    receive({ op: 'camera', t: kind, e: 'vacuum.robot', u: 'http://firmware-preview.invalid/abcdefghijklmnop.bmp', view: Number(pictures.at(-1).data.view) });
    tick(30);
    const asked = JSON.parse(m.ccall('preview_next_image', 'string', [], [])), stride = Math.ceil(w * 3 / 4) * 4, b = Buffer.alloc(54 + stride * h, 0xD0);
    b.fill(0, 0, 54); b.write('BM'); b.writeUInt32LE(b.length, 2); b.writeUInt32LE(54, 10); b.writeUInt32LE(40, 14); b.writeUInt32LE(w, 18); b.writeUInt32LE(h, 22);
    b.writeUInt16LE(1, 26); b.writeUInt16LE(24, 28);
    m.HEAPU8.set(b, m._preview_image_buffer(asked.id, b.length)); assert.equal(m._preview_image_ready(asked.id, 1), 1); tick(20);
  };
  return { m, actions, receive, tick, said, at, touch, drag, frame, texts, services, pictures, picture, width };
}
// Where two frames differ: the box, or null.
function changed(a, b, width, box) {
  let x0 = 1e9, y0 = 1e9, x1 = -1, y1 = -1;
  for (let i = 0; i < a.length; i += 4) if (a[i] !== b[i] || a[i + 1] !== b[i + 1] || a[i + 2] !== b[i + 2]) {
    const x = (i / 4) % width, y = Math.floor(i / 4 / width);
    if (box && (x < box[0] || y < box[1] || x > box[2] || y > box[3])) continue;
    x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y);
  }
  return x1 < 0 ? null : [x0, y0, x1, y1];
}
const ground = [16, 56, 463, 244];  // the tile's ground on a 4-inch

// ---- The floor: dragged out it starts, dragged back it goes home, and the tile says so at once ----
{
  const s = await screen([robot('floor')]);
  const still = s.frame();
  s.tick(30);
  assert.equal(changed(still, s.frame(), 480), null, 'in its dock nothing is drawn');
  s.drag([50, 150], [250, 165]);
  assert.deepEqual(s.services(), ['vacuum.start'], 'out of its dock it starts, once');
  const waits = s.frame();
  s.tick(20);
  assert.ok(changed(waits, s.frame(), 480, ground), 'its light breathes while it starts');
  s.said('cleaning'); s.tick(120);
  const drives = s.frame();
  s.tick(6);
  const moved = changed(drives, s.frame(), 480, ground);
  assert.ok(moved && moved[2] - moved[0] < 120 && moved[3] - moved[1] < 120, `it drives, and only its own place is drawn: ${moved}`);
  s.said('paused'); s.tick(60);
  const stands = s.frame();
  s.tick(40);
  assert.equal(changed(stands, s.frame(), 480, ground), null, 'paused it stands and nothing is drawn');
  // A finger that only taps beside it does what a tap on every robot does: standing still it goes on.
  s.touch(430, 90, 1); s.tick(3); s.touch(430, 90, 0); s.tick(20);
  assert.deepEqual(s.services(), ['vacuum.start']);
  // Held, it opens the card.
  s.touch(430, 90, 1); s.tick(80); s.touch(430, 90, 0); s.tick(20);
  assert.ok(s.texts().length > 4, 'its card is open');
  assert.deepEqual(s.services(), []);
}
{
  const s = await screen([robot('floor', undefined, 'cleaning')]);
  // Wherever it is on its lanes, a finger that brings it to its dock sends it home: look for it along the first lanes.
  s.said('docked'); s.tick(400);
  s.drag([50, 150], [260, 150]); s.services();
  s.said('cleaning'); s.tick(1);
  s.drag([258, 150], [50, 150]);
  assert.deepEqual(s.services(), ['vacuum.return_to_base'], 'back at its dock it goes home');
}
// ---- A start without a floor: the keys' tile and the small one say it too ----
{
  const s = await screen([{ ...robot('buttons'), o: { size: 'wide', controls: 'buttons' } }]);
  assert.ok(s.texts().some((t) => /Docked/.test(t)));
  const play = JSON.parse(s.m.ccall('preview_layout', 'string', [], [])).objects.find((o) => o.text === '\u{f040a}');
  s.touch((play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, 1); s.tick(3); s.touch((play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, 0); s.tick(6);
  assert.deepEqual(s.services(), ['vacuum.start']);
  assert.ok(s.texts().some((t) => t.startsWith('Starting')), 'from the tap it says that it starts');
  s.said('docked'); s.tick(60);
  assert.ok(s.texts().some((t) => t.startsWith('Starting')), 'the same state again is no answer');
  s.said('cleaning'); s.tick(10);
  assert.ok(!s.texts().some((t) => t.startsWith('Starting')));
  // Nothing came of it: the tile says so, and what Home Assistant says once it says anything.
  const u = await screen([{ ...robot('buttons'), o: { size: 'wide', controls: 'buttons' } }]);
  u.touch((play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, 1); u.tick(3); u.touch((play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, 0); u.tick(6);
  assert.ok(u.texts().some((t) => t.startsWith('Starting')));
  u.tick(320, 200);
  assert.ok(u.texts().includes('No response'), 'it gives up');
}
// ---- On its own map ----
const VC = { map: { e: 'image.map', m: '1' }, rooms: [], rt: [], at: [7000, 1500, 1970] };
{
  const s = await screen([robot('map', VC)]);
  assert.ok(s.pictures.length, 'the map is asked for');
  const before = s.frame();
  s.said('cleaning', VC); s.tick(60);
  s.at(4000, 5000); s.tick(10);
  const halfway = s.frame();
  s.tick(150);
  const there = s.frame();
  assert.ok(changed(before, halfway, 480, ground) && changed(halfway, there, 480, ground), 'it drives to the place it is said to be at');
  s.tick(1);
  const rests = s.frame();
  s.tick(60);
  const only = changed(rests, s.frame(), 480, ground);
  // What still changes is the robot's eye and the waves that go out from it (map_robot::REACH of its radius): a box
  // around where it stands, never a lane that grows.
  assert.ok(!only || (only[2] - only[0] < 160 && only[3] - only[1] < 160), 'and not past it: only its own eye turns and its waves go out');
  // The lane it left stays when the tile is made again.
  s.said('docked', { ...VC, at: [4000, 5000, 1970] }); s.tick(90);
  const lane = s.frame();
  s.said('docked', { ...VC, at: [4000, 5000, 1970] }); s.tick(30);
  assert.equal(changed(lane, s.frame(), 480, ground), null);
  // The editor's picture of it holds still.
  s.said('cleaning', VC); s.tick(30);
  s.m._preview_still(1); s.tick(5);
  const held = s.frame();
  s.tick(60);
  assert.equal(changed(held, s.frame(), 480), null, 'held, the same picture each time');
}
// ---- It cleans and does not say where yet: it turns small rounds on its spot, and drives off from there ----
{
  const s = await screen([robot('map', VC)]);
  s.tick(60);
  const docked = s.frame();
  s.tick(40);
  assert.equal(changed(docked, s.frame(), 480, ground), null, 'in its dock it stands');
  s.said('cleaning', VC); s.tick(60);
  const one = s.frame();
  s.tick(40);
  const turns = changed(one, s.frame(), 480, ground);
  assert.ok(turns && turns[2] - turns[0] < 160 && turns[3] - turns[1] < 160 && turns[2] - turns[0] > 10, `it moves where it stands, and only there (its rounds and its waves): ${turns}`);
  s.at(4000, 5000); s.tick(60);
  const drives = changed(one, s.frame(), 480, ground);
  const mid = (b) => [(b[0] + b[2]) / 2, (b[1] + b[3]) / 2], [ax, ay] = mid(turns), [bx, by] = mid(drives);
  assert.ok(Math.hypot(bx - ax, by - ay) > 30, `its first place, and it drives there: ${turns} to ${drives}`);
  // Called back before it said anything, it stands where it stood.
  const u = await screen([robot('map', VC)]);
  u.tick(60); u.said('cleaning', VC); u.tick(60); u.said('docked', VC); u.tick(150);
  const back = u.frame();
  u.tick(40);
  assert.equal(changed(back, u.frame(), 480, ground), null, 'and then nothing is drawn');
}
// ---- A jump nobody saw leaves no lane, on the page as it stands and on one that is made again ----
{
  const s = await screen([robot('map', VC, 'cleaning')]);
  s.at(6900, 1500); s.tick(90);
  const before = s.frame();
  s.said('cleaning', { ...VC, at: [1500, 8000, 1970] }); s.at(1600, 8000); s.tick(120);
  const middle = [170, 128, 262, 176];  // halfway the way between the two, past the waves round where it stood
  assert.equal(changed(before, s.frame(), 480, middle), null, 'no line across the house');
  s.said('paused', { ...VC, at: [1600, 8000, 1970] }); s.tick(60);
  assert.equal(changed(before, s.frame(), 480, middle), null);
}
// ---- The lane of the run from the robot's own map: what this screen did not see ----
{
  const s = await screen([robot('map', VC, 'cleaning')]);
  s.tick(60);
  const before = s.frame(), num = (v) => { let o = ''; while (v >= 32) { o += String.fromCharCode(63 + ((v & 31) | 32)); v >>= 5; } return o + String.fromCharCode(63 + v); };
  // Row 40 of a grid of 100 by 51, its cells 20 to 49.
  s.receive({ op: 'robot', e: 'vacuum.robot', at: [7000, 1500, 1970, 340], w: [100, 51, 1], l: num(4020) + num(30) }); s.tick(10);
  const lane = changed(before, s.frame(), 480, [16, 170, 463, 244]);
  assert.ok(lane && lane[2] - lane[0] > 90 && lane[2] - lane[0] < 160 && lane[3] - lane[1] < 24, `the lane it did not see: ${lane}`);
  const there = s.frame();
  s.receive({ op: 'state', i: 0, entity: 'vacuum.robot', name: 'Robot', state: 'cleaning', a: { supported_features: FULL }, x: { bat: 70, vc: { ...VC, at: [7000, 1500, 1970, 340] } } }); s.tick(10);
  assert.equal(changed(there, s.frame(), 480, [16, 190, 463, 210]), null, 'and it stays');
}
// ---- It says that its map is looked at, while it drives and not more often than needed ----
{
  const s = await screen([robot('map', VC)]);
  const looks = () => s.actions.splice(0).filter((a) => a.service === 'esphome.screen_robot');
  s.tick(90);
  assert.equal(looks().length, 0, 'nothing in its dock');
  s.said('cleaning', VC); s.tick(60);
  const first = looks();
  assert.equal(first.length, 1); assert.equal(first[0].data.entity, 'vacuum.robot');
  s.tick(1000);
  assert.ok([1, 2].includes(looks().length), 'each twenty seconds');
}
// ---- And on the card a tap opens ----
{
  const s = await screen([robot('map', VC, 'cleaning')], { width: 1280, height: 800, dpi: 149, columns: 5, rows: 4 });
  s.m._preview_card(0); s.tick(60);
  const ask = s.pictures.at(-1).data.vmap;
  assert.match(ask, /^\d+x\d+$/, 'the card asks its map');
  const [w, h] = ask.split('x').map(Number);
  const empty = s.frame();
  s.picture('vmap', w, h);
  const shown = s.frame(), box = changed(empty, shown, 1280);
  assert.ok(box && box[2] - box[0] > w * 0.8, 'the map is on the card');
  s.at(3000, 6000); s.tick(120);
  const moved = changed(shown, s.frame(), 1280, box);
  assert.ok(moved && moved[2] - moved[0] > w * 0.2, `the robot drives over the card's map: ${moved}`);
}
// ---- A board with 4 MB of flash says so too, and draws none of it ----
{
  const s = await screen([{ ...robot('buttons'), o: { size: 'wide', controls: 'buttons' } }], { width: 320, height: 240, dpi: 143, board: 'cyd' });
  const play = JSON.parse(s.m.ccall('preview_layout', 'string', [], [])).objects.find((o) => o.text === '\u{f040a}');
  if (play) { s.touch((play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, 1); s.tick(3); s.touch((play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, 0); s.tick(6); }
  assert.ok(play && s.texts().some((t) => t.startsWith('Starting')), 'from the tap it says that it starts');
  s.said('cleaning'); s.tick(40);
  const a = s.frame();
  s.tick(30);
  assert.equal(changed(a, s.frame(), 320, [0, 0, 60, 239]), null, 'and its icon stands');
}
console.log('PASS a robot that starts, its floor under a finger, its place on its map on a tile and a card, held still, and nothing of it on 4 MB');
