// The card of what is run (run_card_lvgl.h): holding a script, a scene or a button opens one large key that runs it, read
// from the real firmware. A script that runs is stopped by that key; one that ends under the finger is not started by it.
// An automation's card has its switch in the bar and says when it last ran. It was an empty window before.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const BACK = 0xf004d, STOP = 0xf04db, POWER = 0xf0425, NOW = 1789401840, last = NOW - 7200;
const tile = (entity, state, x = {}, o = {}) => ({ entity, name: entity, state, a: {}, o, x });
const TILES = [tile('script.bed', 'off', { last }), tile('scene.film', '2026-09-14', { last }), tile('button.restart', '2026-09-14', { last }),
  tile('input_button.ring', '2026-09-14', { last }), tile('automation.sunset', 'on', { last }, { tap: 'detail' }), tile('script.gone', 'unavailable')]
  .map((t, slot) => ({ ...t, slot }));

const m = await createFirmware({ board: 'guition' });
assert.equal(m._preview_init(480, 480, 170, 2, 3), 1);
let ms = 0;
const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, NOW, 7200); m._preview_render(); } };
const receive = connection(m);
configure(receive, 'Run', 1, TILES);
tick(20);
const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
const middle = (o) => [(o.x1 + o.x2) / 2, (o.y1 + o.y2) / 2];
const down = (o) => { tick(10); m._preview_touch(...middle(o), 1); tick(2); };
const up = (o) => { m._preview_touch(...middle(o), 0); tick(6); };
const sent = () => {
  const out = [];
  for (let a = m.ccall('preview_next_action', 'string', [], []); a; a = m.ccall('preview_next_action', 'string', [], [])) {
    const asked = JSON.parse(a);
    if (asked.event) continue;
    out.push([asked.service, asked.data.entity_id]);
    m.ccall('preview_action_response', null, ['number', 'number', 'string'], [asked.call_id, 1, '']);
  }
  tick(4);
  return out;
};
const hold = (slot) => { const l = layout(), box = l.objects.find((o) => o.id === l.cards[slot].object); down(box); tick(16); up(box); tick(10); };
// The open card: its words, its glyphs and the key a glyph stands on.
const card = () => {
  const l = layout(), labels = l.objects.filter((o) => o.card < 0 && o.type === 'label' && o.text);
  const keyOf = (label) => { for (let o = label; o; o = l.objects.find((p) => p.id === o.parent)) if (o.clickable) return o; return null; };
  const icons = labels.filter((o) => o.icon).map((o) => ({ glyph: o.text.codePointAt(0), key: keyOf(o) })).filter((o) => o.key);
  const side = (o) => o.key.x2 - o.key.x1;
  return { words: labels.filter((o) => !o.icon).map((o) => o.text), key: icons.reduce((a, b) => (side(b) > side(a) ? b : a)), of: (glyph) => icons.find((o) => o.glyph === glyph)?.key };
};
const back = () => { const key = card().of(BACK); down(key); up(key); };
const state = (i, value) => { const { entity, name, a, x } = TILES[i]; receive({ op: 'state', i, entity, name, state: value, a, x }); tick(4); };

for (const [slot, service, word] of [[0, 'script.turn_on', 'Run'], [1, 'scene.turn_on', 'Activate'], [2, 'button.press', 'Press'], [3, 'input_button.press', 'Press'], [4, 'automation.trigger', 'Run']]) {
  hold(slot);
  const open = card();
  assert.ok(open.words.includes(word), `${TILES[slot].entity}: the word under its key is Home Assistant's: ${open.words}`);
  assert.ok(open.words.some((w) => /\d+:\d+/.test(w)), `${TILES[slot].entity}: its card says when it last ran: ${open.words}`);
  assert.ok(open.key.key.x2 - open.key.key.x1 >= 120, 'a key to aim a hand at');
  sent();
  down(open.key.key); up(open.key.key);
  assert.deepEqual(sent(), [[service, TILES[slot].entity]], 'one tap runs it once');
  back();
}

// An automation's switch, where every card has its power key.
hold(4);
const power = card().of(POWER);
assert.ok(power, 'an automation is switched in the bar');
down(power); up(power);
assert.deepEqual(sent(), [['automation.turn_off', 'automation.sunset']]);
back();

// A script that runs: the same key stops it.
tick(80);
hold(0);
state(0, 'on');
assert.equal(card().key.glyph, STOP);
assert.ok(card().words.includes('Cancel'), `${card().words}`);
down(card().key.key); up(card().key.key);
assert.deepEqual(sent(), [['script.turn_off', 'script.bed']]);
// One that ends under the finger that was to stop it is not started by letting go.
tick(80); state(0, 'off'); tick(40); state(0, 'on');
const { key } = card().key;
down(key); state(0, 'off'); up(key);
assert.deepEqual(sent(), [], 'the key said Cancel when the finger came down');
assert.ok(card().words.includes('Run'));
down(card().key.key); up(card().key.key);
assert.deepEqual(sent(), [['script.turn_on', 'script.bed']], 'the next tap is a tap on Run');
console.log('run card: a script, a scene, two buttons and an automation run from their card, and a script is stopped there');
