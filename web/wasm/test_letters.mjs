// The preview draws the letters of every language Tessera has (GitHub #465): a screen carries its own language's script
// alone, the preview draws the screens of all of them (web/wasm/preview_profiles.py, every_script). Every letter of
// every language's screen texts, on each tier of the firmware, in the name and the state of a tile; and on every other
// kind of glass the letters of the scripts beside Latin.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const read = (path) => JSON.parse(readFileSync(new URL(path, import.meta.url), 'utf8'));
const strings = (value) => (typeof value === 'string' ? [value] : value && typeof value === 'object' ? Object.values(value).flatMap(strings) : []);
const lettersOf = (texts) => [...new Set(texts.join('').normalize('NFC'))].filter((c) => /\p{L}/u.test(c));
const languages = readdirSync(new URL('../../screen_manager/translations/', import.meta.url)).filter((name) => name.endsWith('.json')).sort()
  .map((name) => { const file = read(`../../screen_manager/translations/${name}`); return { name, script: file._meta?.script ?? 'latin', letters: lettersOf(strings(file.screen)) }; });
const every = [...new Set(languages.flatMap((language) => language.letters))].sort();
const others = [...new Set(languages.filter((language) => language.script !== 'latin').flatMap((language) => language.letters))].filter((c) => !/\p{Script=Latin}/u.test(c)).sort();
assert.ok(others.length > 40, 'a language of another script is among them');

const W = 480, H = 320, MISSING = '\u{FFFFE}';
async function pictures(board, dpi, letters) {
  const m = await createFirmware({ board });
  assert.equal(m._preview_init(W, H, dpi, 2, 2), 1, board);
  const receive = connection(m), tile = { entity: 'sensor.a', name: 'A', state: 'A', a: {}, o: {}, slot: 0 };
  configure(receive, 'A', 1, [tile]);
  let ms = 0;
  const run = (times) => { for (let i = 0; i < times; ++i) { ms += 40; m._preview_time(ms, 1789401840, 0); m._preview_render(); } };
  run(20);
  // The glass with `text` as the tile's `part`, the rest of the tile the same.
  const drawn = (part, text) => {
    receive({ op: 'state', i: 0, entity: tile.entity, name: tile.name, state: tile.state, a: {}, [part]: text });
    run(3);
    const labels = JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((o) => o.type === 'label').map((o) => o.text);
    assert.ok(labels.includes(text), `${board}: "${text}" stands on the tile as its ${part}`);
    const at = m._preview_frame();
    return Buffer.from(m.HEAPU8.slice(at, at + W * H * 4));
  };
  for (const part of ['name', 'state']) {
    // LVGL draws the same box for every character a font lacks.
    const box = drawn(part, MISSING);
    const boxes = letters.filter((letter) => drawn(part, letter).equals(box));
    assert.deepEqual(boxes, [], `${board}: letters drawn as a box in a tile's ${part}`);
  }
}

const { profiles } = read('../src/wasm/renderer.json'), whole = new Set();
for (const profile of profiles.filter((made) => made.boards.length)) {
  const first = !whole.has(profile.tier);
  whole.add(profile.tier);
  await pictures(profile.boards[0], profile.dpi, first ? every : others.filter((_, i) => i % 8 === 0));
}
assert.equal(whole.size, 2, 'both tiers');
console.log(`letters: ${every.length} of ${languages.length} languages, ${others.length} beside Latin, on ${profiles.length} kinds of glass: ok`);
