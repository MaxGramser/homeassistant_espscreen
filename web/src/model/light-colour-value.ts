// The reported colour of a light, as light_colour_value::reported in the firmware.
// A white shade may carry an HS equivalent; an old manager may omit color_mode.
export const COLOUR_MODES = ["hs", "rgb", "rgbw", "rgbww", "xy"];
export type LightColour = { kind: "white"; kelvin: number } | { kind: "colour"; hue: number; saturation: number } | { kind: "unknown" };
const finite = (v: unknown): v is number => typeof v === "number" && Number.isFinite(v);
export function reportedColour(state: string | undefined, a: Record<string, unknown> = {}): LightColour {
  if (state !== "on") return { kind: "unknown" };
  const mode = typeof a.color_mode === "string" ? a.color_mode : "";
  const k = a.color_temp_kelvin;
  const [h, s] = Array.isArray(a.hs_color) ? a.hs_color : [];
  const validKelvin = finite(k) && k >= 1000 && k <= 15000;
  if (mode === "color_temp" || (!mode && validKelvin))
    return validKelvin ? { kind: "white", kelvin: Math.round(k) } : { kind: "unknown" };
  if ((!mode || COLOUR_MODES.includes(mode)) && finite(h) && h >= 0 && h <= 360 && finite(s) && s >= 0 && s <= 100)
    return { kind: "colour", hue: Math.round(h) % 360, saturation: Math.round(s) };
  return { kind: "unknown" };
}
