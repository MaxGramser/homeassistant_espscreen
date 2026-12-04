// An emoji in a text is an icon (firmware 0.70.0, components/smart_display/text_icons.h): ESP Screens sends the icon's
// own character, and the text fonts have the icon fonts behind them. The preview binds them from the shared core's own
// boot line (web/wasm/generate_host_ui.py). And the Call tile: the preview is built without the module call and takes
// the tile, so a layout with one is drawn as any other.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
const SHAPES = [
  { key: 'cyd', width: 320, height: 240, dpi: 143, columns: 2, rows: 3 },
  { key: 'jc8012p4a1', width: 1280, height: 800, dpi: 149, columns: 5, rows: 5 },
];
const CAKE = '\u{F00EB}', MISSING = '\u{FFFFE}';
const lamp = (name) => ({ entity: 'light.desk', name, state: 'on', a: {}, o: {}, slot: 0 });

async function drawn(shape, tiles) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(shape.width, shape.height, shape.dpi, shape.columns, shape.rows), 1);
  const raw = connection(m);
  configure(raw, 'Kitchen', 1, tiles);
  let ms = 0;
  for (let i = 0; i < 8; i++) { ms += 32; m._preview_time(ms, 1789401840, 7200); m._preview_render(); }
  const objects = JSON.parse(m.ccall('preview_layout', 'string', [], [])).objects;
  const at = m._preview_frame();
  return { m, objects, frame: Buffer.from(m.HEAPU8.slice(at, at + shape.width * shape.height * 4)) };
}

for (const shape of SHAPES) {
  // LVGL draws the same box for every character a font lacks, so a character the fonts have looks different from one
  // no font has.
  const cake = await drawn(shape, [lamp(`${CAKE} Desk`)]), box = await drawn(shape, [lamp(`${MISSING} Desk`)]);
  assert.ok(cake.objects.some((o) => o.type === 'label' && o.text === `${CAKE} Desk`), `${shape.key}: the name is drawn`);
  assert.ok(!cake.frame.equals(box.frame), `${shape.key}: an icon in a name is drawn as an icon, not as a box`);

  const call = { entity: 'screen.call', name: 'Call', state: 'ok', a: {}, o: {}, slot: 0 };
  const { m, objects } = await drawn(shape, [call]);
  assert.ok(objects.some((o) => o.type === 'label' && o.text === 'Call'), `${shape.key}: the Call tile is drawn`);
  // A browser calls nobody: a finger on it asks nothing of Home Assistant and leaves the page as it was.
  const name = objects.find((o) => o.type === 'label' && o.text === 'Call');
  m._preview_touch(name.x1 + 2, name.y1 + 2, 1); m._preview_render();
  m._preview_touch(name.x1 + 2, name.y1 + 2, 0); m._preview_render();
  assert.equal(m.ccall('preview_next_action', 'string', [], []), '', `${shape.key}: a tap on it calls nobody`);
}
console.log('text icons and the Call tile: ok');
