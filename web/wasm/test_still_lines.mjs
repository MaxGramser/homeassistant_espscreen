// A page that is looked at but not pointed at is a picture (docs/EMULATOR_ARCHITECTURE.md, "A page lives under the
// pointer"): preview_still holds every line too long for its room at its beginning, whatever the time between two frames,
// and lets it roll again. Read from the real firmware's frame: a held page is the same pixels minutes later, also when it
// was held halfway through a name, and a page let go moves.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

for (const [board, width, height, dpi, columns, rows] of [['guition', 480, 480, 170, 2, 3], ['cyd', 320, 240, 143, 2, 3]]) {
  const m = await createFirmware({ board });
  assert.equal(m._preview_init(width, height, dpi, columns, rows), 1);
  const long = { entity: 'switch.long', name: 'A name that is far too long for the card it stands on', state: 'on', a: {}, slot: 0 };
  configure(connection(m), 'Hall', 2, [long, { ...long, entity: 'switch.other', slot: columns * rows }]);
  let ms = 0;
  const step = (delta = 50) => { ms += delta; m._preview_time(ms, 1789401840, 7200); return m._preview_render(); };
  const steps = (n, delta) => { let drawn = 0; for (let i = 0; i < n; i++) drawn += step(delta); return drawn; };
  const glass = () => { const at = m._preview_frame(); return Buffer.from(m.HEAPU8.subarray(at, at + width * height * 4)).toString('base64'); };
  m._preview_still(1);
  steps(10);
  const held = glass();
  steps(300);
  steps(3, 9000);
  assert.ok(glass() === held, `${board}: held, a name stands at its beginning for as long as it is`);
  m._preview_still(0);
  assert.ok(steps(60) > 20, `${board}: let go, it rolls by`);
  assert.ok(glass() !== held, `${board}: and has left its place`);
  m._preview_still(1);
  steps(2);
  assert.ok(glass() === held, `${board}: held halfway, it stands at its beginning again`);
  // A page that comes on the glass is held as well, and one that moves when it comes back moves by itself.
  m._preview_show(1); steps(2);
  const other = glass();
  steps(60);
  assert.ok(glass() === other, `${board}: a page that came while they are held stands too`);
}
console.log('lines held: they stand at their beginning, and roll again once let go');
