// The editor's tiles drawn by the app, for a browser that cannot (docs/EMULATOR_ARCHITECTURE.md, "Who draws"): the
// preview's own firmware under Node. The very files the browser runs, read from the editor's build (static/drawer.json names
// them), so a new tile, a new colour or a plugin draws here the day it draws there, and nothing is made twice.
//
//   node --permission --allow-fs-read=<static> --allow-fs-read=<this folder> draw.mjs <static>
//
// One question a line on stdin, one answer a line on stdout, in the order they came (face_drawer.py asks them). It reads no
// file but the build's, knows no address and no entity, and asks nobody anything: what the firmware wants (a picture, a
// plugin's answer) goes back with the answer, and whoever asks brings it along with the next question.
//
// A question: `glass` (width, height, dpi, columns, rows, inks, pictures, dark, profile), `language`, `settings`, `plugins`
// ([{key, id, module?}], a module as base64 the first time its key is named), `theme` (of the screen, docs/THEMES.md: key, live
// and its letters as `module`), `bundle` (what api/firmware-preview answers
// for a layout: revision, configuration, values), `have` (per page what its picture looked like, so one that did not change is
// not sent again), `offset` (the browser's seconds from UTC).
// `only`: one page alone. `stay`: that page stays on the glass between questions, since a picture on its way is dropped when
// its page is turned, and what the firmware asks is handed over, to be answered with the next question (`packets` and
// `pixels`). `cut`: no page but its cards, each a picture of its own with its parts, as the app keeps them (faces_ahead.py).
// Without `stay` nobody answers now, so what it asks is kept until somebody does: the firmware asks for a picture that was
// not answered again only after ten seconds, and a plugin for what it fetches after minutes.
// The answer: `pages` ([{at, looks, glass, cards, png?}]), `asks` (the firmware's questions) and `images`, each with whom its
// answer is for (`to`).
import { readFileSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { randomBytes } from 'node:crypto';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { crc32, deflateSync, gunzipSync } from 'node:zlib';
import { partsOf } from './parts.mjs';

const built = process.argv[2];
const files = JSON.parse(readFileSync(join(built, 'drawer.json'), 'utf8'));
const unpacked = (name) => gunzipSync(readFileSync(join(built, name)));

// Each tier's firmware: compiled once, and the script Emscripten wrote for it.
const tiers = new Map();
function tier(name) {
  if (!tiers.has(name)) {
    const { binary, script } = files.firmware[name];
    // The script stands packed beside the binary, so it is read and handed over as text. It asks where it stands itself,
    // for a loader of Node's it never uses.
    const text = unpacked(script).toString('utf8').replaceAll('import.meta.url', JSON.stringify(pathToFileURL(join(built, 'drawer.js')).href));
    tiers.set(name, Promise.all([WebAssembly.compile(unpacked(binary)),
      import(`data:text/javascript;base64,${Buffer.from(text).toString('base64')}`).then((module) => module.default)]));
  }
  return tiers.get(name);
}

/** A frame as a PNG, or a piece of it. Quick rather than small: it goes over the home's own network once. */
function png(wide, pixels, { x: left, y: top, w: width, h: height }) {
  const raw = Buffer.allocUnsafe((width * 3 + 1) * height);
  for (let y = 0, to = 0; y < height; y++) {
    raw[to++] = 0;
    for (let x = 0, from = ((top + y) * wide + left) * 4; x < width; x++, from += 4) { raw[to++] = pixels[from]; raw[to++] = pixels[from + 1]; raw[to++] = pixels[from + 2]; }
  }
  const part = (kind, data) => {
    const out = Buffer.alloc(data.length + 12);
    out.writeUInt32BE(data.length, 0); out.write(kind, 4, 'latin1'); data.copy(out, 8);
    out.writeUInt32BE(crc32(out.subarray(4, data.length + 8)), data.length + 8);
    return out;
  };
  const head = Buffer.alloc(13);
  head.writeUInt32BE(width, 0); head.writeUInt32BE(height, 4); head[8] = 8; head[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), part('IHDR', head), part('IDAT', deflateSync(raw, { level: 3 })), part('IEND', Buffer.alloc(0))]);
}

// The plugins' modules by their key, as they came in.
const modules = new Map();
// The firmwares that stand ready, the one asked last at the end: one per glass, language and set of plugins. Two, so the
// overview and an open screen, or two browsers, do not make each other's anew all the time.
const KEEP = 2;
const ready = new Map();
async function firmwareFor({ glass, language, plugins = [], theme = null }) {
  const { width, height, dpi, columns, rows, inks, pictures, profile } = glass;
  const key = JSON.stringify([width, height, dpi, columns, rows, inks, pictures, profile, language, plugins.map((plugin) => plugin.key), theme?.key]);
  for (const plugin of [...plugins, ...(theme ? [theme] : [])]) if (plugin.module) modules.set(plugin.key, Buffer.from(plugin.module, 'base64'));
  const had = ready.get(key);
  if (had) { ready.delete(key); ready.set(key, had); return had; }
  while (ready.size >= KEEP) ready.delete(ready.keys().next().value);
  const known = files.profiles.find((one) => one.key === profile);
  if (!known) throw new Error(`no glass ${profile}`);
  const [compiled, create] = await tier(known.tier);
  const module = await new Promise((made, failed) => {
    create({ instantiateWasm(imports, take) { WebAssembly.instantiate(compiled, imports).then((instance) => take(instance, compiled)).catch(failed); return {}; } }).then(made, failed);
  });
  const pack = unpacked(files.fonts[profile]), room = module.ccall('preview_fonts', 'number', ['string', 'number'], [profile, pack.length]);
  if (!room) throw new Error(`the fonts of ${profile} are not this firmware's`);
  module.HEAPU8.set(pack, room);
  if (theme && module._preview_theme_fonts) {
    module.ccall('preview_theme', 'number', ['string'], [JSON.stringify(theme.live)]);
    const letters = modules.get(theme.key), place = letters?.length ? module._preview_theme_fonts(letters.length) : 0;
    if (place) module.HEAPU8.set(letters, place);
  }
  const own = [];
  for (const { id, key: name } of plugins) {
    const path = `/plugin-${id}.wasm`;
    try {
      module.FS.writeFile(path, modules.get(name));
      await module.loadDynamicLibrary(path, { loadAsync: true, global: true, nodelete: true });
      own.push([path, id]);
    } catch { // A module that does not link leaves a firmware that cannot be trusted: it is made anew without that plugin.
      return firmwareFor({ glass, language, theme, plugins: plugins.filter((other) => other.id !== id) });
    }
  }
  module._preview_inks(inks);
  if (!module._preview_init(width, height, dpi, columns, rows)) throw new Error('no such glass');
  for (const [path, id] of own) module.ccall('preview_plugin', 'number', ['string', 'string', 'string'], [path, id, language]);
  module._preview_pictures(pictures ? 1 : 0);
  // Pictures, never a screen: names stand at their beginning.
  module._preview_still(1);
  // `name`: whom a plugin's answer is for, which is of use to this firmware whatever layout it has by then; a picture is for
  // the conversation about one layout (`session`). `asks`, `images`: what it asked and nobody was handed yet; `out`:
  // how many of a plugin's questions are handed over and not answered.
  const made = { module, name: randomBytes(8).toString('hex'), revision: '', session: '', sequence: 0, sent: new Map(), stood: null, asks: [], images: [], out: 0, offset: 0 };
  ready.set(key, made);
  return made;
}

// Time that was handed to the firmware rather than waited for (`only`): it asks for a picture once its page stood still for
// most of a second.
let ahead = 0;
const time = (of, more = 0) => of.module._preview_time(Math.floor(performance.now() + (ahead += more)), Math.floor(Date.now() / 1000), of.offset);
const receive = (of, packet) => of.module.ccall('preview_receive', 'string', ['string'], [JSON.stringify({ ...packet, v: 2 })]);
function deliver(of, packet) {
  const said = receive(of, { ...packet, session: of.session, seq: ++of.sequence, rev: of.revision });
  if (said !== 'Synced' && said !== 'Loading tiles') throw new Error(said);
}
/** What a value is of: the tile, the page or the plugin's entity it names. */
const keyOf = (packet) => `${packet.op}:${packet.i ?? packet.p ?? ''}:${packet.m?.at ?? ''}`;
const PASSES = 3, STEP = 100, STEPS = 14;
const ofPlugin = (asked) => asked.service === 'esphome.screen_plugin';
// Every page but the one on the glass, on the largest board (page_protocol.h MAX_PAGES).
const KEPT_PAGES = 31;
async function draw(question) {
  const { glass, language, settings, bundle, have = [], offset = 0, only = -1, stay = false, cut = false, packets = [], pixels = [] } = question;
  const one = await firmwareFor(question), { module } = one;
  const call = (name, returns, types, values) => module.ccall(name, returns, types, values);
  one.offset = offset;
  // An editor that is left open asks what its tiles read now, four times a minute, and mostly they read the same. Then the
  // pages stand as they were, and a small computer draws nothing: for as long as no value came in, the minute is the same (a
  // clock) and the asker has every page. What moves by itself within a minute (a plugin's countdown) waits for the next.
  const look = JSON.stringify([language, glass.dark, settings, offset, Math.floor(Date.now() / 60000)]);
  const news = bundle.revision !== one.revision || bundle.values.some((packet) => one.sent.get(keyOf(packet)) !== JSON.stringify(packet));
  if (!news && !cut && only < 0 && !packets.length && one.stood?.look === look && one.stood.pages.length === have.length && one.stood.pages.every((page) => page.looks === have[page.at])) {
    return { pages: one.stood.pages, asks: [], images: [] };
  }
  one.stood = null;
  const listen = () => {
    for (let text; (text = call('preview_next_action', 'string', [], [])); ) {
      const asked = JSON.parse(text);
      if (asked.event && (asked.service === 'esphome.screen_camera' || ofPlugin(asked))) one.asks.push({ ...asked, to: ofPlugin(asked) ? one.name : one.session });
      else call('preview_action_response', null, ['number', 'number', 'string'], [asked.call_id, 0, '']);
    }
    for (let text; (text = call('preview_next_image', 'string', [], [])); ) one.images.push({ ...JSON.parse(text), to: one.session });
  };
  call('preview_language', 'number', ['string'], [language]);
  module._preview_dark(glass.dark ? 1 : 0);
  call('preview_settings', null, ['string'], [JSON.stringify({ name: settings.name, firmware: '', online: true, values: settings.values })]);
  time(one);
  let anew = false;
  if (bundle.revision !== one.revision) {
    const said = receive(one, { op: 'hello', request: randomBytes(8).toString('hex'), features: ['pictures', 'words_shade'] });
    if (!/^Session:[0-9a-f]{16}$/.test(said)) throw new Error(said);
    // One that does not take its layout is not kept (below), so from here on it has it.
    one.revision = bundle.revision; one.session = said.slice(8); one.sequence = 0; one.sent.clear();
    // A picture asked for the layout before is of no interest any more; what a plugin asked is, whatever layout there is.
    listen();
    one.asks = one.asks.filter(ofPlugin); one.images = [];
    module._preview_keep_pages(0);
    for (const packet of bundle.configuration) deliver(one, packet);
    anew = true;
  }
  for (const packet of bundle.values) {
    const text = JSON.stringify(packet), key = keyOf(packet);
    if (one.sent.get(key) === text) continue;
    deliver(one, packet);
    one.sent.set(key, text);
  }
  deliver(one, { op: 'ping' });
  // A page out of sight keeps its cards and their pictures, as the browser's preview does: only from the layout on, which
  // else is built under its own screen.
  if (anew) module._preview_keep_pages(KEPT_PAGES);
  // An answer goes to the firmware that asked, also when this question is about another one. One for a conversation that is
  // over, or that the firmware no longer waits for, is simply not there; no `packet`: there is none, and nobody waits for it.
  for (const { to, packet } of packets) {
    const whose = to === one.session ? one : [...ready.values()].find((other) => other.name === to);
    if (!whose) continue;
    if (to === whose.name) { whose.out -= 1; whose.stood = null; }
    if (packet) { time(whose); try { deliver(whose, packet); } catch { /* asked again by itself */ } }
  }
  for (const { to, id, bytes } of pixels) {
    if (to !== one.session) continue;
    const data = Buffer.from(bytes, 'base64'), room = data.length ? module._preview_image_buffer(id, data.length) : 0;
    if (room) module.HEAPU8.set(data, room);
    time(one);
    module._preview_image_ready(id, room ? 1 : 0);
  }
  // While a plugin's question is out its cards wait for the answer, as one that waits for its picture does
  // (web/src/components/FirmwarePreview.vue capture): what is kept of a card is its answer, not the moment before it.
  const cardsNow = () => {
    listen();
    const asking = one.out > 0 || one.asks.some(ofPlugin);
    return JSON.parse(call('preview_cards', 'string', [], [])).map(({ moves: _moves, ...card }) => (asking && card.plugin ? { ...card, wait: true } : card));
  };
  const pages = [];
  for (let at = only >= 0 ? only : 0; at < have.length; at++) {
    if (!(stay && module._preview_page() === at) && !module._preview_show(at)) break;
    for (let pass = 0; pass < PASSES; pass++) { time(one); module._preview_render(); }
    let cards = cardsNow();
    if (stay) for (let step = 0; step < STEPS && !one.asks.length && !one.images.length && cards.some((card) => card.wait); step++) { time(one, STEP); module._preview_render(); cards = cardsNow(); }
    const from = module._preview_frame(), frame = module.HEAPU8.subarray(from, from + glass.width * glass.height * 4), looks = crc32(frame);
    if (cut) cards = cards.map((card) => (card.wait || card.parent !== undefined ? card : { ...card, parts: partsOf(card, cards), png: png(glass.width, frame, card).toString('base64') }));
    const whole = !cut && looks !== have[at] ? { png: png(glass.width, frame, { x: 0, y: 0, w: glass.width, h: glass.height }).toString('base64') } : {};
    pages.push({ at, looks, glass: module._preview_glass(), cards, ...whole });
    if (only >= 0) break;
  }
  if (!cut && only < 0 && !pages.some((page) => page.cards.some((card) => card.wait))) one.stood = { look, pages: pages.map(({ png: _png, ...page }) => page) };
  const handed = stay ? { asks: one.asks.splice(0), images: one.images.splice(0) } : { asks: [], images: [] };
  one.out += handed.asks.filter(ofPlugin).length;
  return { pages, ...handed };
}

let turn = Promise.resolve();
createInterface({ input: process.stdin }).on('line', (line) => {
  turn = turn.then(async () => {
    const question = JSON.parse(line);
    let answer;
    try { answer = await draw(question); } catch (error) { ready.clear(); answer = { error: String(error?.message ?? error) }; }
    process.stdout.write(`${JSON.stringify({ id: question.id, ...answer })}\n`);
  });
}).on('close', () => { void turn.then(() => process.exit(0)); });
