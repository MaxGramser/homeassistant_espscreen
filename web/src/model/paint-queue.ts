// Pictures painted together, once a frame: every one is measured first, and only then are they drawn. Asking the browser
// for one element's place after another was changed makes it lay the whole page out again, so a shelf of cards that each
// measured and drew cost a third of a scroll's time (2026-12-13). `measure` reads and changes nothing; what it gives back
// draws and reads nothing.
type Painter = { measure: () => (() => void) | null };
const waiting = new Set<Painter>();
let frame = 0;

function paintAll() {
  frame = 0;
  const painters = [...waiting];
  waiting.clear();
  const strokes = painters.map((painter) => painter.measure());
  for (const stroke of strokes) stroke?.();
}
/** Paints with the next frame, once however often it is asked. */
export function queuePaint(painter: Painter) {
  waiting.add(painter);
  if (!frame) frame = requestAnimationFrame(paintAll);
}
/** Takes back what was not painted yet. */
export const dropPaint = (painter: Painter) => { waiting.delete(painter); };
