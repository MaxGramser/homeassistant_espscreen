// What a device is told shows at once, and "No response" when nothing came of it (docs/OPTIMISTIC.md, "A command to a
// device"), on the glass with a finger of software: a thermostat's -/+, a lock, a robot, a timer, a player's track and a
// to-do list. The rules on their own: tests/test_optimistic.cpp.
import assert from 'node:assert/strict';
import { NOW, oneTile } from './one_tile.mjs';

const PLUS = 0xf0415, PLAY = 0xf040a, PAUSE = 0xf03e4, NEXT = 0xf04ad, PREVIOUS = 0xf04ae;
const has = (t, word, open) => t.texts(open).some((x) => x.includes(word));

// ---- A thermostat's + : every tap counts, one action, the number stands ----
{
  const a = { supported_features: 1, temperature: 20, current_temperature: 19, min_temp: 7, max_temp: 35, target_temp_step: 0.5, hvac_modes: ['off', 'heat'] };
  const t = await oneTile({ entity: 'climate.room', state: 'heat', a, o: { size: 'wide', controls: 'setpoint' } });
  const plus = t.key(PLUS);
  t.actions();
  for (let i = 0; i < 3; i++) t.tap(plus);
  assert.ok(has(t, '21.5'), 'three taps, three steps');
  assert.deepEqual(t.actions(), [], 'nothing goes out under the finger');
  t.run(800);
  const [call, more] = t.actions();
  assert.equal(call.service, 'climate.set_temperature'); assert.equal(Number(call.data.temperature), 21.5); assert.ok(!more);
  t.answer(call); t.says('heat'); t.run(3000);
  assert.ok(has(t, '21.5'), 'a report from before it does not take it back');
  t.says('heat', { a: { ...a, temperature: 21.5 } }); t.run(12000);
  assert.ok(has(t, '21.5') && !has(t, 'No response'));
  // The device does nothing with it.
  t.tap(plus); t.run(800); t.answer(t.actions()[0]); t.run(12000);
  assert.ok(has(t, 'No response') && has(t, '21.5') && !has(t, '22'), 'silence: the old number, and it says so');
}
// ---- A lock: "Unlocking" from the second tap, never "Unlocked", and a door that stayed shut says so ----
{
  const t = await oneTile({ entity: 'lock.door', state: 'locked', a: { supported_features: 0 } });
  const unlock = () => { t.actions(); const at = t.middle(t.card()); t.tap(at); t.run(700); t.tap(at); const [call] = t.actions(); assert.equal(call.service, 'lock.unlock'); return call; };
  let call = unlock();
  assert.ok(has(t, 'Unlocking'));
  t.answer(call); t.run(3000);
  assert.ok(has(t, 'Unlocking') && !has(t, 'Unlocked'), '"it worked" is not "it is open"');
  t.says('unlocked'); t.run(300);
  assert.ok(has(t, 'Unlocked'));
  t.says('locked'); t.run(1000);
  call = unlock(); t.answer(call); t.run(10500);
  assert.ok(has(t, 'No response') && !has(t, 'Unlock'), 'it never moved');
  t.says('locked', { a: { supported_features: 0, changed_by: 'x' } }); t.run(300);
  assert.ok(has(t, 'Locked'));
  call = unlock(); t.answer(call, 0, 'no'); t.run(300);
  assert.ok(has(t, 'Refused'));
}
// ---- A robot: sent home it says Returning while it cleans on, and has a minute for it ----
{
  const t = await oneTile({ entity: 'vacuum.robot', state: 'cleaning', a: { supported_features: 4 | 8 | 16 | 4096 | 8192 }, o: { size: 'wide', controls: 'buttons' } });
  t.actions();
  t.tap(t.key(PAUSE));
  assert.ok(has(t, 'Paused'));
  let [call] = t.actions(); assert.equal(call.service, 'vacuum.pause');
  t.answer(call); t.says('cleaning'); t.run(29000);
  assert.ok(has(t, 'Paused'), 'it is asked how it is twice a minute');
  t.says('paused'); t.run(300);
  t.tap(t.key(PLAY)); [call] = t.actions(); assert.equal(call.service, 'vacuum.start');
  assert.ok(has(t, 'Starting'));
  t.answer(call); t.run(61000);
  assert.ok(has(t, 'No response'), 'a minute of nothing');
}
// ---- A tap on the robot's tile: off to work, and home while it works ----
{
  const t = await oneTile({ entity: 'vacuum.robot', state: 'docked', a: { supported_features: 4 | 8 | 16 | 4096 | 8192 } });
  t.actions();
  const at = t.middle(t.card());
  t.tap(at);
  let [call] = t.actions(); assert.equal(call.service, 'vacuum.start');
  assert.ok(has(t, 'Starting'));
  t.answer(call); t.says('cleaning'); t.run(1000);
  t.tap(at); [call] = t.actions(); assert.equal(call.service, 'vacuum.return_to_base');
  assert.ok(has(t, 'Returning'));
}
// ---- A ring in a console: let go, it stays where the finger left it and never goes by the value before ----
{
  const a = { supported_features: 1, temperature: 28, current_temperature: 19, min_temp: 10, max_temp: 30, target_temp_step: 0.5, hvac_modes: ['off', 'heat'] };
  const t = await oneTile({ entity: 'climate.room', state: 'heat', a }, { columns: 2, rows: 4, sections: [[0, 0, 2, 2, '', '', '', 4]] });
  t.run(2000); t.actions();
  const c = t.card(), mid = (c.x1 + c.x2) / 2, r = (c.y2 - c.y1) * 0.36;
  // The upper right of the ring: lit at 28 degrees, dark at what the finger sets on its left side.
  const beyond = { x1: Math.round(mid + r * 0.6), y1: c.y1, x2: c.x2, y2: Math.round(c.y1 + r) };
  const lit = t.glass(beyond), y = Math.round(c.y1 + r * 1.2), x = Math.round(mid - r);
  t.m._preview_touch(x, y, 1); t.run(60);
  for (const up of [4, 8, 12]) { t.m._preview_touch(x, y - up, 1); t.run(60); }
  const dark = t.glass(beyond);
  assert.ok(dark !== lit, 'the ring follows the finger');
  t.m._preview_touch(x, y - 12, 0);
  for (let i = 0; i < 30; ++i) { t.run(20); assert.ok(t.glass(beyond) === dark, `it went by the old value, ${i * 20} ms after the finger`); }
  assert.deepEqual(t.services(), ['climate.set_temperature']);
}
// ---- A timer runs and stands still at once ----
{
  const t = await oneTile({ entity: 'timer.tea', state: 'idle', a: {}, x: { dur: '0:05:00' }, o: { size: 'wide', controls: 'buttons' } });
  t.actions();
  t.tap(t.key(PLAY)); t.run(1500);
  const [call] = t.actions(); assert.equal(call.service, 'timer.start');
  assert.ok(t.texts().some((x) => /4:5\d/.test(x)), `it runs: ${t.texts()}`);
  t.answer(call); t.says('active', { x: { dur: '0:05:00', end: NOW + 303 } }); t.run(1000);
  t.tap(t.key(PAUSE)); t.run(100);
  assert.deepEqual(t.services(), ['timer.pause']);
  const stands = t.texts().join(); t.run(3000);
  assert.equal(t.texts().join(), stands, 'it stands still');
}
// ---- Next: the track fades, three taps are three tracks, and the last of a list comes back by itself ----
{
  const a = (title) => ({ supported_features: 21437, media_title: title, volume_level: 0.3 }), x = (n) => ({ artist: 'Band', dur: 200, pos: 0, at: NOW + n });
  const t = await oneTile({ entity: 'media_player.office', state: 'playing', a: a('One'), x: x(0), o: { size: 'wide', controls: 'playback' } });
  // The words, left of the keys.
  const head = () => t.glass({ ...t.card(), x2: Math.round(t.key(PREVIOUS)[0]) - 30 });
  const calm = head(); t.actions();
  const next = t.key(NEXT);
  t.tap(next); assert.ok(head() !== calm, 'the first tap shows');
  t.run(150); t.tap(next); t.run(150); t.tap(next);
  assert.equal(t.services().length, 3, 'three taps, three tracks');
  t.says('playing', { a: a('Two'), x: x(1) }); t.run(200);
  const two = head();
  t.says('playing', { a: a('Three'), x: x(2) }); t.run(200);
  t.says('playing', { a: a('Four'), x: x(3) }); t.run(200);
  assert.ok(has(t, 'Four'));
  const four = head(); t.run(6000);
  assert.ok(head() === four, 'at rest, and whole');
  t.says('playing', { a: a('Two'), x: x(1) }); t.run(200);
  assert.ok(head() !== two, 'on the way it had stood back');
  const whole = head();
  t.actions(); t.tap(next); const [call] = t.actions(); assert.ok(head() !== whole);
  t.answer(call); t.run(6000);
  assert.ok(head() === whole && !has(t, 'No response'), 'the last of a list: quietly back');
}
// ---- A select in Home Assistant's words (GitHub #606): the tile, its card, and a choice nobody took ----
{
  const a = { options: ['now', 'smart', 'off'] }, ol = ['Fast', 'Smart', 'Paused'];
  const t = await oneTile({ entity: 'select.charge', state: 'now', a, x: { w: 'Fast', ol }, o: { size: 'wide', controls: 'chevrons' } });
  t.actions();
  t.tap(t.key(0xf0142));
  assert.ok(has(t, 'Smart') && !has(t, 'Fast'), `the new word at once: ${t.texts()}`);
  let [call] = t.actions();
  assert.equal(call.service, 'select.select_option'); assert.equal(call.data.option, 'smart', 'the option itself goes out');
  t.answer(call, 0, 'no'); t.run(6000);
  assert.ok(has(t, 'Fast') && !has(t, 'Smart'), `refused: the word it had: ${t.texts()}`);
  const c = t.card(); t.tap([c.x1 + 60, Math.round((c.y1 + c.y2) / 2)]); t.run(500);
  for (const word of ol) assert.ok(has(t, word, true), `the card lists ${word}: ${t.texts(true)}`);
  assert.ok(!has(t, 'now', true));
}
// ---- A tick nobody took ----
{
  const todo = { v: 1, f: 31, n: 2, d: 0, i: [[1, 0, 'Milk'], [2, 0, 'Bread']] };
  const t = await oneTile({ entity: 'todo.shopping', state: '2', a: {}, x: { todo }, o: { size: 'square' } }, { columns: 2, rows: 2 });
  const before = t.glass(t.card()), c = t.card();
  t.all();
  for (let y = c.y1 + 70, sent = 0; !sent && y < c.y2; y += 20) { t.tap([c.x1 + 40, y]); sent = t.all().filter((e) => e.data.a === 'tick').length; }
  t.run(200);
  assert.ok(t.glass(t.card()) !== before, 'the tick shows');
  t.run(13000);
  const says = t.glass(t.card());
  assert.ok(says !== before, 'taken back, and it says why');
  t.says('2', { x: { todo: { ...todo, i: [[1, 0, 'Milk'], [2, 0, 'Bread']], n: 2 } }, a: { x: 1 } }); t.run(500);
  assert.ok(t.glass(t.card()) === before, 'until something is heard');
}
console.log('told: a step, a lock, a robot, a timer, a track and a tick show at once what was asked, and say so when nothing came of it');
