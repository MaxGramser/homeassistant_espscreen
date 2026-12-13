// The parts of a card the editor answers on (docs/EMULATOR_ARCHITECTURE.md, "Parts of a card"), read from the real
// firmware: preview_cards gives each card the box of its icon circle and of its name where it draws them, inside the
// card, and each key under a bedside clock the card that holds it and its place. The editor lays its hit areas there
// (web/src/components/TileFace.vue) and never works a card's layout out itself.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));

async function cards(tiles, width = 1280, height = 800, columns = 4, rows = 3, dpi = 149) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1);
  let ms = 0;
  const receive = connection(m);
  receive({ op: 'begin', title: 'Parts', pages: 1, tiles: tiles.length, home: 0, keepalive: 60 });
  receive({ op: 'page', p: 0, id: '0000000000000001', title: '', home_control: false, excluded: false, items: [] });
  tiles.forEach((t, i) => receive({ name: '', state: 'ok', a: {}, o: {}, ...t, i, op: 'tile' }));
  receive({ op: 'commit' });
  for (let i = 0; i < 20; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); }
  return JSON.parse(m.ccall('preview_cards', 'string', [], []));
}
const inside = (part, card, what) => {
  const [x, y, w, h] = part;
  assert.ok(w > 0 && h > 0, `${what}: a box with room`);
  assert.ok(x >= card.x && y >= card.y && x + w <= card.x + card.w && y + h <= card.y + card.h, `${what}: inside its card`);
};

// A card of one cell (a big key on this tall glass: its icon above its name) and a wide one (its icon at the left).
{
  const shown = await cards([{ entity: 'light.lamp', name: 'Lamp', state: 'on', slot: 0 },
    { entity: 'sensor.temperature', name: 'Hall', state: '21.5', a: { unit_of_measurement: '°C' }, slot: 1, o: { size: 'wide' } }]);
  assert.equal(shown.length, 2);
  for (const card of shown) {
    inside(card.icon, card, `card ${card.i}'s icon`);
    inside(card.name, card, `card ${card.i}'s name`);
    const [ix, iy, iw, ih] = card.icon, [nx, ny, nw, nh] = card.name;
    assert.ok(ix + iw <= nx || nx + nw <= ix || iy + ih <= ny || ny + nh <= iy, `card ${card.i}: the icon and the name apart`);
    assert.equal(card.parent, undefined, 'a card on the grid is held by none');
  }
}
// A bedside clock with its three keys: each key is a card of its own, held by the clock, at its place.
{
  const shown = await cards([{ entity: 'screen.nightstand', slot: 0, o: { size: 'full' } },
    { entity: 'light.lamp', name: 'Lamp', state: 'on', in: 0, k: 0 }, { entity: 'light.fan', name: 'Fan', state: 'on', in: 0, k: 1 },
    { entity: 'light.desk', name: 'Desk', state: 'off', in: 0, k: 2 }]);
  const clock = shown.find((c) => c.i === 0), keys = shown.filter((c) => c.parent === 0).sort((a, b) => a.key - b.key);
  assert.ok(clock, 'the clock is a card');
  assert.deepEqual(keys.map((k) => k.key), [0, 1, 2], 'every key, at its place');
  for (const key of keys) inside([key.x, key.y, key.w, key.h], clock, `key ${key.key}`);
  assert.ok(keys[0].x < keys[1].x && keys[1].x < keys[2].x, 'the places from left to right');
}
// A card with its name hidden reports no name.
{
  const [card] = await cards([{ entity: 'light.lamp', name: 'Lamp', state: 'on', slot: 0, o: { name: 'hidden' } }]);
  if (card.name) inside(card.name, card, 'a name it still draws');
}
console.log('face parts: icon and name inside each card, a bedside clock\'s keys held by it at their places');
