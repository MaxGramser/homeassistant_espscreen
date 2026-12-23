// A cover drawn as a window (docs/COVERS.md), by the firmware itself with a finger of software: what a tile draws from
// Home Assistant's device class and from its own choices, how the handle and the cover part when a finger lets go, that a
// finger takes the cover over on its way, that stop and a page turned away leave nothing behind, that a cover that only
// opens and closes is pulled past its middle, that a blind's slats turn in their own window, and that a small board and a
// glass of ink keep their own drawing.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const KIND = { panel: 0, curtain: 1, shade: 2, blind: 3, shutter: 4, awning: 5, garage: 6, gate: 7 };
const WAY = { top: 0, bottom: 1, sides: 2, left: 3, right: 4 }, STYLE = { flat: 1, window: 2, real: 3 };
const near = (a, b, by, what) => assert.ok(Math.abs(a - b) <= by, `${what}: ${a}, wanted ${b}`);

async function screen(width, height, dpi, columns, rows, inks = 0, board = undefined) {
  const m = await createFirmware({ board });
  if (inks) m._preview_inks(inks);
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1);
  let ms = 0;
  const tick = (n = 1, step = 33) => { for (let i = 0; i < n; i++) { ms += step; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
  const receive = connection(m);
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const covers = (card = 0) => layout().objects.filter((o) => o.cover && o.card === card);
  const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], [])); ) out.push(JSON.parse(a)); return out; };
  const said = (tile, state, a) => receive({ op: 'state', i: 0, entity: tile.entity, name: tile.name, state, a: { ...tile.a, ...a }, x: {} });
  return { m, tick, receive, layout, covers, actions, said };
}
const tile = (device_class, o = {}, a = {}) => ({ entity: 'cover.it', name: 'It', state: 'open', slot: 0,
  a: { current_position: 40, supported_features: 15, device_class, ...a }, o: { controls: 'position', size: 'full', ...o } });

// ---- What is drawn ----
for (const [device, options, kind, way] of [
  ['curtain', {}, 'curtain', 'sides'], ['curtain', { closes: 'left' }, 'curtain', 'left'], ['curtain', { closes: 'top' }, 'curtain', 'sides'],
  ['blind', {}, 'blind', 'top'], ['gate', {}, 'gate', 'left'], ['awning', {}, 'awning', 'top'], ['door', {}, 'panel', 'top'],
  ['shade', { cover_kind: 'curtain', closes: 'right' }, 'curtain', 'right'],
]) {
  const s = await screen(480, 480, 170, 2, 3);
  configure(s.receive, 'One', 1, [tile(device, options)]);
  s.tick(20);
  const [view] = s.covers();
  assert.ok(view, `${device}: a window on the tile`);
  assert.deepEqual([view.cover.kind, view.cover.way, view.cover.style], [KIND[kind], WAY[way], STYLE.window], `${device} ${JSON.stringify(options)}`);
  near(view.cover.drawn, 40, 0.1, `${device}: it stands where Home Assistant has it`);
}
// The style: by itself a window, flat on a lite board, and the tile's own choice on every glass that has them. The flash
// decides and not the glass: the CYD and the Waveshare 2.8 have the same one, and only the second has the windows.
for (const [shape, style] of [[[480, 480, 170, 2, 3], 'window'], [[1280, 800, 149, 5, 4], 'window'],
  [[320, 240, 143, 2, 3, 0, 'cyd'], 'flat'], [[320, 240, 143, 2, 3, 0, 'waveshare28'], 'window']]) {
  for (const chosen of [undefined, 'flat', 'window', 'real']) {
    const s = await screen(...shape);
    configure(s.receive, 'One', 1, [tile('curtain', chosen ? { cover_look: chosen } : {})]);
    s.tick(20);
    const [view] = s.covers();
    assert.equal(view?.cover.style, STYLE[style === 'flat' ? 'flat' : chosen ?? style], `${shape[6] ?? shape.slice(0, 2)}: ${chosen ?? 'by itself'}`);
  }
}
// A glass of ink has no windows and nothing that moves.
{
  const s = await screen(800, 480, 124, 4, 4, 4);
  configure(s.receive, 'One', 1, [tile('curtain')]);
  s.tick(20);
  assert.equal(s.layout().objects.filter((o) => o.cover).length, 0, 'ink keeps its levels');
}

// ---- A finger ----
{
  const s = await screen(480, 480, 170, 2, 3), it = tile('curtain', { closes: 'left' });
  configure(s.receive, 'One', 1, [it]);
  s.tick(20);
  const [w] = s.covers(), y = (w.y1 + w.y2) / 2, width = w.x2 - w.x1 + 1;
  const now = () => s.covers()[0].cover;
  // It takes the handle beside its middle and drags it open: nothing jumps, both follow, nothing goes out.
  let x = w.x1 + width * 0.55;
  s.m._preview_touch(x, y, 1); s.tick(3);
  near(now().handle, 40, 0.1, 'a finger that lands moves nothing');
  while (x > w.x1 + width * 0.3) { x -= 8; s.m._preview_touch(x, y, 1); s.tick(1); }
  const held = now();
  assert.ok(held.handle > 55, `dragged open: ${held.handle}`);
  near(held.drawn, held.handle, 0.1, 'the cover follows the finger');
  assert.deepEqual(s.actions(), [], 'nothing goes out while the finger holds it');
  // Let go: the handle stays, the cover glides back to where it is, one action.
  s.m._preview_touch(x, y, 0); s.tick(1);
  for (let i = 0; i < 40; i++) { near(now().handle, held.handle, 1, 'the handle stays where it was let go'); s.tick(1); }
  near(now().drawn, 40, 0.6, 'the cover is where Home Assistant has it');
  const sent = s.actions();
  assert.deepEqual(sent.map((a) => a.service), ['cover.set_cover_position']);
  near(Number(sent[0].data.position), held.handle, 0.6, 'what was sent is where the handle stands');
  // On its way: the cover glides between reports and the handle waits.
  s.said(it, 'opening', { current_position: 50 }); s.tick(4);
  assert.equal(now().moving, 1);
  assert.ok(now().drawn > 40 && now().drawn < 50, `it glides: ${now().drawn}`);
  s.tick(60);
  near(now().drawn, 50, 0.2, 'it is where it was reported');
  near(now().handle, held.handle, 1, 'the handle still waits');
  // A finger takes it over on its way, from where the handle stands.
  x = w.x1 + width * (1 - now().handle / 100);
  s.m._preview_touch(x, y, 1); s.tick(2);
  for (let i = 0; i < 12; i++) { x += 12; s.m._preview_touch(x, y, 1); s.tick(1); }
  s.m._preview_touch(x, y, 0); s.tick(20);
  const again = s.actions();
  assert.deepEqual(again.map((a) => a.service), ['cover.set_cover_position'], 'sent elsewhere on its way');
  assert.ok(Number(again[0].data.position) < held.handle - 10);
  // It is there: the two meet, and the chevrons are gone.
  s.said(it, 'open', { current_position: Number(again[0].data.position) }); s.tick(60);
  near(now().handle, now().drawn, 0.1, 'there: handle and cover are one');
  assert.equal(now().moving, 0);
  // A tap sends it to the place it touched.
  s.m._preview_touch(w.x1 + width * 0.25, y, 1); s.tick(2); s.m._preview_touch(w.x1 + width * 0.25, y, 0); s.tick(20);
  const tapped = s.actions();
  assert.equal(tapped.length, 1);
  assert.ok(Number(tapped[0].data.position) > 65, `a tap near the open end: ${tapped[0].data.position}`);
}
// A touch the screen does not take (shorter than a finger's, as a bounce is) sends nothing, and the handle that went
// with it comes back by itself: nobody will say what came of it.
{
  const s = await screen(480, 480, 170, 2, 3), it = tile('curtain', { closes: 'left' });
  configure(s.receive, 'One', 1, [it]);
  s.tick(20);
  const [w] = s.covers(), y = (w.y1 + w.y2) / 2, x = w.x1 + (w.x2 - w.x1) * 0.2;
  s.m._preview_touch(x, y, 1); s.tick(1, 8); s.m._preview_touch(x, y, 0); s.tick(1, 8);
  s.tick(60);
  assert.deepEqual(s.actions(), [], 'a bounce sends nothing');
  near(s.covers()[0].cover.handle, 40, 0.6, 'and leaves the handle where the cover is');
}
// One that only opens and closes: pulled a little nothing goes out and it springs back, past its middle it opens.
{
  const s = await screen(480, 480, 170, 2, 3), it = { ...tile('garage', { controls: 'buttons' }, { supported_features: 11 }), state: 'closed' };
  delete it.a.current_position;
  configure(s.receive, 'One', 1, [it]);
  s.tick(20);
  s.m._preview_card(0); s.tick(20);
  const view = () => s.layout().objects.find((o) => o.cover && o.card < 0);
  const w = view(), x = (w.x1 + w.x2) / 2, height = w.y2 - w.y1;
  const pull = (share) => {
    let y = w.y2 - height * 0.1;
    const to = y - height * share;
    s.m._preview_touch(x, y, 1); s.tick(2);
    while (y > to) { y -= 8; s.m._preview_touch(x, y, 1); s.tick(1); }
    s.tick(10);
    const at = view().cover.handle;
    s.m._preview_touch(x, y, 0); s.tick(40);
    return at;
  };
  near(view().cover.drawn, 0, 0.1, 'closed stands closed');
  const little = pull(0.25);
  assert.ok(little > 2 && little < 20, `it gives way slowly: ${little}`);
  assert.deepEqual(s.actions(), [], 'a short pull sends nothing');
  near(view().cover.handle, 0, 0.6, 'and it is back');
  pull(0.8);
  assert.deepEqual(s.actions().map((a) => a.service), ['cover.open_cover'], 'past its middle it opens');
}
// A blind's slats: a window of their own that a finger turns.
{
  const s = await screen(1024, 600, 170, 3, 3), it = tile('blind', { controls: 'position_tilt' }, { supported_features: 255, current_tilt_position: 20 });
  configure(s.receive, 'One', 1, [it]);
  s.tick(20);
  const slats = () => s.covers().find((o) => o.cover.turns), w = slats();
  assert.ok(w, 'a window for the slats');
  near(w.cover.tilt, 20, 0.5, 'they stand as the blind says');
  const x = (w.x1 + w.x2) / 2;
  s.m._preview_touch(x, (w.y1 + w.y2) / 2, 1); s.tick(2);
  for (let y = (w.y1 + w.y2) / 2; y > w.y1 + 12; y -= 8) { s.m._preview_touch(x, y, 1); s.tick(1); }
  s.m._preview_touch(x, w.y1 + 12, 0); s.tick(30);
  const sent = s.actions();
  assert.deepEqual(sent.map((a) => a.service), ['cover.set_cover_tilt_position']);
  assert.ok(Number(sent[0].data.tilt_position) > 50, `turned open: ${sent[0].data.tilt_position}`);
}
// A blind that only turns its slats: their window alone, in the tile's style, whatever the blind is called; flat keeps its
// bar with the slats on it, and so does a lite board, whatever its glass.
for (const [shape, chosen, windows] of [[[480, 480, 170, 2, 3], undefined, 1], [[480, 480, 170, 2, 3], 'real', 1], [[1280, 800, 149, 5, 4], 'window', 1],
  [[480, 480, 170, 2, 3], 'flat', 0], [[320, 240, 143, 2, 3, 0, 'cyd'], undefined, 0], [[320, 240, 143, 2, 3, 0, 'waveshare28'], undefined, 1]]) {
  const s = await screen(...shape), it = tile('curtain', { controls: 'tilt', ...(chosen ? { cover_look: chosen } : {}) }, { supported_features: 240, current_tilt_position: 70 });
  delete it.a.current_position;
  configure(s.receive, 'One', 1, [it]);
  s.tick(20);
  const views = s.covers();
  assert.equal(views.length, windows, `${shape[6] ?? shape.slice(0, 2)} ${chosen ?? 'by itself'}: ${views.length} windows`);
  if (!windows) continue;
  const [w] = views;
  assert.ok(w.cover.turns, 'the slats');
  assert.equal(w.cover.style, STYLE[chosen ?? 'window'], 'in the tile\'s style');
  near(w.cover.tilt, 70, 0.5, 'at the angle the blind says');
}
console.log('cover window: kinds, sides and styles, the handle and the cover apart, taken over on its way, pulled, its slats, slats alone');
