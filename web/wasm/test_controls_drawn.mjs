// What the editor draws on a tile is on the glass: every control set a wide tile may have is drawn on every board's
// glass, both ways up, on every grid its owner may choose. The editor draws a wide tile's control whatever the grid, so
// a firmware that leaves it out says something else than the editor: a grid of one column lost all of them (a reTerminal
// Sticky standing up, 2026-12-03).
// A card too narrow for its control beside a name is drawn without it by the firmware and by the editor alike (with_panel,
// card-layout.ts panelFits): the densest grids of a 4-inch 480 x 320 (NARROW). A mode bar needs two fingers of room and is
// absent in the editor too without them (climate_tile::bar_room, ui-scale.ts modeBar).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const boards = JSON.parse(readFileSync(new URL('../../screen_manager/app/boards.json', import.meta.url)));
const NUMBER = { min: 0, max: 10, step: 1, mode: 'slider' };
const TYPES = {
  climate: ['cool', { hvac_modes: ['off', 'cool', 'heat'], temperature: 20, current_temperature: 22, min_temp: 16, max_temp: 30, target_temp_step: 1, supported_features: 425 }, ['setpoint']],
  light: ['on', { supported_color_modes: ['brightness'], brightness: 128 }, ['toggle', 'brightness', 'inline']],
  cover: ['open', { supported_features: 15, current_position: 60 }, ['position', 'buttons', 'inline']],
  fan: ['on', { supported_features: 49, percentage: 50 }, ['toggle', 'speed', 'inline']],
  humidifier: ['on', { humidity: 50, min_humidity: 30, max_humidity: 80 }, ['setpoint', 'slider', 'toggle']],
  input_number: ['5', NUMBER, ['stepper', 'slider', 'inline']],
  select: ['a', { options: ['a', 'b', 'c'] }, ['stepper']],
  media_player: ['playing', { supported_features: 152461, volume_level: 0.4, media_title: 'Song' }, ['volume', 'playback', 'inline']],
  switch: ['on', {}, ['toggle']], script: ['off', {}, ['run']],
};
const grids = new Map();
for (const [key, board] of Object.entries(boards)) {
  if (!key.startsWith('packages/')) continue;
  for (const [way, own] of Object.entries(board.orientations ?? { landscape: board })) {
    const width = own.width ?? board.width, height = own.height ?? board.height, rows = own.rows ?? board.rows;
    const most = own.max ?? [own.columns ?? board.columns, rows];
    for (let columns = 1; columns <= most[0]; columns++)
      for (const r of new Set([rows, most[1]]))
        grids.set([width, height, board.dpi, board.look, columns, r].join(), { name: `${key.slice(9, -5)} ${way}`, width, height, dpi: board.dpi, columns, rows: r });
  }
}
const NARROW = new Set(['hosyond40 landscape 5', 'hosyond40 portrait 3']);
let drawn = 0;
const missing = [];
for (const g of grids.values()) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(g.width, g.height, g.dpi, g.columns, g.rows), 1);
  let ms = 0, n = 0;
  // What a finger works on the tile: its sliders and keys.
  const worked = (domain, size, options) => {
    const [state, a] = TYPES[domain];
    configure(connection(m, (++n).toString(16).padStart(16, '1'), (n + 9000).toString(16).padStart(16, '2')), 'All', 1,
      [{ entity: `${domain}.x`, name: 'Living room', state, slot: 0, o: { size, ...options }, a }]);
    for (let i = 0; i < 5; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); }
    const l = JSON.parse(m.ccall('preview_layout', 'string', [], [])), root = l.objects.find((o) => o.id === l.cards[0].object);
    return l.objects.filter((o) => o.id !== root.id && o.card === root.card && (o.type === 'slider' || o.clickable)).length;
  };
  for (const size of g.columns > 2 ? ['wide', '3x1'] : ['wide'])
    for (const [domain, [, , sets]] of Object.entries(TYPES)) {
      const plain = worked(domain, size, { controls: 'none' });
      for (const set of sets) {
        if (worked(domain, size, set === 'inline' ? { inline: 'slider' } : { controls: set }) > plain) ++drawn;
        else if (!NARROW.has(`${g.name} ${g.columns}`)) missing.push(`${g.name} ${g.columns}x${g.rows}: ${size} ${domain} ${set}`);
      }
    }
}
assert.deepEqual(missing, [], 'every control the editor draws on a wide tile is on the glass');
console.log(`controls: ${drawn} on wide tiles of ${grids.size} glasses and grids, each drawn as the editor draws it`);
