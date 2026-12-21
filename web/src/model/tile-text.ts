// What the editor says of a tile in the screens' own terms: how a value's unit stands after it, and the parts a
// thermostat's line may say. The words on a card are the firmware's own (TileFace.vue).

/** What Home Assistant reports of an entity, as the add-on hands it to the editor (api/states): its state, its
 * attributes, for a state the screens have no word of their own for Home Assistant's word, and each value's second line
 * as the screen gets it (ha_catalogue.subtitle_lines). */
export type Live = { state: string; a?: Record<string, any>; word?: string | null; sub?: Record<string, string> };
/** What follows a number for its unit, as Home Assistant spaces it: "°", "%" or " %" by the language, " kWh"
 * (screen_text::unit_suffix). */
export function unitSuffix(unit: string | undefined | null, percentSpace = false) {
  if (!unit || unit === "°") return unit || "";
  if (unit === "%") return percentSpace ? " %" : "%";
  return ` ${unit}`;
}

/** The parts a thermostat tile's own line may say, in the order it says them, and the ones it says without a choice
 * (tile_controls::climate_parts, firmware 0.68.0; CLIMATE_LINE_PARTS in the add-on). A tile keeps its choice in its
 * second line, "show:mode,now"; a screen before 0.68.0 reads that as Automatic. */
export const CLIMATE_PARTS = ["mode", "action", "target", "now"] as const;
export const CLIMATE_PARTS_DEFAULT: readonly string[] = ["mode", "target", "now"];
/** A thermostat in degrees (tile_controls::degrees): a climate and a water heater (firmware 0.72.0+). */
export const isDegrees = (domain: string) => domain === "climate" || domain === "water_heater";
/** The parts each thermostat in degrees may say (LINE_PARTS in the add-on): a water heater reports no action. */
export const lineParts = (domain: string): readonly string[] => (domain === "water_heater" ? CLIMATE_PARTS.filter((part) => part !== "action") : CLIMATE_PARTS);
export const climateParts = (sub: string | undefined, domain = "climate"): string[] =>
  sub?.startsWith("show:") ? lineParts(domain).filter((part) => sub.slice(5).split(",").includes(part)) : [...CLIMATE_PARTS_DEFAULT];
/** The second line that keeps these parts: Automatic for the ones a thermostat says without a choice. */
export function climatePartsChoice(parts: string[]) {
  const kept = CLIMATE_PARTS.filter((part) => parts.includes(part));
  return kept.join() === CLIMATE_PARTS_DEFAULT.join() ? "auto" : `show:${kept.join(",")}`;
}
