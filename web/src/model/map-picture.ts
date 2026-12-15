// Where a floor plan of one's own lies over a robot's map (docs/VACUUM.md, "A map of your own"; vacuum_picture.py): left,
// top, width and height in parts of the frame the map was handed out in, which is three to two.
export type Fit = [number, number, number, number];
const SHAPE = 3 / 2, OFF = 0.03;

/** Where a picture lies by itself, as the add-on lays it (vacuum_picture.fitted): over the whole frame when it has its
 * shape, else whole in its middle. */
export function asFitted(width: number, height: number): Fit {
  const own = width / height;
  if (Math.abs(own / SHAPE - 1) <= OFF) return [0, 0, 1, 1];
  const [w, h] = own > SHAPE ? [1, SHAPE / own] : [own / SHAPE, 1];
  return [(1 - w) / 2, (1 - h) / 2, w, h];
}
export const moved = (fit: Fit, dx: number, dy: number): Fit => [fit[0] + dx, fit[1] + dy, fit[2], fit[3]];
/** Its size against the one it has by itself, in percent. */
export const percent = (fit: Fit, own: Fit) => Math.round((fit[2] / own[2]) * 100);
/** Scaled to `value` percent around its middle, never out of its own shape. */
export function scaled(fit: Fit, own: Fit, value: number): Fit {
  const w = (own[2] * value) / 100, h = (own[3] * value) / 100;
  return [fit[0] + (fit[2] - w) / 2, fit[1] + (fit[3] - h) / 2, w, h];
}
