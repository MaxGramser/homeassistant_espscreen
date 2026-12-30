// A player that takes the page over (docs/MEDIA_SHOW.md), read from the real firmware: which picture it asks for on every
// shape of glass, that its cover reaches the edges behind the bars and the ground beside it is the picture's own last
// colour, that on a square glass a tap brings its keys and they go away again, and that without the app's word, or
// without a cover, the tile is the card it was.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const NOW = 1789401840, PAUSE = 0xf03e4, NEXT = 0xf04ad, PREVIOUS = 0xf04ae;
const SHOW = { GLASS: 2, SIDE: 3, FOOT: 4 };
const GLASSES = [['guition', 480, 480, 170, 2, 3, SHOW.GLASS], ['reterminald1001', 1280, 800, 189, 5, 5, SHOW.SIDE],
  ['waveshare43', 800, 480, 217, 3, 3, SHOW.SIDE], ['waveshare43', 480, 800, 217, 2, 5, SHOW.FOOT], ['waveshare35', 480, 320, 165, 2, 2, SHOW.SIDE]];
const PLAYER = { entity: 'media_player.office', name: 'Office', state: 'playing', slot: 0,
  a: { supported_features: 21437, media_title: 'Midnight Harbour', volume_level: 0.3 },
  x: { pic: 'first', artist: 'Nova Coast', dur: 252, pos: 98, at: NOW } };
// The app's answer in miniature: red, and at the end the shade goes to one dark colour, which is all the screen asks of it.
const RED = [200, 20, 40], DARK = [40, 8, 16];
function cover(w, h, shade) {
  const stride = Math.ceil(w * 3 / 4) * 4, bytes = Buffer.alloc(54 + stride * h);
  bytes.write('BM'); bytes.writeUInt32LE(bytes.length, 2); bytes.writeUInt32LE(54, 10); bytes.writeUInt32LE(40, 14);
  bytes.writeUInt32LE(w, 18); bytes.writeUInt32LE(h, 22); bytes.writeUInt16LE(1, 26); bytes.writeUInt16LE(24, 28);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const [r, g, b] = (shade === SHOW.SIDE ? x > w * 0.9 : y > h * 0.9) ? DARK : RED, p = 54 + (h - 1 - y) * stride + x * 3;
    bytes[p] = b; bytes[p + 1] = g; bytes[p + 2] = r;
  }
  return bytes;
}
const near = (seen, wanted, what) => assert.ok(seen.every((v, i) => Math.abs(v - wanted[i]) <= 10), `${what}: ${seen} for ${wanted}`);

async function screen([board, W, H, dpi, columns, rows], tile = {}) {
  const m = await createFirmware({ board });
  assert.equal(m._preview_init(W, H, dpi, columns, rows), 1);
  m._preview_pictures(1);
  let ms = 0;
  const tick = (span = 500) => { for (let t = 0; t < span; t += 50) { ms += 50; m._preview_time(ms, NOW + Math.floor(ms / 1000), 7200); m._preview_render(); } };
  const player = { ...PLAYER, o: { size: 'full', takeover: true }, ...tile };
  const receive = connection(m);
  configure(receive, 'Music', 2, [player, { entity: 'switch.garden', name: 'Garden', state: 'off', a: {}, slot: columns * rows, o: {} }]);
  tick();
  const actions = () => { const out = []; for (let a = m.ccall('preview_next_action', 'string', [], []); a; a = m.ccall('preview_next_action', 'string', [], [])) out.push(JSON.parse(a)); return out; };
  // The question for the tile's picture, answered as the app does; what it asked for.
  const answer = () => {
    const ask = actions().find((a) => a.data?.atlas);
    if (!ask) return null;
    const [[, , w, h, radius, shade]] = JSON.parse(ask.data.atlas);
    receive({ op: 'camera', t: 'live', e: player.entity, u: 'http://firmware-preview.invalid/abcdefghijklmnop.bmp', view: Number(ask.data.view) });
    tick(800);
    const request = JSON.parse(m.ccall('preview_next_image', 'string', [], [])), body = cover(w, h, shade), room = m._preview_image_buffer(request.id, body.length);
    assert.ok(room);
    m.HEAPU8.set(body, room);
    assert.equal(m._preview_image_ready(request.id, 1), 1);
    tick(1200);
    return { w, h, radius, shade };
  };
  const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
  const labels = () => objects().filter((o) => o.type === 'label');
  return {
    m, W, H, tick, actions, answer,
    // The lightest point of the top bar's band and of the page bar's, the ink of their words on this dark cover.
    bars: () => [[0, 0.09], [0.93, 1]].map(([from, to]) => {
      let light = [0, 0, 0];
      for (let y = Math.round(H * from); y < Math.round(H * to); y++) for (let x = 0; x < W; x++) {
        const p = m._preview_frame() + (y * W + x) * 4, c = [...m.HEAPU8.subarray(p, p + 3)];
        if (Math.min(...c) > Math.min(...light)) light = c;
      }
      return light;
    }),
    at: (x, y) => { const p = m._preview_frame() + (y * W + x) * 4; return [...m.HEAPU8.subarray(p, p + 3)]; },
    words: () => labels().filter((o) => !o.icon).map((o) => o.text),
    has: (code) => labels().some((o) => o.icon && o.text.codePointAt(0) === code),
    press: (x, y) => { tick(600); m._preview_touch(x, y, 1); tick(100); m._preview_touch(x, y, 0); tick(700); },
    key: (code) => { const o = labels().find((l) => l.icon && l.text.codePointAt(0) === code); return [(o.x1 + o.x2) / 2, (o.y1 + o.y2) / 2]; },
    say: (state) => { receive({ entity: player.entity, name: player.name, op: 'state', i: 0, state: player.state, a: player.a, x: player.x, ...state }); tick(); },
  };
}

for (const glass of GLASSES) {
  const s = await screen(glass), where = `${glass[1]}x${glass[2]}`, wanted = glass[6];
  const asked = s.answer();
  assert.ok(asked, `${where}: it asks for its cover`);
  assert.deepEqual([asked.shade, asked.radius], [wanted, 0], `${where}: the shade of this shape`);
  assert.ok(wanted === SHOW.GLASS ? asked.w === s.W && asked.h === s.H : wanted === SHOW.SIDE ? asked.h === s.H && asked.w < s.W : asked.w === s.W && asked.h < s.H,
    `${where}: the cover fills its edges: ${asked.w}x${asked.h}`);
  // To the edge of the glass beside the bars' words, and past the cover its own dark.
  near(s.at(1, Math.round(s.H * 0.45)), RED, `${where}: the cover at the left edge`);
  if (wanted === SHOW.SIDE) near(s.at(s.W - 2, Math.round(s.H * 0.45)), DARK, `${where}: the ground beside it`);
  assert.ok(s.words().includes('Midnight Harbour') && s.words().includes('Nova Coast'), `${where}: ${s.words()}`);
  assert.ok(s.has(PAUSE), `${where}: the one key`);
  assert.equal(s.has(NEXT), wanted !== SHOW.GLASS, `${where}: the other keys`);
  assert.equal(s.answer(), null, `${where}: the cover is asked for once`);
  // The words of both bars are the white of the player's own, whatever the look.
  for (const light of s.bars()) assert.ok(Math.min(...light) >= 0xd0, `${where}: the bars are white: ${light}`);
}

{ // A square glass: a tap brings the keys and does nothing else, they work, and they go away by themselves.
  const s = await screen(GLASSES[0]);
  s.answer();
  s.press(240, 170);
  assert.ok(s.has(NEXT) && s.has(PREVIOUS) && s.words().includes('4:12'), `the keys and the times: ${s.words()}`);
  assert.deepEqual(s.actions(), [], 'the tap itself does nothing at Home Assistant');
  s.press(...s.key(NEXT));
  assert.deepEqual(s.actions().map((a) => a.service), ['media_player.media_next_track']);
  s.tick(4000);
  assert.ok(s.has(NEXT), 'a key keeps them there');
  s.tick(3500);
  assert.ok(!s.has(NEXT) && s.has(PAUSE), 'and then they go');
  s.press(...s.key(PAUSE));
  assert.deepEqual(s.actions().map((a) => a.service), ['media_player.media_pause'], 'the one key at rest');
  // Elsewhere set: the volume is said for a moment under the title.
  s.say({ a: { ...PLAYER.a, volume_level: 0.45 } });
  assert.ok(s.words().some((w) => w.includes('45')), `the volume: ${s.words()}`);
  s.tick(3000);
  assert.ok(s.words().includes('Nova Coast'), 'and the artist again');
  // The next track: its words at once, on the picture there is until its own comes.
  s.say({ a: { ...PLAYER.a, media_title: 'Second' }, x: { ...PLAYER.x, pic: 'second' } });
  assert.ok(s.words().includes('Second'));
  near(s.at(1, 216), RED, 'the cover before it stays');
  assert.equal(s.answer()?.shade, SHOW.GLASS, 'its own is asked for');
}

{ // The page after it has its own bars again: dark words on a light page, the top bar's and the page keys'.
  const s = await screen(GLASSES[0]);
  s.answer();
  s.press(s.W - 24, s.H - 12);
  assert.ok(s.words().includes('Garden'), `the next page: ${s.words()}`);
  for (const [from, to] of [[0, 0.09], [0.93, 1]]) {
    let dark = 255;
    for (let y = Math.round(s.H * from); y < Math.round(s.H * to); y++) for (let x = 0; x < s.W; x++) dark = Math.min(dark, Math.max(...s.at(x, y)));
    assert.ok(dark < 0x70, `dark words again: ${dark}`);
  }
}

{ // A live stream has no times; a player without a cover, or that plays nothing, is the whole page's card.
  const live = await screen(GLASSES[1], { x: { pic: 'radio', artist: 'Morning show' } });
  live.answer();
  assert.ok(!live.words().some((w) => /^\d+:\d\d$/.test(w)), `no times on a stream: ${live.words()}`);
  for (const [what, tile] of [['no cover', { x: { artist: 'Nova Coast' } }], ['off', { state: 'off', x: {} }], ['not asked by the app', { o: { size: 'full' } }]]) {
    const s = await screen(GLASSES[0], tile);
    assert.ok(![SHOW.GLASS, SHOW.SIDE, SHOW.FOOT].includes(s.answer()?.shade), what);
  }
}

{ // Without a cover: a colour of what plays, the same each time, and grey while nothing does. One on its way leaves its
  // place empty, and one that never comes is none after a while, also on the cover before it.
  const corner = (s) => s.at(3, 300), middle = (s) => s.at(240, 120), spread = (c) => Math.max(...c) - Math.min(...c);
  const bare = async (artist) => { const s = await screen(GLASSES[0], { x: { artist } }); return [corner(s), middle(s)]; };
  const [ground, disc] = await bare('Nova Coast');
  assert.ok(spread(ground) > 15 && Math.max(...disc) > Math.max(...ground), `a colour with a lighter disc on it: ${ground}, ${disc}`);
  assert.deepEqual(await bare('Nova Coast'), [ground, disc]);
  const off = await screen(GLASSES[0], { state: 'off', x: {} });
  assert.ok(spread(corner(off)) === 0 && spread(middle(off)) === 0, 'grey while it is off');
  const late = await screen(GLASSES[0]);
  assert.deepEqual(corner(late), middle(late), 'nothing in the place of a cover that comes');
  late.answer();
  near(corner(late), RED, 'and there it is');
  late.say({ x: { ...PLAYER.x, pic: 'lost' } });
  near(corner(late), RED, 'the cover before stays a while');
  late.tick(12000);
  near(corner(late), ground, 'and goes when no other comes');
}

console.log(`media show: the cover to the edges of ${GLASSES.length} glasses, the keys a tap brings, the volume, the next track, a stream, no cover, a late and a lost one`);
