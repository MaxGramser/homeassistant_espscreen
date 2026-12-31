// A player's volume between - and + (catalogue/media_player.yaml volume_stepper, volume_stepper_playback), in the real
// firmware: it stands in the pill of every stepper, alone and over the playback keys, a tap moves the number at once and
// one call goes out once the finger rested, a player without a level to set steps by itself, a muted one only takes its
// mute off, and one that says no volume shows no number.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const NOW = 1789401840, MINUS = 0xf0374, PLUS = 0xf0415, PAUSE = 0xf03e4;
const SET = 4, MUTE = 8, STEP = 1024, PLAYBACK = 1 | 16 | 32 | 16384;

async function screen(controls, size, a = {}, state = 'playing') {
  const m = await createFirmware({ board: 'guition' });
  assert.equal(m._preview_init(480, 480, 170, 2, 3), 1);
  let ms = 0;
  const tick = (span = 300) => { for (let t = 0; t < span; t += 50) { ms += 50; m._preview_time(ms, NOW + Math.floor(ms / 1000), 7200); m._preview_render(); } };
  const receive = connection(m);
  const player = { entity: 'media_player.office', name: 'Office', state, slot: 0, o: { size, controls },
    a: { supported_features: SET | MUTE | STEP | PLAYBACK, volume_level: 0.42, ...a }, x: {} };
  configure(receive, 'Music', 1, [player]);
  tick(800);
  const labels = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.type === 'label');
  const key = (code) => labels().find((o) => o.icon && o.text.codePointAt(0) === code);
  return {
    tick, key,
    percent: () => labels().map((o) => o.text).find((text) => /^\d+\s?%$/.test(text)),
    tap: (code) => { const o = key(code), x = (o.x1 + o.x2) / 2, y = (o.y1 + o.y2) / 2; m._preview_touch(x, y, 1); tick(100); m._preview_touch(x, y, 0); tick(150); },
    calls: () => { const out = []; for (let raw = m.ccall('preview_next_action', 'string', [], []); raw; raw = m.ccall('preview_next_action', 'string', [], [])) out.push(JSON.parse(raw)); return out.filter((c) => c.service?.startsWith('media_player.')); },
  };
}

for (const [controls, size] of [['volume_stepper', 'wide'], ['volume_stepper', 'square'], ['volume_stepper_playback', 'square'], ['volume_stepper_playback', 'tall']]) {
  const s = await screen(controls, size), what = `${controls} on ${size}`;
  const minus = s.key(MINUS), plus = s.key(PLUS);
  assert.ok(minus && plus && minus.x2 < plus.x1 && Math.abs(minus.y1 - plus.y1) < 3, `${what}: - and + on one line`);
  assert.equal(!!s.key(PAUSE), controls.endsWith('playback'), `${what}: the playback keys`);
  const pause = s.key(PAUSE), middle = (o) => (o.y1 + o.y2) / 2;
  if (pause && size === 'square') assert.ok(Math.abs(middle(pause) - middle(plus)) < 3 && pause.x2 < minus.x1, `${what}: one row, the volume at the right`);
  if (pause && size === 'tall') {
    assert.ok(pause.y1 > plus.y2, `${what}: the volume over the keys`);
    // As wide as each other: the pause key stands in the middle under the number.
    assert.ok(Math.abs(minus.x1 + plus.x2 - pause.x1 - pause.x2) < 6, `${what}: both rows from edge to edge`);
  }
  assert.match(s.percent() ?? '', /^42/, what);
  s.tap(PLUS); s.tap(PLUS);
  assert.match(s.percent() ?? '', /^50/, `${what}: the number follows the finger`);
  s.tick(1200);
  const calls = s.calls();
  assert.deepEqual(calls.map((c) => c.service), ['media_player.volume_set'], `${what}: one call for both taps`);
  assert.equal(Number(calls[0].data.volume_level), 0.5);
}

{ // A player that only steps.
  const s = await screen('volume_stepper_playback', 'square', { supported_features: STEP | PLAYBACK, volume_level: undefined });
  assert.equal(s.percent(), undefined, 'no volume, no number');
  s.tap(MINUS); s.tap(PLUS); s.tick(1200);
  assert.deepEqual(s.calls().map((c) => c.service), ['media_player.volume_down', 'media_player.volume_up']);
}

{ // Muted: the first tap only takes that off.
  const s = await screen('volume_stepper', 'wide', { is_volume_muted: true });
  s.tap(PLUS); s.tick(1200);
  assert.deepEqual(s.calls().map((c) => c.service), ['media_player.volume_mute']);
  assert.match(s.percent() ?? '', /^42/);
}

{ // Off, with no volume of its own.
  const s = await screen('volume_stepper', 'wide', { volume_level: undefined }, 'off');
  assert.equal(s.percent(), undefined, 'an off player does not say 0 %');
}
console.log('volume stepper: alone and over the keys, one call per series, steps without a level, mute, off');
