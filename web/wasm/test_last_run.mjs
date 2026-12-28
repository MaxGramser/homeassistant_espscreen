// When a script last ran, as its tile writes it (tile_words_lvgl.h last_run_text), read from the real firmware in the
// time of the browser that shows it. The host's firmware counts in UTC by itself (host_shims.h), so the preview hands
// it the browser's distance from UTC with every tick (preview_time): a run at 05:36 by the wall clock reads "05:36",
// not "04:36", and a run half an hour after midnight is today's, not yesterday's.
import assert from 'node:assert/strict';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const at = (day, hour, minute) => Date.UTC(2026, 11, day, hour, minute) / 1000;
const NOW = at(14, 4, 40);
const script = (name, last, slot) => ({ entity: `script.${name}`, name, state: 'off', o: {}, a: {}, x: { last }, slot });
// By UTC: four minutes ago, and at 23:30 the evening before. By a clock an hour ahead: 05:36, and 00:30 today.
const TILES = [script('morning', at(14, 4, 36), 0), script('night', at(13, 23, 30), 1)];

async function words(offset) {
  const m = await createFirmware();
  assert.equal(m._preview_init(1280, 800, 149, 4, 3), 1);
  let ms = 0;
  const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, NOW, offset); m._preview_render(); } };
  tick(2);
  configure(connection(m), 'Scripts', 1, TILES);
  tick();
  const layout = JSON.parse(m.ccall('preview_layout', 'string', [], []));
  return [0, 1].map((slot) => layout.objects.filter((o) => o.card === slot && o.type === 'label' && !o.icon).map((o) => o.text).join(' | '));
}

// The word before the time: "Last" for a run of today, "Yesterday" for one of the day before.
const word = (line) => /\| (\D*)\d+:\d+/.exec(line)?.[1];
const [morning, night] = await words(3600);
assert.match(morning, /5:36/, `an hour ahead of UTC the run of 04:36 UTC reads 05:36: ${morning}`);
assert.doesNotMatch(morning, /4:36/, morning);
assert.match(night, /0:30/, `and the run of 23:30 UTC is 00:30: ${night}`);
assert.doesNotMatch(night, /23:30/, night);
// Today's by that clock, so worded as the morning's run is, not as yesterday's.
assert.equal(word(night), word(morning), `both are today's: ${morning} / ${night}`);

const [plain, before] = await words(0);
assert.match(plain, /4:36/, `at UTC itself it reads 04:36: ${plain}`);
assert.match(before, /23:30/, before);
assert.notEqual(word(before), word(plain), `and 23:30 was yesterday: ${before}`);

console.log(`last run: ${morning} and ${night} an hour ahead of UTC, ${plain} and ${before} at UTC`);
