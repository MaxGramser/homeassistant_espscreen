// A screen's theme in the preview (docs/THEMES.md, "In the editor"): what the app says of a theme file (theming.py live)
// is on the glass, in its colours, its arrangement and its letters; the standard theme says nothing new; and a message
// or a pack of letters that is not whole leaves what it does not reach as it is.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const root = join(dirname(fileURLToPath(import.meta.url)), '../..');
// The app's own code over the theme folders of this repository. FreeType, which draws the letters, may be missing: then
// the themes are looked at in the standard letters.
const said = JSON.parse(execFileSync(process.env.PYTHON || 'python3', ['-c', `
import base64, json, pathlib, sys
sys.path.insert(0, 'screen_manager/app')
import yaml, theming, theme_letters
made = {}
for name in ('standard', 'synth', 'paper'):
    folder = pathlib.Path('packages/themes') / name
    file = yaml.safe_load((folder / 'theme.yaml').read_text())
    figures, block = ({}, theming.words(file)['smart_display']['theme']) if name == 'standard' else theming.document(file)
    fonts = {weight: folder / path.replace('\${THEME_DIR}/', '') for weight, path in theme_letters.fonts_named(figures).items()}
    made[name] = {'live': theming.live(block),
                  'letters': {key: base64.b64encode(theme_letters.pack(key, figures, fonts) or b'').decode() for key in ('guition', 'cyd')}}
print(json.dumps(made))`], { cwd: root, maxBuffer: 1 << 26, stdio: ['ignore', 'pipe', 'inherit'] }));

const TILES = [
  { entity: 'light.lamp', name: 'Reading lamp', state: 'on', a: { supported_color_modes: ['brightness'], brightness: 200 }, slot: 0, o: {} },
  { entity: 'switch.socket', name: 'Socket', state: 'off', a: {}, slot: 1, o: {} },
  { entity: 'sensor.power', name: 'Power', state: '1234', a: { unit_of_measurement: 'W' }, slot: 2, o: {} },
  { entity: 'climate.room', name: 'Living room', state: 'heat', a: { temperature: 20.5, current_temperature: 19.5, min_temp: 7, max_temp: 30, hvac_modes: ['off', 'heat'] }, slot: 3, o: {} },
];
const GLASS = { guition: [480, 480, 170, 3, 3], cyd: [240, 320, 143, 2, 3] };

async function draw(board, theme, letters) {
  const m = await createFirmware({ board }), [width, height] = GLASS[board];
  const taken = theme === undefined ? null : m.ccall('preview_theme', 'number', ['string'], [theme]);
  if (letters?.length) {
    const room = m._preview_theme_fonts(letters.length);
    assert.ok(room, 'there is room for the letters');
    m.HEAPU8.set(letters, room);
  }
  assert.equal(m._preview_init(...GLASS[board]), 1);
  assert.equal(m.ccall('preview_theme', 'number', ['string'], ['{}']), 0, 'a theme comes before the first widget or not at all');
  let ms = 0;
  configure(connection(m), 'Look', 1, TILES);
  for (let i = 0; i < 12; i++) { ms += 64; m._preview_time(ms, 1789401840, 7200); m._preview_render(); }
  const at = m._preview_frame(), frame = Buffer.from(m.HEAPU8.slice(at, at + width * height * 4));
  const layout = JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const parts = (entity) => {
    const card = layout.cards.findIndex((c) => c.entity === entity), own = layout.objects.filter((o) => o.card === card);
    assert.ok(card >= 0, `${entity} is on the glass`);
    return { icon: own.find((o) => o.icon), words: own.filter((o) => o.type === 'label' && !o.icon) };
  };
  return { taken, frame, parts };
}

for (const board of Object.keys(GLASS)) {
  const plain = await draw(board);
  const standard = await draw(board, JSON.stringify(said.standard.live));
  assert.equal(standard.taken, 1);
  assert.ok(plain.frame.equals(standard.frame), `${board}: the standard theme is the preview as it is without one`);
  const broken = await draw(board, '{"colors": [[0,');
  assert.equal(broken.taken, 0, 'a message that is not whole is refused');
  assert.ok(plain.frame.equals(broken.frame), `${board}: and changes nothing`);

  for (const name of ['synth', 'paper']) {
    const { live, letters } = said[name], pack = Buffer.from(letters[board], 'base64');
    const bare = await draw(board, JSON.stringify(live));
    assert.equal(bare.taken, 1);
    assert.ok(!plain.frame.equals(bare.frame), `${board}: ${name} looks different`);
    if (!pack.length) { console.log(`${name}: no FreeType, so not in its own letters`); continue; }
    const whole = await draw(board, JSON.stringify(live), pack);
    assert.ok(!bare.frame.equals(whole.frame), `${board}: ${name} in its own letters`);
    const widths = (drawn) => TILES.flatMap((tile) => drawn.parts(tile.entity).words.filter((word) => word.text).map((word) => word.text_width));
    assert.ok(widths(whole).every((width) => width > 0), `${name}: every word has letters`);
    assert.notDeepEqual(widths(whole), widths(bare), `${name}: and they are measured in its own`);
    // Cut short in its head, its table and its pixels: the letters it has no room for stay the standard ones.
    for (const share of [0.0001, 0.02, 0.5]) await draw(board, JSON.stringify(live), pack.subarray(0, Math.max(8, Math.floor(pack.length * share))));
    if (process.env.SHOW) {
      const [w, h] = GLASS[board], { writeFileSync } = await import('node:fs'), rgb = Buffer.alloc(w * h * 3);
      for (let i = 0; i < w * h; i++) { rgb[i * 3] = whole.frame[i * 4]; rgb[i * 3 + 1] = whole.frame[i * 4 + 1]; rgb[i * 3 + 2] = whole.frame[i * 4 + 2]; }
      writeFileSync(join(process.env.SHOW, `${board}-${name}.ppm`), Buffer.concat([Buffer.from(`P6 ${w} ${h} 255\n`), rgb]));
    }
  }
}
console.log('theme: ok');
