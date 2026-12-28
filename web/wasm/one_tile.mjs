// One tile on a screen, a finger of software and Home Assistant's side of the talk: what a test of a finger's change
// needs (test_slow_lamp.mjs, test_told.mjs).
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

export const W = 800, H = 480, NOW = 1789401840;
// `tile`: a tile as the app sends it (entity, state, a, x, o). `inks`: a glass of ink with that many; `sections`: the page's.
export async function oneTile(tile, { inks = 0, columns = 3, rows = 3, sections } = {}) {
  const m = await createFirmware();
  if (inks) m._preview_inks(inks);
  m._preview_init(W, H, 170, columns, rows);
  const receive = connection(m), t = { name: 'Desk', a: {}, o: {}, ...tile };
  let ms = 0;
  const run = (n) => { for (const end = ms + n; ms < end;) { ms += 20; m._preview_time(ms, NOW + Math.floor(ms / 1000), 0); m._preview_render(); } };
  // Home Assistant says: a state, with other attributes or extras where they change too.
  const says = (state, { a = t.a, x = t.x } = {}) => receive({ op: 'state', i: 0, entity: t.entity, name: t.name, state, a, ...(x ? { x } : {}) });
  configure(receive, 'Tile', 1, [{ ...t, slot: 0 }], sections);
  run(1000);
  const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const card = () => { const l = layout(); return l.objects.find((x) => x.id === l.cards[0].object); };
  // The words on the tile, or on the card over the page.
  const texts = (open = false) => layout().objects.filter((x) => x.text && !x.icon && (x.card < 0) === open).map((x) => x.text);
  const all = () => { const out = []; for (let s = m.ccall('preview_next_action', 'string', [], []); s; s = m.ccall('preview_next_action', 'string', [], [])) out.push(JSON.parse(s)); return out; };
  const actions = () => all().filter((x) => !x.event);
  const services = () => actions().map((x) => x.service);
  const answer = (call, ok = 1, why = '') => m.ccall('preview_action_response', null, ['number', 'number', 'string'], [call.call_id, ok, why]);
  const middle = (o) => [(o.x1 + o.x2) / 2, (o.y1 + o.y2) / 2];
  const tap = ([x, y], hold = 60) => { m._preview_touch(x, y, 1); run(hold); m._preview_touch(x, y, 0); run(140); };
  // The middle of the key a glyph stands on.
  const key = (code, open = false) => middle(layout().objects.find((x) => x.icon && (x.card < 0) === open && x.text.codePointAt(0) === code));
  // The glass inside a box, as one string: equal strings are equal pictures.
  const glass = ({ x1, y1, x2, y2 }) => { const f = m._preview_frame(); let s = ''; for (let y = Math.max(0, y1); y <= Math.min(H - 1, y2); ++y) s += Buffer.from(m.HEAPU8.buffer, f + (y * W + x1) * 4, (Math.min(W - 1, x2) - x1 + 1) * 4).toString('latin1'); return s; };
  return { m, run, says, layout, card, texts, all, actions, services, answer, middle, tap, key, glass };
}
