// What a finger and an eye meet on a screen, written down so two builds of the firmware can be held against each other
// (tools/compare_glass.py). Every layout is drawn whole; where a layout says `walk`, its first tile's card is opened too
// and everything a finger can press on the tile, on the card and on what the card opens is pressed once: how it looks
// under the finger, what the glass shows afterwards and which actions went to Home Assistant.
//
//   node web/wasm/glass_walk.mjs <folder of a built preview> <list.json> [<folder for pictures> <key> ...]
//
// With WALK_STAY=<ms> every press takes that much more time: the finger stays on the key when WALK_HELD=1, and comes
// down that much later otherwise. Both let go at the same moment, so a slow finger can be held against a quick one
// (compare_glass.py --held).
//
// Writes one JSON line per moment: its key, a number for the pixels, and the actions. With a folder and keys, it writes
// the pixels of those moments there instead (raw, XRGB), for the tool to make pictures of.
import { createHash } from 'node:crypto';
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { connection, configure } from './test_protocol.mjs';

const [folder, list, pictures, ...wanted] = process.argv.slice(2);
const built = resolve(folder);
const { profiles } = JSON.parse(readFileSync(join(built, 'renderer.json'), 'utf8'));
const TIERS = {};
for (const [tier, name] of [['full', 'firmware_preview'], ['lite', 'firmware_preview_lite']])
  TIERS[tier] = [(await import(pathToFileURL(join(built, `${name}.js`)))).default, readFileSync(join(built, `${name}.wasm`))];

const fixture = (name) => JSON.parse(readFileSync(new URL(`../../tests/fixtures/${name}.json`, import.meta.url), 'utf8'));
const HISTORY = fixture('history-card'), LIBRARY = fixture('media-library');
// A picture of the size a screen asked for: a slope in every colour, so a cut or a shift shows.
function picture(w, h) {
  const stride = Math.ceil(w * 3 / 4) * 4, body = Buffer.alloc(54 + stride * h);
  body.write('BM'); body.writeUInt32LE(body.length, 2); body.writeUInt32LE(54, 10); body.writeUInt32LE(40, 14);
  body.writeUInt32LE(w, 18); body.writeUInt32LE(h, 22); body.writeUInt16LE(1, 26); body.writeUInt16LE(24, 28);
  for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) {
    const at = 54 + y * stride + x * 3;
    body[at] = 255 * x / w; body[at + 1] = 255 * y / h; body[at + 2] = 255 - 255 * x / w;
  }
  return body;
}

const EPOCH = 1789401840;
const TICK = 64;            // ms a step of the firmware stands for here
const STAY = Math.round(Number(process.env.WALK_STAY ?? 0) / TICK), HELD = process.env.WALK_HELD === '1';
const BUILT = 8, AFTER = 14; // steps until a page is drawn, and until a tap has run its course

async function start(screen) {
  const profile = profiles.find((made) => made.boards.includes(screen.board));
  const [create, wasmBinary] = TIERS[profile.tier];
  const m = await create({ wasmBinary });
  const pack = readFileSync(join(built, `fonts/${profile.key}.bin`));
  m.HEAPU8.set(pack, m.ccall('preview_fonts', 'number', ['string', 'number'], [profile.key, pack.length]));
  if (screen.inks) m._preview_inks(screen.inks);
  if (m._preview_init(screen.width, screen.height, screen.dpi, screen.columns, screen.rows) !== 1) throw new Error(`${screen.key}: refused`);
  if (screen.pictures === false) m._preview_pictures(0);
  if (screen.dark) m._preview_dark(1);
  m._preview_still(1);
  return m;
}

const lines = [];
const say = (record) => { lines.push(JSON.stringify(record)); if (lines.length > 200) flush(); };
const flush = () => { if (lines.length) process.stdout.write(lines.splice(0).join('\n') + '\n'); };

for (const screen of JSON.parse(readFileSync(list, 'utf8'))) {
  const m = await start(screen);
  let ms = 0, session = 0;
  const tick = (steps) => { for (let i = 0; i < steps; ++i) { ms += TICK; m._preview_time(ms, EPOCH, 7200); m._preview_render(); } };
  const text = (name) => m.ccall(name, 'string', [], []);
  const moment = (key, actions) => {
    const at = m._preview_frame(), pixels = m.HEAPU8.subarray(at, at + screen.width * screen.height * 4);
    const name = `${screen.key} | ${key}`;
    if (pictures) {
      const row = wanted.indexOf(name);
      if (row < 0) return;
      writeFileSync(join(pictures, `${row}.raw`), pixels);
      writeFileSync(join(pictures, `${row}.json`), JSON.stringify({ key: name, width: screen.width, height: screen.height }));
      return;
    }
    say({ key: name, glass: createHash('md5').update(pixels).digest('hex').slice(0, 16), ...(actions?.length ? { actions } : {}) });
  };
  // What the app would answer: a history, a folder of a player's library, a picture. The answer to the last question of
  // a kind is the one a screen gets, and what it draws of it is part of what is held.
  const answer = (ask) => {
    const { entity, view } = ask.data;
    if (ask.service === 'esphome.screen_history') {
      const line = /^(sensor|number|input_number)\./.test(entity) ? HISTORY.line : HISTORY.timeline;
      receive({ ...line, entity, hours: Number(ask.data.hours), view: Number(view) });
    } else if (ask.service === 'esphome.screen_browse') {
      receive({ ...(ask.data.folder === '0' ? LIBRARY.top : LIBRARY.albums), entity, f: Number(ask.data.folder), view: Number(view) });
    } else if (ask.service === 'esphome.screen_camera' && screen.pictures !== false) {
      // Asked as a screen asks an app that reads no questions (picture_question.h, legacy): the pictures of a page's
      // tiles in one, or one entity's own.
      const { tiles, size, atlas } = ask.data, whole = Number(size) || 240;
      const kind = tiles ? 'live' : ask.data.kind ?? { camera: 'full', image: 'full', vacuum: 'vmap' }[entity.split('.')[0]] ?? 'cover';
      const places = atlas ? JSON.parse(atlas) : [];
      const w = Math.max(...places.map((p) => p[0] + p[2]), 0) || whole, h = Math.max(...places.map((p) => p[1] + p[3]), 0) || whole;
      receive({ op: 'camera', t: kind, e: tiles ?? entity, u: `http://firmware-preview.invalid/${String(++asked).padStart(16, 'a')}.bmp`, view: Number(view) });
      tick(13);
      const next = text('preview_next_image');
      if (!next) return;
      const { id } = JSON.parse(next), body = picture(w, h), room = m._preview_image_buffer(id, body.length);
      if (!room) return;
      m.HEAPU8.set(body, room);
      m._preview_image_ready(id, 1);
    }
  };
  let receive, asked = 0;
  const actions = () => {
    const out = [];
    for (let round = 0; round < 3; ++round) {
      const asks = [];
      for (let a; (a = text('preview_next_action'));) { out.push(a); const ask = JSON.parse(a); if (ask.service.startsWith('esphome.screen_')) asks.push(ask); else if (ask.call_id) m.ccall('preview_action_response', null, ['number', 'number', 'string'], [ask.call_id, 1, '']); }
      if (!asks.length) break;
      for (const ask of asks) try { answer(ask); } catch (error) { out.push(`answer refused: ${String(error.message).split('\n')[0]}`); }
      tick(6);
    }
    return out;
  };
  const show = (layout) => {
    // Whatever a press of the page before set going has come to rest: nothing of it is on this one.
    ms += 60000; tick(2);
    const id = (++session).toString(16);
    receive = connection(m, id.padStart(16, '1'), id.padStart(16, '2'));
    configure(receive, 'Audit', layout.pages ?? 1, layout.tiles, layout.sections);
    tick(BUILT);
  };
  // Where a finger can press now: the middle of every part that takes a press, once each.
  const places = () => {
    const report = JSON.parse(text('preview_layout')), found = new Map();
    for (const o of report.objects) {
      if (!o.clickable || (o.x2 - o.x1 + 1) * (o.y2 - o.y1 + 1) > 0.9 * screen.width * screen.height) continue;
      const x = (o.x1 + o.x2) >> 1, y = (o.y1 + o.y2) >> 1;
      if (x >= 0 && y >= 0 && x < screen.width && y < screen.height) found.set(`${x},${y}`, [x, y]);
    }
    return [...found.values()];
  };
  const press = ([x, y], key) => {
    tick(12);  // the firmware takes a second tap this soon for a bounce
    actions();
    if (!HELD) tick(STAY);
    m._preview_touch(x, y, 1); tick(2);
    if (key) moment(`${key} pressed`);
    if (HELD) tick(STAY);
    m._preview_touch(x, y, 0); tick(AFTER);
    const done = actions();
    if (key) moment(`${key} let go`, done);
  };
  for (const layout of screen.layouts) {
    try { show(layout); } catch (error) { say({ key: `${screen.key} | ${layout.key}`, error: String(error.message).split('\n')[0] }); continue; }
    moment(layout.key);
    if (!layout.walk) continue;
    // Each path is walked from a fresh page: a press may change what the next one would find.
    const walk = (name, open, depth) => {
      const reach = (path) => { show(layout); if (open) { m._preview_card(0); tick(6); actions(); } for (const at of path) press(at); };
      reach([]);
      if (open) moment(name);
      const seen = new Set(places().map(String));
      const go = (path, spots, left) => {
        for (const at of spots) {
          reach(path);
          press(at, `${name} > ${[...path, at].join(' > ')}`);
          if (left <= 1) continue;
          const fresh = places().filter((place) => !seen.has(String(place)));
          fresh.forEach((place) => seen.add(String(place)));
          if (fresh.length) go([...path, at], fresh, left - 1);
        }
      };
      go([], places(), depth);
    };
    try {
      walk(`${layout.key}: tile`, false, 1);
      walk(`${layout.key}: card`, true, layout.walk);
    } catch (error) { say({ key: `${screen.key} | ${layout.key}: walk`, error: String(error.message).split('\n')[0] }); }
  }
  flush();
}
flush();
