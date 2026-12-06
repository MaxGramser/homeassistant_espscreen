import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createModule from '../src/wasm/firmware_preview.js';
import { connection, configure } from './test_protocol.mjs';

const wasmBinary = readFileSync(new URL('../src/wasm/firmware_preview.wasm', import.meta.url));
async function draw(name) {
  const m = await createModule({ wasmBinary });
  assert.equal(m._preview_init(800, 480, 187, 2, 2), 1);
  assert.equal(m.ccall('preview_language', 'number', ['string'], ['zh-Hant']), 1, 'preview supports zh-Hant');
  configure(connection(m), '首頁', 1, [
    { entity: 'light.desk', name, state: 'off', a: {}, o: {}, slot: 0 },
    { entity: 'screen.clock', name: 'Clock', state: '', a: {}, o: { display: 'digital' }, slot: 1 },
  ]);
  for (let i = 1; i <= 16; i++) {
    m._preview_time(i * 64, 1789401840, 28800);
    m._preview_render();
  }
  const { objects } = JSON.parse(m.ccall('preview_layout', 'string', [], []));
  const label = objects.find(o => o.type === 'label' && o.text === name);
  assert.ok(label, `tile label ${name} is present`);
  const at = m._preview_frame();
  const pixels = [];
  for (let y = label.y1; y <= label.y2; y++) {
    const start = at + (y * 800 + label.x1) * 4;
    pixels.push(...m.HEAPU8.slice(start, start + (label.x2 - label.x1 + 1) * 4));
  }
  return { objects, pixels };
}

const han = await draw('門'), box = await draw('\u{FFFFE}');
assert.ok(han.objects.some(o => /\d+月\d+日/.test(o.text || '')), 'date is translated');
assert.ok(han.objects.some(o => o.text === '關閉'), 'off state is translated');
assert.notDeepEqual(han.pixels, box.pixels, 'Han is drawn differently from a missing glyph');
console.log('Traditional Chinese preview: language, date, state and Han glyphs ok');