// A tap is a finger that came down on a part and let go on it, however long it stayed (screen_input::SlowPress,
// kit::taps): a slow finger works every key a quick one does. It is no tap once it slid off, a - or + goes on while it
// is held, and a tile whose hold means nothing is tapped as the finger lifts. Every key of every card held so against
// a quick finger: tools/compare_glass.py --held.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const boards = JSON.parse(readFileSync(new URL('../../screen_manager/app/boards.json', import.meta.url)));
const LAMP = { entity: 'light.desk', name: 'Desk', state: 'on', slot: 0, a: { brightness: 128, supported_color_modes: ['brightness'], color_mode: 'brightness' } };
const HEAT = { entity: 'climate.room', name: 'Room', state: 'heat', slot: 0,
  a: { temperature: 20, current_temperature: 19, min_temp: 7, max_temp: 35, target_temp_step: 0.5, hvac_modes: ['off', 'heat'], supported_features: 1 } };
// A button that lets the app run its action (button.py, wire).
const button = (hold) => ({ entity: 'screen.button', name: 'Scene', state: 'ok', slot: 0, a: {},
  o: { icon: 'F0425', bk: '7', bt: 'e', ...(hold ? { bh: 'e' } : {}) } });

for (const key of ['cyd', 'guition', 'jc8012p4a1']) {
  const { width, height, dpi } = boards[key];
  const start = async (tile, pages = 1) => {
    const m = await createFirmware({ board: key });
    assert.equal(m._preview_init(width, height, dpi, 2, 3), 1);
    let ms = 0;
    const tick = (duration) => { for (let t = 0; t < duration; t += 10) { ms += 10; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
    configure(connection(m), 'Room', pages, [tile]);
    tick(1000);
    const objects = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
    const shows = (words) => objects().some((o) => o.type === 'label' && o.text === words);
    const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], []));) out.push(JSON.parse(a)); return out; };
    // A finger down at `from` for `stay` ms, which lets go at `to`.
    const finger = (from, stay, to = from) => {
      tick(700); actions();
      m._preview_touch(...from, 1); tick(stay);
      if (to !== from) { m._preview_touch(...to, 1); tick(60); }
      m._preview_touch(...to, 0); tick(900);
    };
    const { x, y, width: w, height: h } = JSON.parse(m.ccall('preview_diagnostics', 'string', [], [])).tiles[0];
    return { m, objects, shows, actions, finger, tick, tile: [x + (w >> 1), y + (h >> 1)] };
  };
  const middle = (o) => [(o.x1 + o.x2) >> 1, (o.y1 + o.y2) >> 1];

  // The lamp's card, opened by a hold: its back key closes it for a quick finger and a slow one, not for one that
  // changed its mind.
  {
    const { objects, shows, finger, tile } = await start(LAMP);
    const back = () => middle(objects().filter((o) => o.clickable && o.x1 < width / 6 && o.y1 < height / 5 && o.x2 < width / 3)
      .sort((a, b) => (a.x2 - a.x1) - (b.x2 - b.x1))[0]);
    for (const stay of [80, 450, 2500]) {
      finger(tile, 700);
      assert.ok(shows('Brightness'), `${key}: a hold opens the card of the lamp`);
      finger(back(), stay, [width >> 1, height - 8]);
      if (stay > 400) assert.ok(shows('Brightness'), `${key}: ${stay} ms on the back key and slid off it does nothing`);
      if (shows('Brightness')) finger(back(), stay);
      assert.ok(!shows('Brightness'), `${key}: ${stay} ms on the back key closes the card`);
    }
  }

  // The thermostat's +: one step for a tap and for a finger that lets go before the first repeat, more for a hold.
  {
    const held = async (stay) => {
      const { m, actions, finger, objects, tick } = await start(HEAT);
      m._preview_card(0); tick(600);
      const plus = objects().filter((o) => o.clickable && o.x1 > width / 2 && o.y1 > height / 5 && o.y1 < height * 0.62)
        .sort((a, b) => b.x2 - a.x2 || a.y1 - b.y1)[0];
      finger(middle(plus), stay); tick(2500);
      return Number(actions().filter((a) => a.service === 'climate.set_temperature').at(-1)?.data.temperature);
    };
    assert.equal(await held(80), 20.5, `${key}: a tap on + is one step`);
    assert.equal(await held(450), 20.5, `${key}: 450 ms on + is one step too`);
    assert.ok(await held(1600) >= 21.5, `${key}: + goes on while it is held`);
  }

  // A button without a hold of its own is pressed as a slow finger lifts; with one, the hold is what it does.
  for (const [hold, stay, does] of [[false, 80, 'tap'], [false, 900, 'tap'], [true, 80, 'tap'], [true, 900, 'hold']]) {
    const { actions, finger, tile } = await start(button(hold));
    finger(tile, stay);
    const sent = actions().filter((a) => a.service === 'esphome.screen_button').map((a) => a.data.press);
    assert.deepEqual(sent, [does], `${key}: ${stay} ms on a button ${hold ? 'with' : 'without'} a hold`);
  }
}
console.log('A slow finger works every key a quick one does, and changes its mind by sliding off');
