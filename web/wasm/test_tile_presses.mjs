// A tap and a hold someone chose for a tile that is no button (docs/BUTTON.md, "On any other tile"): it goes to a page,
// lets the app run its action or does the screen's own, in the place of what the tile does by itself, and only there.
// The keys and the slider on the tile keep theirs, what was not chosen stays the tile's, and Ask first says "Tap again"
// on every face a tile has.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const boards = JSON.parse(readFileSync(new URL('../../screen_manager/app/boards.json', import.meta.url)));
const LAMP = { entity: 'light.desk', name: 'Desk', state: 'on', slot: 0, a: { brightness: 128, supported_color_modes: ['brightness'], color_mode: 'brightness' } };
const TEMP = { entity: 'sensor.outside', name: 'Outside', state: '21.5', slot: 0, a: { unit_of_measurement: '°C', device_class: 'temperature' } };
const HEAT = { entity: 'climate.room', name: 'Room', state: 'heat', slot: 0,
  a: { temperature: 20, current_temperature: 19, min_temp: 7, max_temp: 35, target_temp_step: 0.5, hvac_modes: ['off', 'heat'], supported_features: 1 } };
const LOCK = { entity: 'lock.front', name: 'Front door', state: 'locked', slot: 0, a: {} };
const CLOCK = { entity: 'screen.clock', name: '', state: 'ok', slot: 0, a: {} };
const SETTINGS = { entity: 'screen.settings', name: 'Settings', state: 'ok', slot: 0, a: {} };
const GAUGE = { ...TEMP, o: { display: 'meter', meter: 'ring', min: 0, max: 40 } };
// The other faces: a card of its own drawing, a level, a thing to play and a thing to look at.
const MORE = [
  { entity: 'weather.home', name: 'Home', state: 'sunny', slot: 0, a: { temperature: 21, temperature_unit: '°C' }, o: { size: 'wide' } },
  { entity: 'calendar.home', name: 'Calendar', state: 'off', slot: 0, a: {} },
  { entity: 'media_player.tv', name: 'TV', state: 'playing', slot: 0, a: { supported_features: 152461, volume_level: 0.4, media_title: 'Song' } },
  { entity: 'camera.door', name: 'Door', state: 'idle', slot: 0, a: {} },
  { entity: 'cover.blind', name: 'Blind', state: 'open', slot: 0, a: { supported_features: 15, current_position: 50 } },
  { entity: 'vacuum.robot', name: 'Robot', state: 'docked', slot: 0, a: { supported_features: 12316 } },
  { entity: 'scene.movie', name: 'Movie', state: 'unknown', slot: 0, a: {} },
  { entity: 'binary_sensor.door', name: 'Door', state: 'on', slot: 0, a: { device_class: 'door' } },
  { entity: 'person.a', name: 'Someone', state: 'home', slot: 0, a: {} },
];
const PRESSED = 'esphome.screen_button';

for (const key of ['cyd', 'guition', 'jc8012p4a1']) {
  const { width, height, dpi } = boards[key];
  const start = async (tile, o = {}, pages = 2) => {
    const m = await createFirmware({ board: key });
    assert.equal(m._preview_init(width, height, dpi, 2, 3), 1);
    let ms = 0;
    const tick = (duration) => { for (let t = 0; t < duration; t += 10) { ms += 10; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
    configure(connection(m), 'Room', pages, [{ ...tile, o: { ...tile.o, ...o, ...(o.bt || o.bh ? { bk: String(tile.slot) } : {}) } }]);
    tick(1000);
    const state = () => JSON.parse(m.ccall('preview_diagnostics', 'string', [], []));
    const labels = () => JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects.filter((x) => x.type === 'label').map((x) => x.text);
    const actions = () => { const out = []; for (let a; (a = m.ccall('preview_next_action', 'string', [], []));) out.push(JSON.parse(a)); return out; };
    const { x, y, width: w, height: h } = state().tiles[0];
    const at = (fx, fy) => [Math.round(x + w * fx), Math.round(y + h * fy)];
    // A finger on the tile for `stay` ms; what the screen sent on, by service.
    const finger = (stay = 80, spot = at(0.5, 0.5), settle = 900) => {
      tick(700); actions();
      m._preview_touch(...spot, 1); tick(stay); m._preview_touch(...spot, 0); tick(settle);
      return actions();
    };
    return { m, state, labels, finger, tick, at };
  };
  const presses = (sent) => sent.filter((a) => a.service === PRESSED).map((a) => [a.data.key, a.data.press]);
  // A switch is told what it goes to (docs/OPTIMISTIC.md): either way it is one switch.
  const others = (sent) => sent.filter((a) => a.service !== PRESSED && /^(light|lock|climate|homeassistant)\./.test(a.service))
    .map((a) => /^light\.turn_o(n|ff)$/.test(a.service) && a.data.brightness === undefined && a.data.brightness_pct === undefined ? 'light.toggle' : a.service);

  // Every kind of tile goes to a page on a tap, and tells the app of a hold, whatever it does by itself.
  for (const tile of [LAMP, TEMP, HEAT, LOCK, CLOCK, SETTINGS, GAUGE, ...MORE]) {
    const what = `${key}: ${tile.entity}${tile.o ? ` (${tile.o.display})` : ''}`;
    const tapped = await start(tile, { bt: 'p2' });
    const sent = tapped.finger();
    assert.equal(tapped.state().page, 1, `${what}: a tap goes to page 2`);
    assert.deepEqual(others(sent), [], `${what}: and does nothing else`);
    const held = await start(tile, { bh: 'e' });
    assert.deepEqual(presses(held.finger(900)), [['0', 'hold']], `${what}: a hold is the app's to run`);
    const both = await start(tile, { bt: 'e+p2', bh: 'home' });
    assert.deepEqual(presses(both.finger()), [['0', 'tap']], `${what}: an action, then a page`);
    assert.equal(both.state().page, 1, `${what}: an action, then a page`);
  }

  // Without a choice a tile does what it always did; a chosen hold leaves the tap alone, and the other way round.
  {
    const plain = await start(LAMP);
    assert.deepEqual(others(plain.finger()), ['light.toggle'], `${key}: a lamp switches on a tap`);
    plain.finger(900);
    assert.ok(plain.labels().includes('Brightness'), `${key}: and opens its card on a hold`);
    const held = await start(LAMP, { bh: 'p2' });
    assert.deepEqual(others(held.finger()), ['light.toggle'], `${key}: with a hold of its own a lamp still switches on a tap`);
    held.finger(900);
    assert.equal(held.state().page, 1, `${key}: its hold goes to page 2`);
    const tapped = await start(LAMP, { bt: 'e' });
    tapped.finger(900);
    assert.ok(tapped.labels().includes('Brightness'), `${key}: with a tap of its own a lamp still opens its card on a hold`);
  }

  // The tile's own among the choices: its card, its switch and nothing.
  {
    const swapped = await start(LAMP, { bt: 'card', bh: 'toggle' });
    assert.deepEqual(others(swapped.finger(900)), ['light.toggle'], `${key}: a hold that switches`);
    assert.deepEqual(others(swapped.finger()), [], `${key}: a tap that opens the card switches nothing`);
    assert.ok(swapped.labels().includes('Brightness'), `${key}: a tap that opens the card`);
    const still = await start(LAMP, { bt: 'none', bh: 'none' });
    assert.deepEqual([...still.finger(), ...still.finger(900)], [], `${key}: nothing is nothing`);
    assert.ok(!still.labels().includes('Brightness'), `${key}: nothing opens no card`);
    // A hold set to nothing is no hold: the slow finger taps, as on a tile that has none.
    const slow = await start(LAMP, { bh: 'none' });
    assert.deepEqual(others(slow.finger(900)), ['light.toggle'], `${key}: a slow finger taps where a hold does nothing`);
  }

  // Ask first: the first tap says so, on the second line or over a face that has none; the second acts, and a late one
  // asks again.
  for (const tile of [LAMP, TEMP, LOCK, CLOCK, GAUGE]) {
    const what = `${key}: ${tile.entity}${tile.o ? ` (${tile.o.display})` : ''}`;
    const { labels, finger, tick } = await start(tile, { bt: 'e', ask: true });
    assert.deepEqual(presses(finger()), [], `${what}: the first tap asks`);
    assert.ok(labels().includes('Tap again'), `${what}: and says so`);
    assert.deepEqual(presses(finger()), [['0', 'tap']], `${what}: the second acts`);
    assert.ok(!labels().includes('Tap again'), `${what}: and the question is gone`);
    finger(); tick(4200);
    assert.ok(!labels().includes('Tap again'), `${what}: a question nobody answers goes`);
    assert.deepEqual(presses(finger()), [], `${what}: a late tap asks again`);
  }
  // A light that asks before it switches.
  {
    const asks = await start(LAMP, { bt: 'toggle', ask: true });
    assert.deepEqual(others(asks.finger()), [], `${key}: a lamp that asks first`);
    assert.deepEqual(others(asks.finger()), ['light.toggle'], `${key}: switches on the second tap`);
  }

  // The slider and the keys on a tile are no tap on it.
  {
    const slider = await start(LAMP, { bt: 'p2', bh: 'e', size: 'wide', controls: 'brightness' });
    slider.tick(700);
    const track = JSON.parse(slider.m.ccall('preview_layout', 'string', [], [])).objects.find((o) => o.type === 'slider');
    assert.ok(track, `${key}: a lamp with a slider`);
    const y = (track.y1 + track.y2) >> 1, x0 = track.x1 + (track.x2 - track.x1) * 0.4, x1 = Math.round(track.x1 + (track.x2 - track.x1) * 0.8);
    for (let i = 0; i <= 10; ++i) { slider.m._preview_touch(Math.round(x0 + (x1 - x0) * i / 10), y, 1); slider.tick(30); }
    slider.m._preview_touch(x1, y, 0); slider.tick(1500);
    const sent = [];
    for (let a; (a = slider.m.ccall('preview_next_action', 'string', [], []));) sent.push(JSON.parse(a));
    assert.ok(others(sent).includes('light.turn_on'), `${key}: the slider still dims the lamp`);
    assert.equal(slider.state().page, 0, `${key}: and goes to no page`);
    const keys = await start(HEAT, { bt: 'p2', size: 'wide', controls: 'setpoint' });
    const changed = keys.finger(80, keys.at(0.93, 0.5), 2500);
    assert.ok(others(changed).includes('climate.set_temperature'), `${key}: the + of a thermostat's tile still turns it up`);
    assert.equal(keys.state().page, 0, `${key}: and goes to no page`);
    keys.finger(80, keys.at(0.15, 0.5));
    assert.equal(keys.state().page, 1, `${key}: beside its keys the tile goes to page 2`);
  }

  // An entity that is away keeps no tile from going to a page; its own switch waits for it.
  {
    const away = await start({ ...LAMP, state: 'unavailable', a: {} }, { bt: 'p2', bh: 'toggle' });
    assert.deepEqual(others(away.finger(900)), [], `${key}: a lamp that is away switches nothing`);
    away.finger();
    assert.equal(away.state().page, 1, `${key}: and still goes to page 2`);
  }
}
console.log('A tile does what someone chose for its tap and its hold, and its keys keep theirs');
