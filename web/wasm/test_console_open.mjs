// A page opens with its console as it is (components/smart_display/spot_view.cpp): a lamp that went from 20 to 80 % while
// another page was on the glass has its ring at 80 % in the first frame of its page, on a page that was kept and on one
// built anew. A change in sight glides there. Read from the real firmware's frame, with everything that moves moving.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const width = 480, height = 480;
const lamp = (brightness) => ({ entity: 'light.lamp', name: 'Lamp', state: 'on', a: { brightness, supported_color_modes: ['brightness'] } });
const other = { entity: 'switch.other', name: 'Other', state: 'off', a: {} };
const LOW = 51, HIGH = 204;

for (const kept of [4, 0]) {
  const m = await createFirmware();
  m._preview_still(0);
  assert.equal(m._preview_init(width, height, 170, 2, 4), 1);
  m._preview_keep_pages(kept);
  let ms = 0;
  const tick = (delta = 16) => { ms += delta; m._preview_time(ms, 1789401840, 7200); m._preview_render(); };
  const run = (time) => { for (const end = ms + time; ms < end;) tick(); };
  // The console of the first page: the first two of its four rows.
  const console_ = () => { const p = m._preview_frame(), top = 60 * width * 4; return Buffer.from(m.HEAPU8.slice(p + top, p + 220 * width * 4)); };
  const turn = (x, page) => {
    run(500); m._preview_touch(x, height - 22, 1); run(100); m._preview_touch(x, height - 22, 0);
    for (let i = 0; m._preview_page() !== page; i++) { assert.ok(i < 40, `page ${page} opens`); tick(); }
    tick();
  };
  const receive = connection(m);
  configure(receive, 'Console', 2, [{ ...lamp(LOW), slot: 0, o: {} }, { ...other, slot: 8, o: {} }], [[0, 0, 2, 2, '', '', '', 4]]);
  run(3000);
  const low = console_();

  turn(width - 30, 1);
  receive({ op: 'state', i: 0, ...lamp(HIGH) });
  run(1000);
  turn(30, 0);
  const opened = console_();
  run(3000);
  const high = console_();
  assert.ok(!high.equals(low), 'the ring follows its lamp');
  assert.ok(opened.equals(high), `the first frame has the lamp's level (${kept} pages kept)`);

  receive({ op: 'state', i: 0, ...lamp(LOW) });
  run(150);
  const under_way = console_();
  assert.ok(!under_way.equals(high) && !under_way.equals(low), 'in sight it glides');
  run(3000);
  assert.ok(console_().equals(low), 'and comes to rest at its level');
}
console.log('PASS a page opens with its console as it is, kept or built anew; a change in sight glides');
