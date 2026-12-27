// A button's presses as the inspector offers them (docs/BUTTON.md): one choice of what a tap or a hold does, with the
// entity, the page or the action it needs, made into the press the add-on keeps (button.py) and read back from it. A
// press the inspector did not make (an action typed elsewhere) reads as a custom action, so nothing is lost.
import type { ButtonLocal, ButtonOptions, ButtonPress } from "../types";
import { pureColor } from "./button-cap";

export type PressKind = "none" | "page" | ButtonLocal | "scene" | "script" | "automation" | "toggle" | "turn_on" | "turn_off" | "press" | "custom";
/** The kinds that act on an entity, the domains whose entities they offer, and the action each calls. */
export const ENTITY_KINDS: Partial<Record<PressKind, { domains: string[]; action: (entity: string) => string }>> = {
  scene: { domains: ["scene"], action: () => "scene.turn_on" },
  script: { domains: ["script"], action: () => "script.turn_on" },
  automation: { domains: ["automation"], action: () => "automation.trigger" },
  toggle: { domains: ["light", "switch", "fan", "input_boolean", "cover", "media_player", "climate", "humidifier", "group", "lock", "siren", "valve"], action: () => "homeassistant.toggle" },
  turn_on: { domains: ["light", "switch", "fan", "input_boolean", "media_player", "climate", "humidifier", "group", "siren"], action: () => "homeassistant.turn_on" },
  turn_off: { domains: ["light", "switch", "fan", "input_boolean", "media_player", "climate", "humidifier", "group", "siren"], action: () => "homeassistant.turn_off" },
  press: { domains: ["button", "input_button"], action: (entity) => `${entity.split(".")[0]}.press` },
};
const ACTION_KIND: Record<string, PressKind> = { "scene.turn_on": "scene", "script.turn_on": "script", "automation.trigger": "automation",
  "homeassistant.toggle": "toggle", "homeassistant.turn_on": "turn_on", "homeassistant.turn_off": "turn_off", "button.press": "press", "input_button.press": "press" };

/** What a stored press does, as one choice. */
export function kindOf(press?: ButtonPress): PressKind {
  if (!press) return "none";
  if (press.action) {
    const kind = ACTION_KIND[press.action];
    return kind && press.target && !press.data && ENTITY_KINDS[kind]!.domains.includes(press.target.split(".")[0]) ? kind : "custom";
  }
  if (press.local) return press.local;
  return press.page ? "page" : "none";
}
/** The press for a choice. `entity`, `page` and `action` carry over what fits the new choice; a choice that needs one it
 * has not got yet gives null (the inspector waits for it). */
export function pressOf(kind: PressKind, was: ButtonPress | undefined, firstPage: string): ButtonPress | null {
  const then = was?.page && was.action ? { page: was.page } : {};
  if (kind === "none") return null;
  if (kind === "page") return { page: was?.page ?? firstPage };
  if (["back", "home", "standby", "settings", "card"].includes(kind)) return { local: kind as ButtonLocal };
  if (kind === "custom") return was?.action ? { ...was, local: undefined } as ButtonPress : null;
  const entity = was?.target && ENTITY_KINDS[kind]!.domains.includes(was.target.split(".")[0]) ? was.target : undefined;
  return entity ? { action: ENTITY_KINDS[kind]!.action(entity), target: entity, ...then } : null;
}
/** The same press on another entity. */
export function withEntity(kind: PressKind, press: ButtonPress | undefined, entity: string): ButtonPress {
  return { action: ENTITY_KINDS[kind]!.action(entity), target: entity, ...(press?.page ? { page: press.page } : {}) };
}
/** Leaves out what is empty, so what is stored is what the add-on keeps. */
export function cleanPress(press: ButtonPress): ButtonPress {
  return Object.fromEntries(Object.entries(press).filter(([, value]) => value !== undefined && value !== "" &&
    !(typeof value === "object" && value && !Object.keys(value).length))) as ButtonPress;
}
/** What a press may do that is the tile's own (button.TILE_LOCALS): its card and its On / off on an entity's tile, where
 * Home Assistant can switch it (`toggle`, unknown counts as yes), and nothing on every one. */
export function ownKinds(entity: string, toggle?: boolean): ButtonLocal[] {
  if (/^(screen\.|plugin:)/.test(entity)) return ["none"];
  return ["card", ...(toggle === false ? [] : ["toggle" as const]), "none"];
}
/** The option as the add-on keeps it: a button's presses and look (button.validate), or another tile's presses alone
 * (button.validate_tile), which is no option at all without one. Asking first is a tap's, and never of one that does
 * nothing. */
export function cleanPresses(entity: string, next: ButtonOptions): ButtonOptions | undefined {
  if (entity === "screen.button")
    return { tap: cleanPress(next.tap ?? { local: "home" }),
      ...(next.hold ? { hold: cleanPress(next.hold) } : {}), ...(next.ask ? { ask: true as const } : {}),
      ...(next.color ? { color: next.color } : {}), ...(next.color && next.bold && !pureColor(next.color) ? { bold: true as const } : {}), ...(next.align ? { align: next.align } : {}),
      ...(next.size ? { size: next.size } : {}), ...(next.icon_size ? { icon_size: next.icon_size } : {}), ...(next.image ? { image: next.image } : {}) };
  if (!next.tap && !next.hold) return undefined;
  return { ...(next.tap ? { tap: cleanPress(next.tap) } : {}), ...(next.hold ? { hold: cleanPress(next.hold) } : {}),
    ...(next.ask && next.tap && next.tap.local !== "none" ? { ask: true as const } : {}) };
}
