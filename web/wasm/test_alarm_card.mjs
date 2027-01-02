// The alarm panel (firmware 0.3.3), read from the real firmware, no line of it quoted: its card offers Home Assistant's
// modes in the frontend's order for what the panel supports (never trigger); disarming with a code opens the keypad and
// sends the code with the action; a refused code becomes the event esphome.screen_alarm_code_refused with the panel, the
// count and the lock, never the code; arming without a required code goes out at once. And the alarm's choices from the
// Events page (docs/ALARM_PANEL.md): a code that sends itself after its length with Delete where OK was, the keypad that
// opens on its own when the alarm goes off and that Back closes, a screen left out that stays quiet, and where the screen
// goes once the alarm is off: the choice where the code was typed, back to what it did on every other screen.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { configure, connection, hashed, SALT } from './test_protocol.mjs';

const BACK = 0xf004d, OK = 0xf012c;
const MODES = [['Home', 0xf068a], ['Away', 0xf099d], ['Night', 0xf1828], ['Vacation', 0xf06bb], ['Custom', 0xf0483], ['Disarmed', 0xf099e]];
const panel = (entity, state, a) => ({ entity, name: entity.split('.')[1], state, o: {}, a });
const TILES = [panel('alarm_control_panel.house', 'armed_away', { code_format: 'number', code_arm_required: false, supported_features: 63 }),
  panel('alarm_control_panel.shed', 'disarmed', { supported_features: 2 })].map((t, slot) => ({ ...t, slot }));

const m = await createFirmware();
assert.equal(m._preview_init(1280, 800, 149, 4, 3), 1);
let ms = 0;
const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); } };
configure(connection(m), 'Alarm', 1, TILES);
tick();
const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
const press = (o) => { tick(10); const x = (o.x1 + o.x2) / 2, y = (o.y1 + o.y2) / 2; m._preview_touch(x, y, 1); tick(2); m._preview_touch(x, y, 0); tick(6); };
const action = () => { const a = m.ccall('preview_next_action', 'string', [], []); return a ? JSON.parse(a) : null; };
const actions = () => { const out = []; for (let a = action(); a; a = action()) out.push(a); return out; };
// The card over the page: its words and icons in their order, and the key a label stands in.
const over = () => {
  const l = layout(), labels = l.objects.filter((o) => o.card < 0 && o.type === 'label' && o.text);
  const keyOf = (label) => { for (let o = label; o; o = l.objects.find((p) => p.id === o.parent)) if (o.clickable) return o; return label; };
  return { labels, words: labels.filter((o) => !o.icon).map((o) => o.text),
    key: (t) => keyOf(labels.find((o) => (o.icon ? o.text.codePointAt(0) === t : o.text === t))) };
};
const open = (slot) => { const l = layout(); press(l.objects.find((o) => o.id === l.cards[slot].object)); assert.ok(over().key(BACK), 'the card is open'); };
const close = () => { while (over().key(BACK)) press(over().key(BACK)); actions(); };

// Every mode the panel supports, in the frontend's order, each with Home Assistant's icon; disarm last.
open(0);
assert.deepEqual(actions(), [], 'a tap opens the card and sends nothing');
const shown = over().labels.map((o) => (o.icon ? o.text.codePointAt(0) : o.text));
const order = MODES.map(([word]) => shown.indexOf(word));
assert.ok(order.every((at, i) => at >= 0 && (i === 0 || at > order[i - 1])), `the modes in Home Assistant's order: ${MODES.map(([w]) => w)}`);
for (const [word, glyph] of MODES) assert.equal(shown[shown.indexOf(word) - 1] === glyph || shown[shown.indexOf(word) + 1] === glyph, true, `${word} has its icon`);
assert.ok(!over().words.some((w) => /trigger/i.test(w)), 'trigger is never a key');

// Disarming with a code: the keypad, the code with the action, and a refusal that never carries it.
press(over().key('Disarmed'));
assert.deepEqual(actions(), [], 'disarming a panel with a code waits for it');
assert.ok(['1', '2', '3', '0'].every((d) => over().words.includes(d)), 'on the keypad');
for (const digit of '1234') press(over().key(digit));
press(over().key(OK));
const sent = actions();
assert.deepEqual(sent.map((a) => [a.service, a.data]), [['alarm_control_panel.alarm_disarm', { entity_id: 'alarm_control_panel.house', code: '1234' }]],
  'the code goes with alarm_disarm');
m.ccall('preview_action_response', null, ['number', 'number', 'string'], [sent[0].call_id, 0, 'Invalid code']);
tick(8);
const refused = actions();
assert.deepEqual(refused.map((a) => [a.service, a.event, a.data]),
  [['esphome.screen_alarm_code_refused', true, { entity_id: 'alarm_control_panel.house', failures: '1', locked: '0' }]],
  'a refused code is an event with the panel, the count and the lock');
assert.ok(!JSON.stringify(refused).includes('1234'), 'never the code');
assert.ok(over().words.includes('Wrong code'), 'and the keypad says so');
close();

// A panel that supports away alone offers away and disarm; arming it needs no code and goes out at once.
open(1);
const words = over().words;
assert.ok(words.includes('Away') && words.includes('Disarmed') && !['Home', 'Night', 'Vacation', 'Custom'].some((w) => words.includes(w)),
  'a panel that arms away alone offers away and disarm');
press(over().key('Away'));
assert.deepEqual(actions().map((a) => [a.service, a.data]), [['alarm_control_panel.alarm_arm_away', { entity_id: 'alarm_control_panel.shed' }]],
  'arming without a required code goes out at once, with no code');

close();

// The alarm's choices from the Events page, which the app gives every tile of it (alarm_screens.py): the house sends its
// code after four digits; the garage is set to leave this screen out when it goes off.
const house = { entity: 'alarm_control_panel.house', name: 'house', state: 'armed_away', o: { send_after: '4' },
  a: { code_format: 'number', code_arm_required: false, supported_features: 63 } };
const garage = { entity: 'alarm_control_panel.garage', name: 'garage', state: 'armed_away', o: { alarm_wake: 'off' },
  a: { code_format: 'number', code_arm_required: false, supported_features: 63 } };
const receive = connection(m, '3333333333333333', '4444444444444444');
configure(receive, 'Alarm', 1, [house, garage].map((t, slot) => ({ ...t, slot })));
// The shed's arming above still waits for its state; after ten seconds without one the screen lets it go.
tick(200);
const glyphs = (code) => over().labels.filter((o) => o.icon && o.text.codePointAt(0) === code);

// Four digits send the code by themselves: no OK key, and Delete (the keyboard's arrow, after the bar's Back) takes back
// one digit.
open(0);
press(over().key('Disarmed'));
assert.equal(glyphs(OK).length, 0, 'a code that sends itself has no OK key');
assert.equal(glyphs(BACK).length, 2, 'Back in the bar and Delete beside 0');
for (const digit of '12') press(over().key(digit));
press(glyphs(BACK).at(-1));
for (const digit of '23') press(over().key(digit));
assert.deepEqual(actions(), [], 'three digits send nothing');
press(over().key('4'));
const typed = actions();
assert.deepEqual(typed.map((a) => [a.service, a.data]), [['alarm_control_panel.alarm_disarm', { entity_id: 'alarm_control_panel.house', code: '1234' }]],
  'the fourth digit sends the code, the deleted one gone');
m.ccall('preview_action_response', null, ['number', 'number', 'string'], [typed[0].call_id, 1, '']);
close();

// An integration that ignores a wrong code and says so (Alarmo, through the app's `af`): the keypad says it at once, and
// a message sent again is no second wrong code. The code above was taken first, so the
// keypad counts from nothing.
for (const state of ['disarmed', 'armed_away']) { receive({ op: 'state', i: 0, entity: house.entity, name: house.name, state, a: house.a }); tick(8); }
actions();
open(0);
press(over().key('Disarmed'));
for (const digit of '9999') press(over().key(digit));
const ignored = actions();
m.ccall('preview_action_response', null, ['number', 'number', 'string'], [ignored[0].call_id, 1, '']);
const told = (af, state = 'armed_away') => { receive({ op: 'state', i: 0, entity: house.entity, name: house.name, state, a: house.a, x: { af } }); tick(4); };
told([71, 'code', '']);
assert.ok(over().words.includes('Wrong code'), 'a code the panel ignored is wrong at once');
assert.deepEqual(actions().map((a) => a.service), ['esphome.screen_alarm_code_refused'], 'and counts once');
told([71, 'code', '']);
assert.deepEqual(actions(), [], 'the same refusal again is not a second one');
close();

// A panel that will not arm because a door is open took the code: the keypad closes, nothing counts, the card says what.
const free = { ...house.a, code_arm_required: true };
receive({ op: 'state', i: 0, entity: house.entity, name: house.name, state: 'disarmed', a: free });
tick(8);
open(0);
press(over().key('Away'));
for (const digit of '1234') press(over().key(digit));
actions();
receive({ op: 'state', i: 0, entity: house.entity, name: house.name, state: 'disarmed', a: free, x: { af: [72, 'open', 'Front door'] } });
tick(4);
assert.ok(over().words.some((w) => w.includes('Open · Front door')), `the card says what is open: ${over().words}`);
assert.deepEqual(actions(), [], 'and no wrong code is counted');
close();
receive({ op: 'state', i: 0, entity: house.entity, name: house.name, state: 'armed_away', a: house.a });
tick(8);

// The house goes off: its card opens by itself as the keypad, without a card with one Disarm key first, and Back closes it.
receive({ op: 'state', i: 0, entity: house.entity, name: house.name, state: 'triggered', a: house.a });
tick(12);
assert.ok(over().key(BACK) && ['1', '5', '0'].every((d) => over().words.includes(d)), 'going off opens the keypad at once');
press(over().key(BACK));
assert.ok(!over().key(BACK), 'Back on that keypad closes the card');

// The garage goes off too: this screen was left out for it, so nothing opens.
receive({ op: 'state', i: 1, entity: garage.entity, name: garage.name, state: 'triggered', a: garage.a });
tick(12);
assert.ok(!over().key(BACK), 'a screen left out for an alarm stays quiet when it goes off');

// A code longer than the four dots it starts with (the garage gives no length): the dots stay in the middle of the keys.
// The codes above may still wait for a state, and no digit counts before the screen lets them go.
for (const [i, t] of [house, garage].entries()) receive({ op: 'state', i, entity: t.entity, name: t.name, state: t.state, a: t.a });
tick(200);
open(1);
press(over().key('Disarmed'));
for (const digit of '123456') press(over().key(digit));
{
  const all = layout().objects, two = over().key('2');
  const round = all.filter((o) => o.type === 'object' && o.x2 - o.x1 === o.y2 - o.y1 && o.x2 - o.x1 <= 30 && o.radius * 2 >= o.x2 - o.x1);
  const dots = round.map((o) => round.filter((other) => other.parent === o.parent && other.y1 === o.y1)).find((row) => row.length === 6);
  const line = over().labels.find((o) => o.text === 'Enter code');
  assert.ok(two && dots && line, 'six dots, the keys and the line');
  const middle = (Math.min(...dots.map((o) => o.x1)) + Math.max(...dots.map((o) => o.x2))) / 2;
  assert.ok(Math.abs(middle - (line.x1 + line.x2) / 2) <= 2, `the dots of a long code stand in the middle: ${middle}`);
}
actions();
close();

// After the right code (alarm_after). Three pages, the house on the first, the alarm comes while page 2 is up.
const after = (choice) => {
  const hex = () => Math.floor(Math.random() * 0xffffffff).toString(16).padStart(8, '0') + '00000001';
  const on = connection(m, hex(), hex());
  const tile = { ...house, slot: 0, o: { send_after: '4', ...(choice ? { alarm_after: choice } : {}) } };
  configure(on, 'Alarm', 3, [tile, { entity: 'light.hall', name: 'Hall', state: 'on', slot: 12, o: {}, a: {} }, { entity: 'light.attic', name: 'Attic', state: 'on', slot: 24, o: {}, a: {} }]);
  tick(20);
  m._preview_show(0);  // the page that was up before would stay, as on a screen
  tick(10);
  const say = (state) => { on({ op: 'state', i: 0, entity: house.entity, name: house.name, state, a: house.a }); tick(4); };
  const page = (n) => { m._preview_show(n); tick(10); };
  const type = () => {
    for (const digit of '1234') press(over().key(digit));
    const [sent] = actions();
    assert.equal(sent.service, 'alarm_control_panel.alarm_disarm');
    m.ccall('preview_action_response', null, ['number', 'number', 'string'], [sent.call_id, 1, '']);
  };
  return { on, say, page, type, at: () => JSON.parse(m.ccall('preview_diagnostics', 'string', [], [])).page, open: () => Boolean(over().key(BACK)) };
};
for (const [choice, lands] of [['', 1], ['1', 0], ['3', 2], ['9', 0]]) {
  const s = after(choice);
  s.page(1);
  s.say('pending');
  tick(10);
  assert.ok(s.open(), 'the keypad came');
  s.type();
  s.say('disarmed');
  assert.ok(s.open() && over().words.some((w) => w.startsWith('Disarmed')), 'for a moment the card says that the alarm is off');
  tick(30);
  assert.ok(!s.open(), `after the code the card goes (${choice || 'back'})`);
  assert.equal(s.at(), lands, `and the screen is on the page of the choice (${choice || 'back'})`);
}
{
  const s = after('stay');
  s.say('pending');
  tick(10);
  s.type();
  s.say('disarmed');
  tick(40);
  assert.ok(s.open(), 'a card that was chosen to stay does');
  close();
}
{
  // Disarmed on another screen: the choice is not for this one, it goes back to its page.
  const s = after('3');
  s.page(1);
  s.say('pending');
  tick(10);
  s.say('disarmed');
  tick(10);
  assert.ok(!s.open() && s.at() === 1, 'a screen that only woke along goes back to its page');
}
{
  // Wrong here, then disarmed elsewhere: this is not the screen the right code was typed on.
  const s = after('3');
  s.page(1);
  s.say('pending');
  tick(10);
  for (const digit of '9999') press(over().key(digit));
  m.ccall('preview_action_response', null, ['number', 'number', 'string'], [actions()[0].call_id, 0, 'Invalid code']);
  tick(4);
  s.say('disarmed');
  tick(10);
  assert.ok(!s.open() && s.at() === 1, 'a wrong code makes no screen the one that goes to the chosen page');
  actions();
}
{
  // A finger while the card says that the alarm is off keeps it; the finger that typed the code does not.
  const s = after('3');
  s.say('pending');
  tick(10);
  s.type();
  s.say('disarmed');
  const word = over().labels.find((o) => !o.icon && o.text.startsWith('Disarmed'));
  m._preview_touch(word.x1 + 4, word.y1 + 4, 1); tick(2); m._preview_touch(word.x1 + 4, word.y1 + 4, 0);
  tick(40);
  assert.ok(s.open(), 'a card somebody touches stays');
  assert.equal(s.at(), 0, 'on the page it was on');
  close();
}
{
  // A card opened by hand stays when the alarm goes off elsewhere, also on a screen it had woken, once closed.
  const s = after('3');
  s.say('pending');
  tick(10);
  close();
  open(0);
  s.say('disarmed');
  tick(40);
  assert.ok(s.open(), 'a card that was closed and opened again stays');
  s.say('pending');
  tick(10);
  s.say('disarmed');
  tick(40);
  assert.ok(s.open(), 'and so does one that stood open when the alarm began to count');
  close();
}

// The screen's own lock (docs/LOCK.md): nothing of it opens by the alarm's code.
const standby = (on) => { m._preview_standby(on); tick(8); };
const lockPad = () => { const words = layout().objects.filter((o) => o.type === 'label').map((o) => o.text); return '1234567890'.split('').every((d) => words.includes(d)); };
const seen = (name) => layout().objects.some((o) => o.type === 'label' && o.text === name);
// The lock's keypad has a Back key as well: the alarm's card is told by its words.
const alarmed = () => ['Pending', 'Disarm', 'Disarmed'].some(seen);
const locks = (s, screen, pages) => { s.on({ op: 'lock', on: screen, pages: pages.map((p) => (p + 1).toString(16).padStart(16, '0')) }); tick(4); };
m.ccall('preview_lock_code', 'number', ['string', 'string'], [SALT, hashed('2580')]);
{
  // The chosen page has a lock: its keypad comes, as after any turn to it.
  const s = after('3');
  locks(s, 0, [2]);
  s.page(1);
  s.say('pending');
  tick(10);
  s.type();
  s.say('disarmed');
  tick(40);
  assert.ok(!alarmed() && s.at() === 2 && lockPad() && !seen('Attic'), 'a page with a lock asks its code after the alarm');
}
for (const typed of [false, true]) {
  // The whole screen was locked, at rest, when the alarm came. Such a screen shows its page, and any touch asks the code.
  const s = after('3');
  locks(s, 1, []);
  standby(1);
  s.say('pending');
  tick(10);
  assert.ok(seen('Disarm') && lockPad(), 'the alarm comes before the lock');
  if (typed) s.type();
  s.say('disarmed');
  tick(40);
  assert.ok(!lockPad(), 'the keypad went');
  assert.equal(s.at(), typed ? 2 : 0, 'the screen is where it goes');
  if (!typed) standby(0);
  tick(10);
  press(layout().objects.find((o) => o.type === 'label' && o.text === (typed ? 'Attic' : 'house')));
  assert.ok(lockPad(), `a locked screen still asks its code after the alarm (${typed ? 'typed here' : 'typed elsewhere'})`);
  assert.deepEqual(actions(), [], 'and that touch changes nothing in the house');
}
for (const choice of ['', 'standby']) {
  // The screensaver: an open screen with a lock closes when it rests, so its lock tells that it did.
  const s = after(choice);
  locks(s, 1, []);
  standby(1);
  standby(0);
  const touch = () => { press(layout().objects.find((o) => o.type === 'label' && o.text === 'house')); return lockPad(); };
  assert.ok(touch(), 'the screen is locked');
  for (const digit of '2580') press(layout().objects.find((o) => o.type === 'label' && o.text === digit));
  tick(10);
  assert.ok(!lockPad(), 'and its code opens it');
  s.say('pending');
  tick(10);
  s.type();
  s.say('disarmed');
  tick(40);
  standby(0);
  press(layout().objects.find((o) => o.type === 'label' && o.text === 'house'));
  assert.equal(lockPad() && !seen('Disarm'), choice === 'standby', `it rested only when that was chosen (${choice || 'back'})`);
  actions();
}
m.ccall('preview_lock_code', 'number', ['string', 'string'], ['', '']);

console.log('alarm card: the modes in order, the keypad, a refused code without the code, arming at once, a code that sends itself, '
  + 'Delete, the keypad at once when it goes off, a screen left out, the dots of a long code');
