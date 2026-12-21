/** A sensor's meter (firmware 0.56.0, screen_manager/app/meter.py, docs/METER.md): where a value stands in its range,
 * as a ring, a tape or a bar of cells. Its range, its colours and the thresholds between them, as the add-on keeps them
 * (defaults never stored). The meter on a card is the firmware's own drawing (TileFace.vue).
 * Pure: the tile's options, what Home Assistant reports and the card's room come in; nothing is read from a store. */
import rules from "./page-rules.json";
import type { TileOptions } from "../types";

export const METER = rules.meter;
export type MeterStyle = "ring" | "tape" | "bar";
export const METER_STYLES = METER.styles as MeterStyle[];
/** A meter's own choices on a tile's options (meter.KEYS). */
export const METER_KEYS = ["meter", "min", "max", "segments", "colors", "thresholds"] as const;
const COLORS = METER.colors as Record<string, string>;
const DEFAULT_COLORS = METER.defaultColors as Record<string, string[]>;
/** The colours a segment may have: Home Assistant's theme colours by name, with the swatch's colour. */
export const meterColorNames = Object.keys(COLORS);
export const meterHex = (name: string) => COLORS[name];

const finite = (value: unknown): value is number => typeof value === "number" && Number.isFinite(value);

/** The meter's look: the ring unless chosen. */
export const meterStyle = (options?: TileOptions): MeterStyle => (METER_STYLES.includes(options?.meter as MeterStyle) ? options!.meter as MeterStyle : "ring");
/** How many colours: one unless chosen. */
export const meterSegments = (options?: TileOptions): number => (METER.segments.includes(options?.segments as number) ? options!.segments as number : 1);
/** The tile's own range, when it has one. */
export const ownRange = (options?: TileOptions): [number, number] | null =>
  finite(options?.min) && finite(options?.max) && options!.min < options!.max ? [options!.min, options!.max] : null;
/** The range from Home Assistant: a percentage runs from 0 to 100, and so does any other value, as Home Assistant's gauge
 * card has it. */
export const haRange = (): [number, number] => [0, 100];
/** The range the meter shows: the tile's own, else Home Assistant's. */
export const meterRange = (options?: TileOptions): [number, number] => ownRange(options) ?? haRange();

/** The colour names of each segment as the screen paints them: the tile's own, or those chosen; null for one segment that
 * keeps the tile's own colour. */
export function meterColors(options?: TileOptions): (string | null)[] {
  const n = meterSegments(options), chosen = options?.colors;
  if (Array.isArray(chosen) && chosen.length === n && chosen.every((name) => typeof name === "string" && name in COLORS)) return chosen as string[];
  return n === 1 ? [null] : DEFAULT_COLORS[String(n)];
}
/** The thresholds between the segments in the sensor's unit: the tile's own, else where the screen puts them (the
 * shares of the range). */
export function meterThresholds(options?: TileOptions): number[] {
  const n = meterSegments(options), own = options?.thresholds;
  if (Array.isArray(own) && own.length === n - 1 && own.every(finite)) return own as number[];
  const [low, high] = meterRange(options);
  return startThresholds(low, high, n);
}

/** A step that reads well for a range this wide: a power of ten about a twentieth of it (400 – 1600 ppm: 10; 16 – 26 °C:
 * 0.1; 0 – 100 %: 1; 0 – 3000 W: 100). */
export function niceStep(span: number) {
  return span > 0 ? 10 ** Math.floor(Math.log10(span / 20)) : 1;
}
const round = (value: number, step: number) => {
  const digits = Math.max(0, -Math.floor(Math.log10(step)));
  return Number((Math.round(value / step) * step).toFixed(digits));
};
/** The thresholds a choice of segments starts from: 80 % and 90 % of the range, rounded to a step that reads well
 * (400 – 1600 ppm: 1360 and 1480; 16 – 26 °C: 24 and 25). Ascending, inside the range, or unrounded where the step is
 * too coarse for it. */
export function startThresholds(low: number, high: number, segments: number): number[] {
  const shares = METER.shares.slice(0, Math.max(0, segments - 1));
  const exact = shares.map((share) => low + share * (high - low));
  const step = niceStep(high - low), rounded = exact.map((value) => round(value, step));
  const ok = rounded.every((value, i) => value > low && value < high && (i === 0 || value > rounded[i - 1]));
  return ok ? rounded : exact;
}

// ---- A range of your own: what the inspector fills in when a value lies outside Home Assistant's ----
const ladder = (above: number) => {
  // The first of 1, 2, 5 times a power of ten above a number: 840 -> 1000, 21.4 -> 50.
  const power = 10 ** Math.floor(Math.log10(above));
  return [1, 2, 5, 10].map((m) => m * power).find((value) => value > above) ?? 10 * power;
};
/** A range that holds the value: from the lowest to the highest of the last hours where the editor has them, widened to
 * round numbers; else from 0 to a round number above it (or from one below it to 0). */
export function suggestRange(value: number, history?: (number | null)[] | null): [number, number] {
  const known = (history ?? []).filter(finite).concat(finite(value) ? [value] : []);
  if (!known.length) return [0, 100];
  const lo = Math.min(...known), hi = Math.max(...known);
  if (known.length > 1 && hi > lo) {
    const step = ladder((hi - lo) / 5) / 2;
    const low = Math.floor(lo / step) * step, high = Math.ceil(hi / step) * step;
    const digits = Math.max(0, -Math.floor(Math.log10(step)));
    if (high > low) return [Number(low.toFixed(digits)), Number(high.toFixed(digits))];
  }
  if (value > 0) return [0, ladder(value)];
  if (value < 0) return [-ladder(-value), 0];
  return [0, 100];
}

// ---- The options as the add-on keeps them (meter.validate) ----
/** A tile's meter choices without what nothing means: the ring, one segment, the default colours of two or three, no
 * thresholds for one; a range only as both ends, low below high; none of them on a tile whose display is not the meter or
 * that is no sensor. */
export function canonicalMeter(entity: string, out: TileOptions) {
  if (out.display !== "meter" || !entity.startsWith("sensor.")) { for (const key of METER_KEYS) delete out[key]; return; }
  for (const key of METER_KEYS) if (out[key] === undefined) delete out[key];
  if (out.meter === "ring") delete out.meter;
  if (!(finite(out.min) && finite(out.max) && out.min < out.max)) { delete out.min; delete out.max; }
  const n = meterSegments(out);
  if (out.segments === 1 || !METER.segments.includes(out.segments as number)) delete out.segments;
  if (Array.isArray(out.colors) && (out.colors.length !== n || (n > 1 && out.colors.join() === DEFAULT_COLORS[String(n)].join()))) delete out.colors;
  if (n === 1 || (Array.isArray(out.thresholds) && out.thresholds.length !== n - 1)) delete out.thresholds;
}
