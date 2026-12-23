// The head of a history card (history_card_lvgl.h history_head) on the boards' own glasses, read from the real firmware:
// the state, and the lines about it at its right, share the room by what they say. "On · 44 min" stood as "On ..." beside
// "Off", with half the glass empty between them, since the value kept the room of the widest word a finger could bring.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import createFirmware from './firmware.mjs';
import { connection, configure } from './test_protocol.mjs';

const boards = JSON.parse(readFileSync(new URL('../../screen_manager/app/boards.json', import.meta.url), 'utf8'));
const { timeline } = JSON.parse(readFileSync(new URL('../../tests/fixtures/history-card.json', import.meta.url), 'utf8'));
const short = { ...timeline, states: [['Uit', 'CFCFCF', 83760], ['Aan', 'FFB300', 2640]], words: [['off', 'Uit'], ['on', 'Aan']] };
const long = { ...short, states: [['Niet gedetecteerd', 'CFCFCF', 83760], ['Gedetecteerd', 'FFB300', 2640]], words: [['off', 'Niet gedetecteerd'], ['on', 'Gedetecteerd']] };
let cards = 0;
for (const board of ['cyd', 'hosyond40', 'waveshare35', 'sensecapd1', 'waveshare43', 'waveshare7', 'tab5', 'reterminalsticky'])
  for (const [way, glass] of Object.entries(boards[board].orientations))
    for (const [entity, history, a, words] of [['switch.kettle', short, {}, ['Uit', 'Aan · 44 min']], ['binary_sensor.door', { ...long, entity: 'binary_sensor.door' }, { device_class: 'door' }, ['Niet gedetecteerd']]]) {
      const m = await createFirmware({ board });
      if (boards[board].inks) m._preview_inks(boards[board].inks);
      assert.equal(m._preview_init(glass.width, glass.height, boards[board].dpi, glass.columns, glass.rows), 1);
      m.ccall('preview_language', 'number', ['string'], ['nl']);
      let ms = 0;
      const tick = (n = 8) => { for (let i = 0; i < n; i++) { ms += 64; m._preview_time(ms, history.end, 3600); m._preview_render(); } };
      const receive = connection(m);
      configure(receive, 'History', 1, [{ entity, name: 'Bed', state: 'off', a, o: { tap: 'detail' }, slot: 0 }]);
      tick(20);
      const layout = () => JSON.parse(m.ccall('preview_layout', 'string', [], []));
      const l = layout(), box = l.objects.find((o) => o.id === l.cards[0].object), x = (box.x1 + box.x2) / 2, y = box.y1 + (box.y2 - box.y1) / 4;
      m._preview_touch(x, y, 1); tick(14); m._preview_touch(x, y, 0); tick(10);
      let view;
      for (let ask = m.ccall('preview_next_action', 'string', [], []); ask; ask = m.ccall('preview_next_action', 'string', [], [])) {
        const asked = JSON.parse(ask);
        if (asked.service === 'esphome.screen_history') view = Number(asked.data.view);
      }
      receive({ ...history, view });
      tick(20);
      for (const word of words) {
        const label = layout().objects.find((o) => o.card < 0 && o.type === 'label' && o.text === word);
        assert.ok(label && label.text_width <= label.content_width, `${board} ${way}: "${word}" stands whole`);
      }
      // The legend stands on the card: above the keys of the range, not under the card's edge.
      const all = layout().objects.filter((o) => o.card < 0), key = all.find((o) => o.type === 'label' && o.text === '24 uur');
      for (const label of all.filter((o) => o.type === 'label' && /\d+ min$/.test(o.text))) assert.ok(label.y2 < key.y1 - 8, `${board} ${way}: "${label.text}" of the legend is on the card`);
      ++cards;
    }
console.log(`history head: ${cards} cards, every state and its line whole`);
