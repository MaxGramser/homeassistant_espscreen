// A sensor's history as the add-on sends it (history-preview, asked for by the entities store, stores/entities.ts), and
// the line a card's graph draws through it. The numbers are the firmware's, kept the same by tests/test_editor_parity.py
// (Graph): render_graph in weather_tile_lvgl.h, place() in graph_picture.h, curve_steps() and monotone() in
// history_view.h, graph_side in runtime_tiles.h and theme::fill_opacity(). A board with PSRAM draws the same curve as a
// picture computed between pixels (graph_picture::draw); the preview's SVG is smooth already.
export type HistoryPreview = { start: number; end: number; values: (number | null)[]; dom?: [number, number]; hi?: [number, number]; lo?: [number, number]; unit: string };

/** The share of a wide card's content the graph takes at its right (runtime_tiles: chart_w=content_w*55/100). */
export const GRAPH_SIDE = 55;
/** The fill under the line on a light card (theme::fill_opacity(): 34 of 255), one even tone. */
export const GRAPH_FILL = 34 / 255;
/** The averages a graph draws (the add-on sends 24; render_graph places each at its own 23rd of the width). */
const SLOTS = 24;
/** How many steps a stretch between two averages takes, each about `length` pixels long, one to four (curve_steps()). */
export function curveSteps(spacing: number, length: number) {
  const l = Math.max(1, length);
  return Math.min(4, Math.max(1, lround(Math.fround(spacing / l))));
}
/** C's lround: half away from zero. */
function lround(v: number) { return v < 0 ? -Math.round(-v) : Math.round(v); }

/** How wide the averages are gentled on a card, in averages (graph_picture::SIGMA). */
const SIGMA = 1;
/** graph_picture::gentle: each average a Gaussian of its neighbours, `sigma` wide, the ends held to what lies inside. */
export function gentle(values: number[], sigma: number) {
  const f = Math.fround, n = values.length;
  if (n < 3 || sigma <= 0) return values;
  const reach = Math.ceil(3 * sigma);
  return values.map((_, i) => {
    let sum = 0, weights = 0;
    for (let j = -reach; j <= reach; ++j) {
      const weight = f(Math.exp(f(-(j * j) / f(2 * sigma * sigma))));
      sum = f(sum + f(weight * values[Math.min(Math.max(i + j, 0), n - 1)])); weights = f(weights + weight);
    }
    return f(sum / weights);
  });
}

/** The points of the graph on a card as the screen draws them (graph_picture::place): each average at its own place
 * across the width, all gentled into a trend (an illustration: the open card shows the values themselves), scaled
 * between the lowest and the highest of them, a missing one left out and the line run past it, then a monotone curve
 * through them that never overshoots an average (history_view::monotone), its steps a few pixels apart (curve_steps).
 * LVGL's points are whole pixels here (lv_value_precise_t is an int32 without LV_USE_FLOAT), so every point is rounded
 * to a whole number as the firmware rounds it. `width` and `height` are the graph's own, `stroke` the line's; `step`
 * the length of a step (ui::px(large?7:5) on the glass, where the stroke is ui::px(large?3:2)). */
export function cardPoints(values: (number | null)[], width: number, height: number, stroke: number, step = stroke >= 3 ? 7 : 5) {
  const known: [number, number][] = [];
  values.slice(0, SLOTS).forEach((v, i) => { if (v !== null && Number.isFinite(v)) known.push([i, v]); });
  if (!known.length) return [];
  // In single precision, as the firmware's floats are (f() rounds every step to one).
  const f = Math.fround;
  const trend = gentle(known.map(([, v]) => f(v)), SIGMA);
  const minimum = Math.min(...trend), maximum = Math.max(...trend);
  const top = stroke, half = f(stroke / 2), spacing = f((width - stroke - 1) / (SLOTS - 1));
  let xs = known.map(([i]) => f(half + f(i * spacing)));
  let ys = trend.map((v) => {
    const level = maximum > minimum ? f(f(f(v) - minimum) / f(maximum - minimum)) : 0.5;
    return f(f(f(height - half) - 1) - f(level * (height - stroke - 1 - top)));
  });
  if (xs.length === 1) { xs = [xs[0], width - 1]; ys = [ys[0], ys[0]]; }
  const steps = curveSteps(f(xs[1] - xs[0]), step);
  return monotone(xs, ys, steps).map((p) => ({ x: Math.min(Math.max(p.x, 0), width - 1), y: Math.min(Math.max(p.y, 0), height - 1) }));
}

/** history_view::monotone: a monotone cubic (Fritsch-Carlson) through the points, `steps` points a stretch and the last. */
function monotone(xs: number[], ys: number[], steps: number) {
  const f = Math.fround, n = Math.min(xs.length, 64);
  const put = (x: number, y: number) => ({ x: lround(x), y: lround(y) });
  const slope: number[] = [], tangent: number[] = new Array(n).fill(0);
  for (let i = 0; i + 1 < n; ++i) { const dx = f(xs[i + 1] - xs[i]); slope[i] = dx > 0 ? f(f(ys[i + 1] - ys[i]) / dx) : 0; }
  tangent[0] = slope[0]; tangent[n - 1] = slope[n - 2];
  for (let i = 1; i + 1 < n; ++i) tangent[i] = slope[i - 1] * slope[i] <= 0 ? 0 : f(f(slope[i - 1] + slope[i]) / 2);
  for (let i = 0; i + 1 < n; ++i) {
    if (slope[i] === 0) { tangent[i] = tangent[i + 1] = 0; continue; }
    const a = f(tangent[i] / slope[i]), b = f(tangent[i + 1] / slope[i]), sum = f(f(a * a) + f(b * b));
    if (sum > 9) { const scale = f(3 / f(Math.sqrt(sum))); tangent[i] = f(f(scale * a) * slope[i]); tangent[i + 1] = f(f(scale * b) * slope[i]); }
  }
  const out: { x: number; y: number }[] = [];
  for (let i = 0; i + 1 < n; ++i) {
    const h = f(xs[i + 1] - xs[i]);
    for (let s = 0; s < steps; ++s) {
      const t = f(s / steps), t2 = f(t * t), t3 = f(t2 * t);
      const y = f(f(f(f(f(f(2 * t3) - f(3 * t2)) + 1) * ys[i]) + f(f(f(f(t3 - f(2 * t2)) + t) * h) * tangent[i]))
        + f(f(f(f(-2 * t3) + f(3 * t2)) * ys[i + 1]) + f(f(f(t3 - t2) * h) * tangent[i + 1])));
      out.push(put(f(xs[i] + f(t * h)), y));
    }
  }
  out.push(put(xs[n - 1], ys[n - 1]));
  return out;
}

/** The graph's line and the filled area under it, as SVG paths in the graph's own pixels. */
export function cardGraph(values: (number | null)[], width: number, height: number, stroke: number) {
  if (width < 2 || height < 2) return null;
  const points = cardPoints(values, width, height, stroke);
  if (!points.length) return null;
  const line = points.map((p, i) => `${i ? "L" : "M"}${p.x},${p.y}`).join(" ");
  return { line, area: `${line} L${points[points.length - 1].x},${height} L${points[0].x},${height} Z` };
}
