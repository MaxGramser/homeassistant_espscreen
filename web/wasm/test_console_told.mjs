// A finger on the console shows at once (components/smart_display/spot_view.cpp, docs/OPTIMISTIC.md): after a tap an
// instrument stands as it will when Home Assistant reports what was asked, before Home Assistant said anything, and it
// says so when nothing came of it. The picture after the tap is held against the picture of the report itself. The words
// under a ring are drawn and no objects, so everything is read from the glass.
import assert from 'node:assert/strict';
import { oneTile } from './one_tile.mjs';

const VOLUME = 4, PAUSE = 1, PLAY = 16384;
// The tile on a page's console, its middle to tap, and the picture of the whole instrument. What moves by itself stands
// still, so two pictures of one state are equal, and a tap waits until the shade of the press is gone.
async function ring(tile) {
  const t = await oneTile(tile, { columns: 2, rows: 4, sections: [[0, 0, 2, 2, '', '', '', 4]] });
  t.m._preview_still(1); t.run(1500); t.actions();
  const box = t.card();
  return { ...t, look: () => t.glass(box), touch: () => { t.tap([(box.x1 + box.x2) / 2, box.y1 + (box.y2 - box.y1) * 0.42]); t.run(100); } };
}
// What Home Assistant's report of a state looks like, and back to the state it was in.
const reported = (t, state, was, more) => { t.says(state, more); t.run(1500); const seen = t.look(); t.says(was); t.run(1500); return seen; };

// ---- A player: play and pause, with a volume to turn and without one ----
for (const volume of [{ volume_level: 0.3 }, {}]) {
  const what = 'volume_level' in volume ? 'a player with a volume' : 'a player without one';
  const a = { supported_features: VOLUME | PAUSE | PLAY, media_title: 'Song', ...volume };
  const t = await ring({ entity: 'media_player.office', state: 'paused', a });
  const paused = t.look(), playing = reported(t, 'playing', 'paused');
  assert.ok(t.look() === paused && playing !== paused, `${what}: its two looks`);
  t.touch();
  assert.ok(t.look() === playing, `${what}: it plays with the finger`);
  const [call, more] = t.actions();
  assert.equal(call.service, 'media_player.media_play'); assert.ok(!more);
  t.says('paused'); t.run(300);
  assert.ok(t.look() === playing, `${what}: a report from before the tap does not take it back`);
  // The second tap comes before the answer: the glass follows it, and it goes out once the first is taken.
  t.touch();
  assert.ok(t.look() === paused, `${what}: and pauses with the next`);
  t.answer(call); t.run(100);
  assert.deepEqual(t.services(), ['media_player.media_pause'], what);
}
{ // Refused, and no answer at all: the old key is back, with the word for it, until that is over.
  const t = await ring({ entity: 'media_player.office', state: 'paused', a: { supported_features: VOLUME | PAUSE | PLAY, volume_level: 0.3 } });
  const paused = t.look(), playing = reported(t, 'playing', 'paused');
  t.touch(); t.answer(t.actions()[0], 0, 'no'); t.run(300);
  assert.ok(t.look() !== playing && t.look() !== paused, 'refused: it says so');
  t.run(5000);
  assert.ok(t.look() === paused, 'for a moment');
  t.touch(); t.run(12000);
  assert.ok(t.look() !== playing && t.look() !== paused, 'no response: it says so');
  t.says('paused', { a: { supported_features: VOLUME | PAUSE | PLAY, volume_level: 0.3, x: 1 } }); t.run(500);
  assert.ok(t.look() === paused, 'until something is heard');
}
{ // One that is off: asked, and no guess of what it does then.
  const t = await ring({ entity: 'media_player.office', state: 'off', a: { supported_features: VOLUME | PAUSE | PLAY } });
  const off = t.look();
  t.touch();
  assert.ok(t.look() === off);
  assert.deepEqual(t.services(), ['media_player.media_play_pause']);
}
// ---- A lamp switched on, whose brightness only Home Assistant knows: lit at once ----
{
  const a = { supported_color_modes: ['brightness'] };
  const t = await ring({ entity: 'light.desk', state: 'off', a });
  const off = t.look();
  t.touch();
  const on = t.look();
  assert.ok(on !== off, 'it lights with the finger');
  const c = t.card(), x = Math.round((c.x1 + c.x2) / 2), y = Math.round(c.y1 + (c.y2 - c.y1) * 0.42), icon = { x1: x - 12, x2: x + 12, y1: y - 12, y2: y + 12 };
  const lit = t.glass(icon);
  t.touch();
  assert.ok(t.look() === off && t.glass(icon) !== lit, 'its icon too, and goes out with the next');
}
// ---- A robot: from its tap on it says what it was told, also under a long name ----
{
  const t = await ring({ entity: 'vacuum.robot', name: 'The robot of the whole ground floor and the hall upstairs', state: 'docked', a: { supported_features: 4 | 8 | 16 | 4096 | 8192, battery_level: 80 } });
  const docked = t.look();
  t.touch();
  assert.ok(t.look() !== docked, 'it starts with the finger');
  let [call] = t.actions(); assert.equal(call.service, 'vacuum.start');
  t.answer(call); t.says('cleaning'); t.run(1500);
  const cleaning = t.look();
  t.touch();
  assert.ok(t.look() !== cleaning, 'and turns for home with the finger');
  assert.deepEqual(t.services(), ['vacuum.return_to_base']);
}
// ---- A lock asks for its second tap where a finger looks, also under a long name ----
{
  const t = await ring({ entity: 'lock.door', name: 'The front door of the house at the side of the street', state: 'locked', a: { supported_features: 0 } });
  const locked = t.look();
  t.touch(); t.run(500);
  assert.ok(t.look() !== locked, 'tap again');
  assert.deepEqual(t.services(), []);
  const asks = t.look();
  t.touch();
  assert.deepEqual(t.services(), ['lock.unlock']);
  assert.ok(t.look() !== asks, 'and it is on its way');
}
console.log('PASS the console shows a finger at once: play and pause with and without a volume, a lamp, a robot, a lock, and says when nothing came of it');
