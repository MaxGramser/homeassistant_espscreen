// What a card on the mockup writes, in the screens' words: the line under its name, the second line chosen in the tile
// panel, the value a large card stands tall, a range's chip and the setpoint between its -/+, the word on a run key and
// a Go to page tile's link. The screens decide these in runtime_tiles and tile_controls. Where the editor writes what a
// rule of the firmware writes (temperature_text, humidity_text, reading_text, status_text, climate_card_status,
// binary_state_text), the rule is ported one to one, and tests/test_editor_parity.py runs both on the same values.
// Pure: the words come from the translations through `t`, in the screens' language and number format (ScreenWords).
import { numberText, t, type NumberMarks } from "../i18n";

/** What Home Assistant reports of an entity, as the add-on hands it to the editor (api/states): its state, the
 * attributes a card shows, for a state the screens have no word of their own for Home Assistant's word, and each value's
 * second line as the screen gets it (ha_catalogue.subtitle_lines). */
export type Live = { state: string; a?: Record<string, any>; word?: string | null; sub?: Record<string, string> };
/** How the screens write: their language, their number marks ("1,234.5" or "1.234,5"), and whether "%" stands apart
 * from its number (Home Assistant's rule for the language: "54 %" in German and French). */
export type ScreenWords = { locale: string; marks: NumberMarks; percentSpace?: boolean };
/** A text as the screens show it, in their language. */
export const screenText = (words: ScreenWords, key: string, named: Record<string, unknown> = {}) => t(key, named, { locale: words.locale });
/** A number as Home Assistant sends it ("1234.5", "-3"), written as the screens write numbers; any other text as it is. */
export const numberOf = (value: unknown, words: ScreenWords) => numberText(value as string | number, words.marks);
/** What follows a number for its unit, as Home Assistant spaces it: "°", "%" or " %" by the language, " kWh"
 * (screen_text::unit_suffix). */
export function unitSuffix(unit: string | undefined | null, percentSpace = false) {
  if (!unit || unit === "°") return unit || "";
  if (unit === "%") return percentSpace ? " %" : "%";
  return ` ${unit}`;
}
/** A value of an entity with a unit, a number of a domain that is one, or the state as it is (runtime_tiles value_text). */
const NUMERIC = ["number", "input_number", "counter"];

/** The parts a thermostat tile's own line may say, in the order it says them, and the ones it says without a choice
 * (tile_controls::climate_parts, firmware 0.68.0; CLIMATE_LINE_PARTS in the add-on). A tile keeps its choice in its
 * second line, "show:mode,now"; a screen before 0.68.0 reads that as Automatic. */
export const CLIMATE_PARTS = ["mode", "action", "target", "now"] as const;
export const CLIMATE_PARTS_DEFAULT: readonly string[] = ["mode", "target", "now"];
/** The parts each thermostat in degrees may say (LINE_PARTS in the add-on): a water heater reports no action. */
export const lineParts = (domain: string): readonly string[] => (domain === "water_heater" ? CLIMATE_PARTS.filter((part) => part !== "action") : CLIMATE_PARTS);
export const climateParts = (sub: string | undefined, domain = "climate"): string[] =>
  sub?.startsWith("show:") ? lineParts(domain).filter((part) => sub.slice(5).split(",").includes(part)) : [...CLIMATE_PARTS_DEFAULT];
/** The second line that keeps these parts: Automatic for the ones a thermostat says without a choice. */
export function climatePartsChoice(parts: string[]) {
  const kept = CLIMATE_PARTS.filter((part) => parts.includes(part));
  return kept.join() === CLIMATE_PARTS_DEFAULT.join() ? "auto" : `show:${kept.join(",")}`;
}
/** A number of a domain with a unit, or of a domain that is a number itself, as the screens write it; an id-like
 * "1234" without a unit stays as it is (runtime_tiles value_text). */
export function valueText(domain: string, state: string, unit: string | undefined, words: ScreenWords) {
  return unit || NUMERIC.includes(domain) ? `${numberOf(state, words)}${unitSuffix(unit, words.percentSpace)}` : state;
}

/** Whether a light, switch or the like is on: its circle lit, a big key's line its brightness. An automation that runs
 * on a tap is a key, never lit. */
export const isOn = (domain: string, live: Live | null | undefined, runs = false) =>
  (["light", "switch", "input_boolean", "fan", "remote", "humidifier"].includes(domain) || (domain === "automation" && !runs)) && live?.state === "on";
