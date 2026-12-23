// A slider let go stands where the finger left it (docs/OPTIMISTIC.md, "A level on its way" and "The wait"), on a lamp's
// tile and on its card: through what a fading lamp reports on the way, with nothing over the tile, its icon breathing
// only while nothing is heard, and back to the last known level with "No response" after ten seconds of silence. The
// reports are those of a real Zigbee lamp (2026-12-23), which made the slider jump and the tile show a spinner.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const W = 800, H = 480;
async function lamp({ inks = 0, o = { size: 'wide', controls: 'brightness' }, entity = 'light.desk', start = 135 } = {}) {
  const m = await createFirmware();
  if (inks) m._preview_inks(inks);
  m._preview_init(W, H, 170, 3, 3);
  const receive = connection(m);
  let ms = 0;
  const run = (n) => { for (const end = ms + n; ms < end;) { ms += 20; m._preview_time(ms, 1789401840, 0); m._preview_render(); } };
  const a = (brightness) => ({ supported_color_modes: ['brightness'], ...(brightness ? { brightness } : {}) });
  const says = (b) => receive({ op: 'state', i: 0, entity, name: 'Desk', state: b ? 'on' : 'off', a: a(b) });
  configure(receive, 'Lamp', 1, [{ entity, name: 'Desk', state: 'on', slot: 0, o, a: a(start) }]);
  run(1000);
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const card = () => { const l = layout(); return l.objects.find((x) => x.id === l.cards[0].object); };
  const texts = () => layout().objects.filter((x) => x.text).map((x) => x.text);
  const slider = (open = false) => layout().objects.find((x) => x.type === 'slider' && (x.card < 0) === open);
  const actions = () => { const out = []; for (let s = m.ccall('preview_next_action', 'string', [], []); s; s = m.ccall('preview_next_action', 'string', [], [])) out.push(JSON.parse(s)); return out.filter((x) => !x.event); };
  const answer = (call, ok = 1, why = '') => m.ccall('preview_action_response', null, ['number', 'number', 'string'], [call.call_id, ok, why]);
  // The glass inside a box, as one string: equal strings are equal pictures.
  const glass = ({ x1, y1, x2, y2 }) => { const f = m._preview_frame(); let s = ''; for (let y = Math.max(0, y1); y <= Math.min(H - 1, y2); ++y) s += Buffer.from(m.HEAPU8.buffer, f + (y * W + x1) * 4, (Math.min(W - 1, x2) - x1 + 1) * 4).toString('latin1'); return s; };
  const drag = (s, to) => {
    const y = (s.y1 + s.y2) / 2, at = (v) => s.x1 + 12 + v * (s.x2 - s.x1 - 24);
    actions();
    m._preview_touch(at(0.5), y, 1); run(60);
    for (let i = 1; i <= 5; ++i) { m._preview_touch(at(0.5 + (to - 0.5) * i / 5), y, 1); run(40); }
    m._preview_touch(at(to), y, 0); run(40);
    const sent = actions();
    assert.equal(sent.length, 1, 'one action a drag');
    return sent[0];
  };
  const head = () => { const c = card(), s = slider(); return { x1: c.x1, x2: s.x1 - 8, y1: c.y1, y2: c.y2 }; };
  // How many different pictures of the tile's head there are in 1.6 seconds, a whole breath.
  const breaths = () => { const seen = new Set(); for (let i = 0; i < 20; ++i) { run(80); seen.add(glass(head())); } return seen.size; };
  return { m, run, says, layout, card, texts, slider, actions, answer, glass, drag, head, breaths };
}

// 1. The real lamp: the target, a place on the way, the target. Nothing of the tile changes but at the finger.
{
  const l = await lamp();
  const call = l.drag(l.slider(), 0.95), to = Number(call.data.brightness), stood = l.glass(l.card());
  assert.equal(call.service, 'light.turn_on');
  const same = (what) => assert.ok(l.glass(l.card()) === stood, what);
  l.run(420); same('nothing over the tile while Home Assistant is on its way (the screen heard the lamp after 0.59 s)');
  l.answer(call); l.says(to); l.run(1000); same('the lamp says it is there');
  l.says(Math.round(to * 0.7)); l.run(500); same('a place on the way does not show');
  l.says(to); l.run(4000); same('and it stands');
  l.says(60); l.run(200);
  assert.ok(l.glass(l.card()) !== stood, 'a change later shows again');
}
// 2. A slow fade: the slider stands, the tile never breathes; a lamp that stops elsewhere shows where, after three seconds.
{
  const l = await lamp();
  const call = l.drag(l.slider(), 0.95);
  l.answer(call); l.says(140); l.run(400);
  const stood = l.glass(l.card());
  for (let b = 145; b <= 200; b += 5) { l.says(b); l.run(900); assert.ok(l.glass(l.card()) === stood, `at ${b} the slider stands`); }
  l.run(2000); assert.ok(l.glass(l.card()) === stood, 'still standing before three seconds of rest');
  l.run(1000); assert.ok(l.glass(l.card()) !== stood, 'at rest elsewhere: that shows');
  assert.ok(!l.texts().includes('No response'));
}
// 3. Nothing heard: the icon breathes after a second, the slider stays usable, and after ten seconds it goes back and says so.
{
  const l = await lamp();
  const before = l.glass(l.slider());
  const call = l.drag(l.slider(), 0.95), stood = l.glass(l.slider());
  l.run(700); assert.equal(new Set([l.glass(l.head()), (l.run(80), l.glass(l.head()))]).size, 1, 'calm in the first second');
  l.run(300); assert.ok(l.breaths() > 8, 'then the icon breathes');
  assert.ok(l.glass(l.slider()) === stood, 'and the slider stands');
  const again = l.drag(l.slider(), 0.2);
  assert.ok(Number(again.data.brightness) < Number(call.data.brightness), 'dragged again while it waits: out at once');
  l.run(9600); assert.ok(!l.texts().includes('No response'));
  l.run(1200);
  assert.ok(l.texts().includes('No response'), 'after ten seconds it says so');
  assert.ok(l.glass(l.slider()) === before, 'and the slider is back where the lamp was');
  assert.equal(l.breaths(), 1, 'at rest');
  l.run(20000); assert.ok(l.texts().includes('No response'), 'until something is heard');
  l.says(230); l.run(400);
  assert.ok(!l.texts().includes('No response'), 'a lamp that answers late is followed');
  assert.ok(l.glass(l.slider()) !== before);
}
// 4. Heard after all: the breath ends in the whole colour.
{
  const l = await lamp();
  l.drag(l.slider(), 0.95);
  const calm = l.glass(l.head());
  l.run(1700); assert.ok(l.glass(l.head()) !== calm);
  l.says(150); l.run(600);
  assert.ok(l.glass(l.head()) === calm, 'the icon has its whole colour again');
  assert.equal(l.breaths(), 1);
}
// 5. Refused: back at once, and it says why for a moment.
{
  const l = await lamp(), before = l.glass(l.slider());
  l.answer(l.drag(l.slider(), 0.95), 0, 'no'); l.run(500);
  assert.ok(l.glass(l.slider()) === before && l.texts().includes('Refused'));
  l.run(4200); assert.ok(!l.texts().includes('Refused'));
}
// 6. Switched off elsewhere on the way: off at once.
{
  const l = await lamp();
  l.answer(l.drag(l.slider(), 0.95)); l.says(160); l.run(300); l.says(0); l.run(300);
  assert.ok(l.texts().includes('Off'));
}
// 7. A glass of ink does not move: it says that it waits.
{
  const l = await lamp({ inks: 4 });
  const s = l.slider(); l.actions();
  l.m._preview_touch(s.x2 - 20, (s.y1 + s.y2) / 2, 1); l.run(100); l.m._preview_touch(s.x2 - 20, (s.y1 + s.y2) / 2, 0); l.run(100);
  assert.equal(l.actions().length, 1);
  assert.ok(!l.texts().includes('Updating...')); l.run(1500);
  assert.ok(l.texts().includes('Updating...'));
  l.run(9500); assert.ok(l.texts().includes('No response') && !l.texts().includes('Updating...'));
}
// 8. A light that is its own glow breathes with its icon alone, and says No response as any tile.
{
  const l = await lamp({ o: { size: 'square', display: 'glow' } });
  const c = l.card(), y = c.y2 - 20; l.actions();
  l.m._preview_touch(c.x1 + 60, y, 1); l.run(60);
  for (let x = c.x1 + 60; x < c.x2 - 30; x += 30) { l.m._preview_touch(x, y, 1); l.run(40); }
  l.m._preview_touch(c.x2 - 30, y, 0); l.run(700);
  assert.equal(l.actions().length, 1, 'the glow is a slider');
  const top = { x1: c.x1, x2: c.x2, y1: c.y1, y2: Math.round((c.y1 + c.y2) / 2) }, foot = { ...top, y1: top.y2 + 1, y2: c.y2 };
  l.run(600);
  const tops = new Set(), feet = new Set();
  for (let i = 0; i < 20; ++i) { l.run(80); tops.add(l.glass(top)); feet.add(l.glass(foot)); }
  assert.ok(tops.size > 8, 'its icon breathes'); assert.equal(feet.size, 1, 'its light does not');
}
console.log('slow lamp: a slider let go stands through a fade, its icon breathes while nothing is heard, and ten seconds of silence say so');
