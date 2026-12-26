// ---- What Zoom and the plugins tell automations, and do for them (docs/SIGNALS.md) ----
// Each is a source with its events and actions, as it declared them (screen_manager/app/signals.py): the page draws a
// part of Events, a wizard and its automation from that declaration alone, so nothing here knows Zoom or a plugin. An
// automation hears `esp_screens_event` and fires `esp_screens_action`, both with the source's name. Pure.
import { t } from "../i18n";
import { eventTrigger, title, trigger, type Automation, type TriggerKind } from "./automation";
import { text, type Texts } from "./plugins";

export type SignalField = { id: string; kind: "text" | "number" | "toggle" | "choice"; label: Texts; hint?: Texts | null;
  options?: { value: string; label: Texts }[]; filter?: boolean; default?: string | number | boolean | null };
export type SignalEvent = { id: string; label: Texts; hint?: Texts | null; fields: SignalField[] };
export type SignalAction = SignalEvent & { screens: "one" | "any"; on: string[] };
export type SignalSource = { id: string; name: Texts; summary?: Texts | null; icon: string; events: SignalEvent[]; actions: SignalAction[] };

export { eventTrigger };
export const ACTION = "esp_screens_action";
/** What can be on or off, and so be a condition. */
export const ONLY_DOMAINS = ["light", "switch", "input_boolean", "binary_sensor"];

/** `event`: one of the source's own; else `entity`, anything else that starts an automation (TriggerStep). `contains` and
 *  `values` go by a field's id; a value nobody set is the field's default. */
export type SignalChoice = { event: string; entity: string; contains: Record<string, string>; only: string; action: string; screen: string; values: Record<string, unknown> };
export const noChoice = (source: SignalSource): SignalChoice => ({ event: source.events[0]?.id || "", entity: "", contains: {}, only: "", action: source.actions[0]?.id || "", screen: "", values: {} });

export const actionOf = (source: SignalSource, choice: SignalChoice) => source.actions.find((one) => one.id === choice.action) || source.actions[0];
export const eventOf = (source: SignalSource, choice: SignalChoice) => source.events.find((one) => one.id === choice.event);
/** The fields of the action the event brings along (a meeting's number): the same name and kind, nothing to ask. */
export const brought = (source: SignalSource, choice: SignalChoice) => (actionOf(source, choice)?.fields || []).filter((field) =>
  eventOf(source, choice)?.fields.some((one) => one.id === field.id && one.kind === field.kind));
export const asked = (source: SignalSource, choice: SignalChoice) => { const own = brought(source, choice); return (actionOf(source, choice)?.fields || []).filter((field) => !own.includes(field)); };
export const valueOf = (field: SignalField, choice: SignalChoice) => { const given = choice.values[field.id]; return given === undefined || given === "" ? field.default ?? undefined : given; };
/** What is still needed before the automation can do anything. */
export const missing = (source: SignalSource, choice: SignalChoice) => asked(source, choice).filter((field) => valueOf(field, choice) === undefined);

/** The words a text must hold, as a text inside a Home Assistant template. */
const templateText = (words: string) => `'${words.trim().toLowerCase().replace(/\\/g, "\\\\").replace(/'/g, "\\'")}'`;

/** `own`: the action goes into an automation of the person's own, which has no event of ours: a field it would bring is
 *  its default there. `kind`: how the chosen entity starts one. */
export function signalAutomation(source: SignalSource, choice: SignalChoice, kind: TriggerKind | null, screenName = "", own = false): Automation {
  const event = eventOf(source, choice), action = actionOf(source, choice);
  const words = (event?.fields || []).filter((field) => field.filter && choice.contains[field.id]?.trim());
  const from = own ? [] : brought(source, choice);
  const values = Object.fromEntries((action?.fields || []).map((field) =>
    [field.id, from.includes(field) ? `{{ trigger.event.data.${field.id} }}` : valueOf(field, choice)]));
  const name = text(source.name);
  return {
    alias: title([name, action && source.actions.length > 1 ? text(action.label) : "", ...words.map((field) => choice.contains[field.id].trim()), screenName].filter(Boolean).join(" · ")),
    description: t("editor.signals.description", { name }),
    triggers: event ? [eventTrigger(source.id, event.id)] : choice.entity && kind ? [trigger(choice.entity, kind)] : [],
    conditions: [
      ...words.map((field) => ({ condition: "template", value_template: `{{ ${templateText(choice.contains[field.id])} in trigger.event.data.${field.id} | lower }}` })),
      ...(choice.only ? [{ condition: "state", entity_id: choice.only, state: "on" }] : []),
    ],
    actions: action ? [{ event: ACTION, event_data: { source: source.id, action: action.id, screen: choice.screen || undefined, ...values } }] : [],
  };
}

// ---- An event of a source where any wizard asks what starts it (TriggerStep): `signal:<source>.<event>` ----
/** [{ id, name, hint }] for a searchable list. */
export const signalTriggers = (sources: SignalSource[] = []) => sources.flatMap((source) =>
  source.events.map((event) => ({ id: `signal:${source.id}.${event.id}`, name: `${text(source.name)} · ${text(event.label)}`, hint: event.hint ? text(event.hint) : "" })));
