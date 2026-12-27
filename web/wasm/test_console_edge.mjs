// The console ends exactly where its instruments do (components/smart_display/module_sections.h), on every grid and glass:
// the editor cuts a card out by its box, and one a pixel lower than the console left a dark line under it.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const GLASSES = [[480, 480, 170, 2, 4, 2], [480, 480, 170, 2, 3, 1], [480, 480, 170, 3, 5, 2], [720, 720, 255, 2, 4, 2],
  [800, 480, 217, 3, 3, 1], [480, 800, 217, 2, 5, 1], [1280, 800, 149, 5, 5, 2], [320, 480, 165, 2, 4, 1], [1024, 600, 170, 4, 4, 1]];
const lamp = (name, slot) => ({ entity: `light.${name}`, name, state: 'on', a: { brightness: 120, supported_color_modes: ['brightness'] }, o: {}, slot });

for (const [W, H, dpi, columns, rows, high] of GLASSES) {
  const m = await createFirmware();
  assert.equal(m._preview_init(W, H, dpi, columns, rows), 1);
  configure(connection(m), 'Edge', 1, [lamp('a', 0), lamp('b', 1)], [[0, 0, columns, high, '', '', '', 4]]);
  for (let ms = 20; ms < 2500; ms += 20) { m._preview_time(ms, 1789401840, 7200); m._preview_render(); }
  const { cards, objects } = JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const frame = m._preview_frame(), light = (y) => m.HEAPU8[frame + (y * W + (W >> 1)) * 4] > 120;
  for (const card of cards.slice(0, 2)) {
    const { y2 } = objects.find((one) => one.id === card.object);
    assert.ok(!light(y2) && light(y2 + 1), `${W} x ${H}, ${columns} x ${rows}: the console ends with its instruments`);
  }
}
console.log('PASS the console ends exactly where its instruments do, on nine grids');
