// A player's cover tile grown large as the glass lays it out (components/smart_display/media_large.h), in glass pixels:
// the speaker and the volume at the top corners, the track and the keys at the bottom ones, the track's bar along the
// foot. Pure arithmetic, as the firmware's is; tests/test_editor_parity.py holds it to media_large.h.
import type { Rect } from "./tall-layout";
import type { Shape } from "./ui-scale";

const div = (a: number, b: number) => Math.trunc(a / b);
const NONE: Rect = { x: 0, y: 0, w: 0, h: 0 };

/** From this size of the card's box, in millimetres (media_large::MIN_W_MM, MIN_H_MM). */
export const MIN_W_MM = 100, MIN_H_MM = 55;
/** ui::mm: millimetres in this glass's pixels. */
export const mm = (shape: Shape, n: number) => Math.floor((Math.round(shape.dpi || (shape.look === "compact" ? 143 : 170)) * n + 12) / 25);
export const mediaLargeShown = (shape: Shape, w: number, h: number) => w >= mm(shape, MIN_W_MM) && h >= mm(shape, MIN_H_MM);

export type LargeMetrics = { width: number; height: number; margin: number; gap: number; space: number; key: number; play: number; bar: number; icon: number;
  nameH: number; lineH: number; titleH: number; artistH: number; keys: number; primary: number; volume: boolean };
export type LargeLayout = { icon: Rect; name: Rect; line: Rect; title: Rect; artist: Rect; bar: Rect; minus: Rect; plus: Rect; keys: Rect[]; wordsW: number };
export function mediaLargeLayout(m: LargeMetrics, lines: number, artist: boolean): LargeLayout {
  const x = m.margin, w = Math.max(1, m.width - 2 * m.margin), top = m.margin, bottom = m.height - m.margin;
  const bar = { x, y: bottom - m.bar, w, h: m.bar }, foot = bar.y - m.space;
  let row = 0;
  for (let n = 0; n < m.keys; ++n) row += (n === m.primary ? m.play : m.key) + (n ? m.gap : 0);
  let kx = x + w - row;
  const tallest = m.primary >= 0 ? m.play : m.key, keys: Rect[] = [];
  for (let n = 0; n < m.keys; ++n) {
    const side = n === m.primary ? m.play : m.key;
    keys.push({ x: kx, y: foot - tallest + div(tallest - side, 2), w: side, h: side });
    kx += side + m.gap;
  }
  const wordsW = Math.max(1, w - (row ? row + 2 * m.space : 0)), artistH = artist ? m.artistH : 0;
  const artistBox = { x, y: foot - artistH, w: wordsW, h: artistH };
  const title = { x, y: artistBox.y - lines * m.titleH, w: wordsW, h: lines * m.titleH };
  let headW = w, plus = NONE, minus = NONE;
  if (m.volume) {
    plus = { x: x + w - m.key, y: top, w: m.key, h: m.key };
    minus = { x: plus.x - m.gap - m.key, y: top, w: m.key, h: m.key };
    headW = minus.x - m.space - x;
  }
  const linesH = m.nameH + m.lineH, head = Math.max(m.icon, linesH, m.volume ? m.key : 0);
  const nameX = x + m.icon + div(m.gap, 2);
  const name = { x: nameX, y: top + div(head - linesH, 2), w: Math.max(1, x + headW - nameX), h: m.nameH };
  return { icon: { x, y: top + div(head - m.icon, 2), w: m.icon, h: m.icon }, name, line: { x: nameX, y: name.y + m.nameH, w: name.w, h: m.lineH },
    title, artist: artistBox, bar, minus, plus, keys, wordsW };
}
