// The keys of a level on a still glass (docs/PAPER.md, "A level"), on a lamp's card, with Home Assistant's answers: every
// tap on - or + is one step of ten percent, all the way down and up, whatever the lamp rounds its brightness to and
// however fast the finger is. Before, a lamp told 90 % said 90.2 % and a step down from there was 90 % again, and a tap
// while the last one was on its way to Home Assistant was dropped (a reTerminal Sticky, 2026-12-03).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
// `after`: milliseconds until the lamp reports, `gap`: rounds of 64 ms between two taps, `lamp`: what it makes of a value.
async function taps(start, keys, { after = 300, gap = 30, lamp = (b) => b } = {}) {
  const m = await createModule({ wasmBinary });
  m._preview_inks(4);
  m._preview_init(480, 800, 235, 1, 4);
  const attributes = (brightness) => ({ supported_color_modes: ['brightness'], brightness });
  const receive = connection(m);
  let ms = 0, due = [];
  const tick = (n) => { for (; n--;) {
    ms += 64; m._preview_time(ms, 1789401840, 0); m._preview_render();
    for (const d of due.filter((d) => d.at <= ms)) receive({ op: 'state', i: 0, entity: 'light.desk', name: 'Desk', state: 'on', a: attributes(d.brightness) });
    due = due.filter((d) => d.at > ms);
  } };
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const actions = () => { const out = []; for (let a = m.ccall('preview_next_action', 'string', [], []); a; a = m.ccall('preview_next_action', 'string', [], [])) out.push(JSON.parse(a)); return out.filter((a) => !a.event); };
  configure(receive, 'Lamp', 1, [{ entity: 'light.desk', name: 'Desk', state: 'on', slot: 0, o: {}, a: attributes(start) }]);
  tick(20);
  const l = layout(), card = l.objects.find((o) => o.id === l.cards[0].object);
  m._preview_touch(card.x1 + 120, card.y1 + 30, 1); tick(14); m._preview_touch(card.x1 + 120, card.y1 + 30, 0); tick(30);
  actions();
  const slider = layout().objects.find((o) => o.card < 0 && o.type === 'slider');
  assert.ok(slider, "a hold opens the lamp's card");
  const sent = [];
  for (const key of keys) {
    const x = (slider.x1 + slider.x2) / 2, y = key === '-' ? slider.y2 - 30 : slider.y1 + 30;
    m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); m._preview_render();
    for (const a of actions()) {
      m.ccall('preview_action_response', null, ['number', 'number', 'string'], [a.call_id, 1, '']);
      sent.push(Math.round(Number(a.data.brightness) / 2.55));
      due.push({ at: ms + after, brightness: lamp(Number(a.data.brightness)) });
    }
    tick(gap);
  }
  return sent;
}
const DOWN = [90, 80, 70, 60, 50, 40, 30, 20, 10], UP = [20, 30, 40, 50, 60, 70, 80, 90, 100];
for (const lamp of [(b) => b, (b) => Math.max(1, b - 1), (b) => Math.min(255, b + 1)]) {
  assert.deepEqual(await taps(255, '---------', { lamp }), DOWN, 'nine taps on - take a lamp from full to 10 %');
  assert.deepEqual(await taps(26, '+++++++++', { lamp }), UP, 'nine taps on + take it back up');
}
assert.deepEqual(await taps(230, '--++'), [80, 70, 80, 90], 'and from the 90.2 % a lamp at 90 % reports');
for (const [after, gap] of [[600, 3], [1500, 6], [2500, 2]])
  assert.deepEqual(await taps(255, '------', { after, gap }), DOWN.slice(0, 6), `taps faster than a lamp of ${after} ms all count`);
// A blind's position: plus opens and minus closes, on its tile (lying, plus at the left) and on its card (standing, plus
// at the top), and the picture of each key is the plus or the minus its step is.
for (const where of ['tile', 'card']) {
  const m = await createModule({ wasmBinary });
  m._preview_inks(2);
  m._preview_init(480, 800, 235, 1, 4);
  let ms = 0;
  const tick = (n) => { for (; n--;) { ms += 64; m._preview_time(ms, 1789401840, 0); m._preview_render(); } };
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const positions = () => { const out = []; for (let a = m.ccall('preview_next_action', 'string', [], []); a; a = m.ccall('preview_next_action', 'string', [], [])) { const d = JSON.parse(a); if (!d.event) out.push(Number(d.data.position)); } return out; };
  const dark = (x, y) => m.HEAPU8[m._preview_frame() + (Math.round(y) * 480 + Math.round(x)) * 4] < 128;
  configure(connection(m), 'Blind', 1, [{ entity: 'cover.blind', name: 'Blind', state: 'open', slot: 0, o: { size: 'wide', controls: 'position' }, a: { supported_features: 15, current_position: 50 } }]);
  tick(30);
  const tile = layout().objects.find((o) => o.id === layout().cards[0].object);
  if (where === 'card') { m._preview_touch(tile.x1 + 60, tile.y1 + 30, 1); tick(2); m._preview_touch(tile.x1 + 60, tile.y1 + 30, 0); tick(40); }
  const s = layout().objects.find((o) => o.type === 'slider' && (o.card < 0) === (where === 'card'));
  const ends = where === 'tile' ? [[s.x1 + 32, (s.y1 + s.y2) / 2], [s.x2 - 32, (s.y1 + s.y2) / 2]] : [[(s.x1 + s.x2) / 2, s.y1 + 35], [(s.x1 + s.x2) / 2, s.y2 - 35]];
  // A plus has an upright bar over its middle, a minus has none.
  const plus = ([x, y]) => [-8, -7, -6].some((d) => [-1, 0, 1].some((e) => dark(x + e, y + d)));
  assert.deepEqual(ends.map(plus), [true, false], `${where}: plus at the open end, minus at the closed end`);
  positions();
  for (const [[x, y], more] of [[ends[0], true], [ends[1], false]]) {
    m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(60);
    const sent = positions();
    assert.equal(sent.length, 1, `${where}: one action`);
    assert.equal(sent[0] > 50, more, `${where}: ${more ? 'plus opens' : 'minus closes'} (${sent[0]} %)`);
  }
}
console.log('level keys: every tap on a lamp\'s - and + is one step, through the rounding of its brightness and faster than it answers');
