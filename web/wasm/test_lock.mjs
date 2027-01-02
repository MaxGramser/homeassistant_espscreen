// The screen's lock (docs/LOCK.md), broken into from every side with a finger on the real firmware: a page that asks its
// code shows nothing of itself and gives nothing away by a swipe, a tap, the Dock, Home Assistant or a new layout; a
// screen that rested takes no finger but for the code; what was opened locks again by leaving, by standby and by time;
// wrong codes wait longer and longer. On every kind of glass the keypad comes on.
//   node web/wasm/test_lock.mjs [board:width]
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import createFirmware from './firmware.mjs';

const CODE = '2580', WRONG = '1111', SALT = '000102030405060708090a0b0c0d0e0f';
const LOCK = 0xf033e;
const hashed = (code) => {
  const sha = (data) => createHash('sha256').update(data).digest();
  const salt = Buffer.from(SALT, 'hex');
  let hash = sha(Buffer.concat([salt, Buffer.from(code)]));
  for (let i = 1; i < 1000; ++i) hash = sha(Buffer.concat([salt, hash]));
  return hash.toString('hex');
};
const HASH = hashed(CODE), OTHER = hashed('4711');
const id = (page) => (page + 1).toString(16).padStart(16, '0');
const on = (entity, name, slot, state = 'on') => ({ entity, name, slot, state, o: {}, a: {} });

// The glasses: a CYD lying down and standing up, a square, a small one that stands, and a large one both ways.
const GLASS = [['cyd', 320, 240, 143, 2, 2], ['cyd', 240, 320, 143, 2, 3], ['guition', 480, 480, 170, 2, 3],
  ['jc4880p443', 480, 800, 217, 2, 4], ['jc4880p443', 800, 480, 217, 3, 2], ['reterminald1001', 1280, 800, 189, 4, 3], ['reterminald1001', 800, 1280, 189, 3, 5]];

for (const [board, W, H, dpi, columns, rows] of process.argv[2] ? GLASS.filter(([b, w]) => `${b}:${w}` === process.argv[2]) : GLASS) {
  const m = await createFirmware({ board });
  assert.equal(m._preview_init(W, H, dpi, columns, rows), 1);
  const where = `${board} ${W}x${H}`, per = columns * rows;
  const ok = (value, text) => assert.ok(value, `${where}: ${text}`);
  const same = (value, want, text) => assert.deepEqual(value, want, `${where}: ${text}`);
  let ms = 0;
  const step = (by) => { ms += by; m._preview_time(ms, 1789401840 + Math.floor(ms / 1000), 7200); m._preview_render(); };
  const tick = (n = 8) => { for (let i = 0; i < n; i++) step(64); };
  // Time goes by with the app there, which says so now and then.
  const pass = (seconds) => { for (let i = 0; i < seconds; ++i) { step(1000); if (i % 20 === 0) send({ op: 'ping' }); } tick(8); };

  // ---- The app's side ----
  const raw = (packet) => m.ccall('preview_receive', 'string', ['string'], [JSON.stringify(packet)]);
  let session, asked = 0, seq = 0, revision = '2'.repeat(16);
  const hello = () => { session = raw({ v: 2, op: 'hello', request: (++asked).toString(16).padStart(16, '0') }).slice(8); seq = 0; };
  const send = (packet) => raw({ ...packet, v: 2, session, seq: ++seq, rev: revision });
  const lock = (screen, pages) => { send({ op: 'lock', on: screen ? 1 : 0, pages: pages.map(id) }); tick(4); };
  const code = (hash) => m.ccall('preview_lock_code', 'number', ['string', 'string'], hash ? [SALT, hash] : ['', '']);
  const TILES = [on('light.hall', 'Hall', 0), on('light.stairs', 'Stairs', 1), on('switch.safe', 'Safe', per), on('light.vault', 'Vault', per + 1),
    on('light.third', 'Third', 2 * per)];
  // As the app does it: a new session, what locks, and then the layout. The screen must have taken all of it.
  const configure = (rev = revision, order = [0, 1, 2], locks = null) => {
    hello(); revision = rev;
    if (locks) send({ op: 'lock', on: 0, pages: locks.map(id) });
    send({ op: 'begin', title: 'Lock', pages: order.length, tiles: TILES.length, home: 0, keepalive: 60 });
    order.forEach((page, p) => send({ op: 'page', p, id: id(page), title: ['Open', 'Office', 'Third page'][page], home_control: false, excluded: false,
      items: [{ k: 'clock' }, { k: 'text', t: 'Secret 21', i: 'F050F' }] }));
    TILES.forEach((tile, i) => send({ ...tile, slot: order.indexOf(Math.floor(tile.slot / per)) * per + tile.slot % per, i, op: 'tile' }));
    send({ op: 'commit' });
    tick();
    assert.equal(send({ op: 'ping' }), 'Synced', `${where}: the layout arrived`);
  };

  // ---- The eye and the finger ----
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const labels = () => layout().objects.filter((o) => o.type === 'label' && o.text);
  const words = () => labels().filter((o) => !o.icon).map((o) => o.text);
  const says = (text) => words().includes(text);
  const icon = (glyph) => labels().find((o) => o.icon && o.text.codePointAt(0) === glyph);
  const touch = (x, y, hold = 1) => { tick(8); m._preview_touch(x, y, 1); for (let i = 0; i < hold; ++i) { tick(1); m._preview_touch(x, y, 1); } m._preview_touch(x, y, 0); tick(4); };
  const digits = () => { const found = new Map(); for (const o of labels()) if (/^[0-9]$/.test(o.text)) found.set(o.text, o); return found; };
  const pad = () => digits().size === 10;
  // The dots of the code, as many as `many`: they stand in the middle of the words under them.
  const centred = (words, text) => {
    const all = layout().objects, line = all.filter((o) => o.type === 'label' && o.text === words).at(-1);
    const round = all.filter((o) => o.type === 'object' && o.x2 - o.x1 === o.y2 - o.y1 && o.x2 - o.x1 <= 30 && o.radius * 2 >= o.x2 - o.x1);
    const rows = round.map((o) => round.filter((other) => other.parent === o.parent && other.y1 === o.y1));
    const dots = rows.find((row) => row.length === 4);
    ok(line && dots, `${text}: four dots and a line`);
    const middle = (Math.min(...dots.map((o) => o.x1)) + Math.max(...dots.map((o) => o.x2))) / 2;
    ok(Math.abs(middle - (line.x1 + line.x2) / 2) <= 2, `${text}: the dots stand in the middle, not at ${middle}`);
  };
  const type = (text) => { for (const digit of text) { const o = digits().get(digit); ok(o, `a key for a digit of the code`); touch((o.x1 + o.x2) / 2, (o.y1 + o.y2) / 2); } tick(6); };
  const actions = () => { const out = []; for (let a = m.ccall('preview_next_action', 'string', [], []); a; a = m.ccall('preview_next_action', 'string', [], [])) out.push(JSON.parse(a)); return out.filter((a) => !a.event); };
  const swipe = (from) => {
    const along = from === 'left' || from === 'right', far = along ? W : H, reach = Math.round(far / 3 / 6);
    const at = (n) => (from === 'left' || from === 'top' ? 2 + n * reach : far - 3 - n * reach);
    const put = (n, down) => m._preview_touch(along ? at(n) : W / 2, along ? H / 2 : at(n), down);
    tick(10); put(0, 1);
    for (let n = 1; n <= 6; ++n) { tick(1); put(n, 1); }
    put(6, 0); tick(12);
  };
  const everywhere = () => { for (let y = 12; y < H; y += Math.round(H / 5)) for (let x = 12; x < W; x += Math.round(W / 5)) touch(x, y); };
  const go = (page) => { m._preview_show(page); tick(6); };
  const secret = () => says('Safe') || says('Vault');

  configure(); lock(false, [1]);
  go(1);
  ok(secret() && !pad(), 'without a code nothing locks');
  go(0);
  same(code(HASH), 1, 'the screen has a code');
  tick();

  // ---- The Dock under the tiles, on a glass that can have it standing: a page that locks carries a small lock ----
  const values = (now) => { m.ccall('preview_settings', null, ['string'], [JSON.stringify({ name: 'Lock', firmware: '', online: true, values: now })]); tick(12); };
  // The foot of the glass, without the tiles above it.
  const foot = () => { const at = m._preview_frame(); return Buffer.from(m.HEAPU8.slice(at + Math.round(H * 0.88) * W * 4, at + H * W * 4)).toString('base64'); };
  if (Math.hypot(W, H) / dpi >= 4.25) {
    lock(false, []);
    values({ dock_standing: 1, locked_pages: [] });
    const plain = foot();
    ok(!icon(LOCK), 'no page locks: no lock in the Dock');
    lock(false, [1]); tick(12);
    const real = foot();
    ok(icon(LOCK) && real !== plain, 'the page that locks has one');
    lock(false, []); tick(12);
    same(foot() === plain, true, 'and no longer when it does not');
    // The editor: it locks nothing, and draws the Dock as the screen does (settings_transport.h, locked_pages).
    values({ dock_standing: 1, locked_pages: [id(1)] });
    same(foot() === real, true, 'the editor draws that Dock to the pixel');
    go(1); ok(secret() && !pad(), 'and opens the page without a code');
    go(0); values({ dock_standing: 0, locked_pages: [] });
    lock(false, [1]);
  }

  // ---- A page ----
  ok(says('Hall') && !pad(), 'an open page stays as it is');
  go(1);
  ok(pad() && !secret(), 'a page with a lock asks its code, and shows nothing of itself');
  centred('Enter code', 'a page');
  ok(!words().some((w) => w.includes('Secret')), 'nor does its top bar');
  same(labels().filter((o) => /Safe|Vault/.test(o.text)).length, 0, 'not under the keypad either');
  actions();
  type('25');
  swipe('right'); ok(says('Third') && !pad(), 'a swipe goes on to the next page');
  swipe('left'); ok(pad() && !secret(), 'and back it asks again');
  type('80'); ok(pad() && !secret(), 'the two digits of before are gone');
  type('25'); ok(pad(), 'four digits, and they are not the code');
  tick(80);
  type(CODE); ok(secret() && !pad(), 'the code opens it');
  swipe('left'); ok(says('Hall'), 'left for another page');
  swipe('right'); ok(pad() && !secret(), 'it locked behind whoever left');
  type(CODE); ok(secret(), 'opened again');

  // What happens around an open page.
  configure('3'.repeat(16), [0, 1, 2], [1]); tick(20);
  ok(secret() && !pad(), 'a new layout leaves it open');
  lock(false, [1]); ok(secret(), 'the same choice sent again too');
  m._preview_dark(1); tick(8); ok(secret(), 'and another look');
  m._preview_dark(0); tick(8);
  m._preview_standby(1); tick(8); m._preview_standby(0); tick(8);
  go(1); ok(pad() && !secret(), 'standby locks it');
  type(CODE); ok(secret(), 'open');
  pass(700); m._preview_standby(0); go(1); ok(pad() && !secret(), 'nobody touched it for the standby time: locked');

  // Nobody answers: home after a minute, never an hour of keypad.
  go(0); go(1); touch(2, H / 2); type('2'); pass(40);
  type('580'); ok(pad() && !secret(), 'a digit left alone for half a minute is forgotten');
  type('3'); pass(70); ok(says('Hall') && !pad(), 'after a minute the screen goes back to its first page');

  // Turned on under someone who stands there, with the card of a tile open.
  lock(false, []); go(1); ok(secret(), 'no lock, no question');
  m._preview_card(2); tick(6);
  lock(false, [1]); ok(pad() && !secret(), 'the lock turned on asks at once');
  m._preview_card(2); tick(6); ok(pad() && !secret(), 'Home Assistant opens no card of it');
  configure('4'.repeat(16), [1, 0, 2], [1]); tick(20);
  ok(!secret(), 'a layout that moves the page opens nothing');
  go(0); ok(pad() && !secret(), 'it asks in its new place');
  go(1); ok(says('Hall') && !pad(), 'and the page that came in its old place does not');
  configure('5'.repeat(16), [0, 1, 2], [1]); tick(20);
  code(OTHER); tick(4); go(0); go(1); type(CODE); ok(pad(), 'the old code is none any more'); tick(80);
  type('4711'); ok(secret(), 'the new one is');
  code(HASH); go(0);

  // ---- The screen ----
  lock(true, [1]);
  ok(says('Hall') && !pad(), 'chosen by day it locks at the next rest, not under a hand');
  m._preview_standby(1); tick(8); m._preview_standby(0); tick(8);
  ok(says('Hall') && !pad(), 'after standby the page is seen');
  ok(icon(LOCK), 'with a small lock');
  actions();
  const hall = labels().find((o) => o.text === 'Hall');
  touch((hall.x1 + hall.x2) / 2, (hall.y1 + hall.y2) / 2);
  same(actions(), [], 'a tap on a lamp does nothing');
  ok(pad(), 'and asks the code');
  centred('Enter code', 'the screen');
  for (const edge of ['left', 'right', 'top', 'bottom']) swipe(edge);
  ok(pad() && !says('Third'), 'no swipe leads around it');
  same(actions(), [], 'still nothing was sent');
  pass(35); ok(!pad() && says('Hall'), 'the keypad goes when nobody types');
  touch(W / 2, H / 2, 14); ok(pad(), 'a held finger asks too');
  m._preview_card(0); tick(6); ok(pad(), 'no card comes from outside');
  go(1); ok(!secret() && pad(), 'a page from outside comes under the lock, and is closed');
  type(CODE); ok(secret() && !pad(), 'one code opens the screen and the page that stands there');
  go(0); ok(says('Hall') && !pad(), 'free');
  touch((hall.x1 + hall.x2) / 2, (hall.y1 + hall.y2) / 2); ok(actions().length === 1, 'and the lamp listens again');
  m._preview_standby(1); tick(8); m._preview_standby(0); tick(8); everywhere();
  same(actions(), [], 'a finger everywhere on a locked screen changes nothing in the house');
  ok(digits().size === 10 || says('Hall'), 'and it is still locked');
  tick(80);
  m._preview_standby(1); tick(8); m._preview_standby(0); tick(8);
  lock(false, [1]); ok(says('Hall') && !pad(), 'turned off in Tessera it is open at once');
  touch(2, 2); code(HASH);  // the count starts anew

  // ---- Wrong codes ----
  go(1);
  for (let i = 1; i <= 3; ++i) { type(WRONG); ok(pad() && !secret(), 'wrong'); tick(80); }
  type(WRONG);
  ok(words().some((w) => /1:00|0:5\d/.test(w)), `the fourth wrong code waits a minute: ${words()}`);
  const before = actions().length; type(CODE); ok(!secret(), 'not even the right code goes in while it waits'); same(before, 0, 'nothing is told');
  go(0); go(1); ok(words().some((w) => /0:\d\d/.test(w)), 'another page does not end the wait');
  m._preview_standby(1); tick(8); m._preview_standby(0); tick(8); go(1);
  ok(words().some((w) => /0:\d\d/.test(w)), 'nor does standby');
  pass(60); go(1); type(CODE); ok(secret(), 'after the minute the code opens it');
  go(0); go(1); for (const _ of [1, 2, 3]) { type(WRONG); tick(80); }
  type(CODE); ok(secret(), 'and the count began anew');

  // ---- A key above the lock ----
  go(0); lock(true, [1]); same(m._preview_code_first(), 0, 'an open screen asks nothing of a door');
  m._preview_standby(1); tick(8); m._preview_standby(0); tick(8);
  same(m._preview_code_first(), 1, 'a locked one asks the code first'); tick(6);
  ok(pad(), 'with the keypad there');
  pass(35); ok(!pad(), 'which goes when nobody types');
  go(1); ok(pad() && !secret(), 'a page with a lock on a locked screen');
  pass(75); ok(says('Hall') && !pad(), 'does not stand there asking either: the first page is back');

  same(code(null), 0, 'the code is gone'); tick(6); go(1);
  ok(secret() && !pad(), 'and with it every lock');
  console.log(`${where}: held`);
}
