// Verify Hebrew text and glyph rendering with the current profile-aware WASM renderer.
// Exercise actual profile-specific fonts and logical text on the two confirmed boards.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';
const boards = JSON.parse(readFileSync(new URL('../../screen_manager/app/boards.json', import.meta.url)));
const examples = ['שלום', 'מזגן AC 2', 'דוד (12:30)', '24.5°C', 'מחיר 120 ₪', 'טמפרטורה'];
async function draw(board, names) {
  const { width, height, columns, rows } = board.orientations.landscape;
  const { dpi } = board;
  const mod = await createFirmware({ board: board.board });
  assert.equal(mod._preview_init(width, height, dpi, columns, rows), 1);
  assert.equal(mod.ccall('preview_language', 'number', ['string'], ['he']), 1, 'the compiled renderer has a Hebrew table');
  configure(connection(mod), 'מסך בדיקה', 1, names.map((name, slot) => ({
    entity: 'switch.bench_' + slot, name, state: 'on', a: {}, o: { name_scroll: 'off' }, slot
  })));
  for (let i = 1; i <= 12; i++) { mod._preview_time(i * 64, 1789401840, 7200); mod._preview_render(); }
  const layout = JSON.parse(mod.ccall('preview_layout', 'string', [], []));
  const ptr = mod._preview_frame();
  return { layout, frame: Buffer.from(mod.HEAPU8.slice(ptr, ptr + width * height * 4)) };
}
for (const key of ['guition', 'jc8012p4a1v3']) {
  const board = Object.entries(boards).find(([path, info]) => path.startsWith('checkout/') && info.board === key)?.[1];
  assert.ok(board, `valid board: ${key}`);
  const { width, height } = board.orientations.landscape;
  const result = await draw(board, examples);
  const objects = result.layout.objects.filter(o => o.type === 'label' && !o.icon);
  const plain = objects.find(o => o.text === 'שלום');
  assert.ok(plain, key + ': Hebrew label retains its logical Unicode string');
  // The firmware inserts LRM around embedded LTR runs for LVGL. Keep the
  // original logical characters intact, and separately assert the LTR marks.
  const markless = text => text.replace(/\u200e/g, '');
  for (const [slot, expected] of examples.entries()) {
    const label = objects.find(o => o.card === slot && markless(o.text) === expected);
    assert.ok(label, key + ': preserves Unicode for slot ' + slot + ' (' + expected + ')');
    assert.equal(label.dots, false, key + ': visible without ellipsis: ' + expected);
    assert.ok(label.text_width <= label.content_width, key + ': label fits: ' + expected);
  }
  assert.ok(objects.some(o => o.text === 'מזגן \u200eAC 2\u200e'), key + ': embedded Latin run is explicitly LTR');
  assert.ok(objects.some(o => o.text === 'דוד (\u200e12:30\u200e)'), key + ': embedded time is explicitly LTR');
  assert.ok(objects.some(o => o.text === 'מחיר \u200e120 ₪\u200e'), key + ': currency amount is explicitly LTR');
  assert.ok(plain.x1 >= 0 && plain.x2 < width && plain.y1 >= 0 && plain.y2 < height, 'Hebrew label lies inside the framebuffer');
  const missing = await draw(board, [String.fromCodePoint(0xFFFFE).repeat(4), ...examples.slice(1)]);
  // Compare the same label area, not the entire frame, against four unmapped characters.
  let changed = 0;
  for (let y = plain.y1; y <= plain.y2; y++) for (let x = plain.x1; x <= plain.x2; x++) {
    const p = (y * width + x) * 4;
    if (result.frame[p] !== missing.frame[p] || result.frame[p+1] !== missing.frame[p+1] || result.frame[p+2] !== missing.frame[p+2]) changed++;
  }
  assert.ok(changed > 10, key + ': Hebrew glyph ink differs from missing-glyph boxes');
  console.log('PASS', key, width + 'x' + height, changed + ' distinct Hebrew label pixels');
}
