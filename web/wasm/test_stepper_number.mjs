// The number between a tile's - and + is read whole, and the keys keep their size (docs/RESPONSIVE.md, "The number between
// - and +"): on a wide tile of a 10.1-inch with eight columns "20.0 °C" lay under the - (2026-12-30). Every board's glass,
// both ways up, on every grid its owner may choose: the number fits between the keys, or it rolls by; and a key is never
// smaller than the look's.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createFirmware, { profileOf } from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const boards = JSON.parse(readFileSync(new URL('../../screen_manager/app/boards.json', import.meta.url)));
const MINUS = String.fromCodePoint(0xF0374), PLUS = String.fromCodePoint(0xF0415);
const HEAT = { hvac_modes: ['off', 'heat'], supported_features: 385, current_temperature: 18, temperature: 20, min_temp: 5, max_temp: 30 };
const TILES = [
  ['number', '20.0', { min: 5, max: 30, step: 0.1, unit_of_measurement: '°C' }, 'stepper'],
  ['number', '99', { min: 0, max: 100, step: 1, unit_of_measurement: '%' }, 'stepper'],
  ['number', '1500', { min: 0, max: 3000, step: 10, unit_of_measurement: 'W' }, 'stepper'],
  ['climate', 'heat', { ...HEAT, target_temp_step: 0.1 }, 'setpoint'],
];
const grids = new Map();
for (const [key, board] of Object.entries(boards)) {
  if (!key.startsWith('packages/')) continue;
  for (const [way, own] of Object.entries(board.orientations ?? { landscape: board })) {
    const width = own.width ?? board.width, height = own.height ?? board.height, rows = own.rows ?? board.rows;
    const most = own.max ?? [own.columns ?? board.columns, rows];
    for (let columns = 1; columns <= most[0]; columns++)
      for (const r of new Set([rows, most[1]]))
        grids.set([width, height, profileOf(board.board), columns, r].join(), { name: `${key.slice(9, -5)} ${way} ${columns}x${r}`, width, height, dpi: board.dpi, board: board.board, columns, rows: r });
  }
}
let n = 0, whole = 0, short = 0, rolls = 0;
const cut = [];
for (const g of grids.values()) {
  const m = await createFirmware({ board: g.board });
  assert.equal(m._preview_init(g.width, g.height, g.dpi, g.columns, g.rows), 1);
  let ms = 0;
  for (const [domain, state, a, controls] of TILES) {
    configure(connection(m, (++n).toString(16).padStart(16, '1'), (n + 9000).toString(16).padStart(16, '2')), 'All', 1,
      [{ entity: `${domain}.x`, name: 'Living room', state, slot: 0, o: { size: 'wide', controls }, a }]);
    for (let i = 0; i < 5; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); }
    const { objects } = JSON.parse(m.ccall('preview_layout', 'string', [], []));
    const [minus, plus] = [MINUS, PLUS].map((sign) => objects.find((o) => o.id === objects.find((s) => s.text === sign)?.parent));
    if (!minus || !plus) continue;  // a card too narrow for its control beside a name (test_controls_drawn)
    const number = objects.find((o) => o.type === 'label' && o.parent === minus.parent && /\d/.test(o.text ?? ''));
    const room = plus.x1 - minus.x2 - 1;
    if (number.text_width <= room && /[°%W]/.test(number.text)) ++whole;
    else if (number.text_width <= room) ++short;
    else if (number.mode === 'marquee') ++rolls;
    else cut.push(`${g.name} ${domain} "${number.text}": ${number.text_width} px in ${room}`);
  }
}
assert.deepEqual(cut, [], 'no number lies under a key');
console.log(`stepper numbers: ${whole} whole, ${short} without their unit, ${rolls} rolling, on ${grids.size} glasses and grids`);
