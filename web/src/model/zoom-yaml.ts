// A Zoom meeting that brings a screen in by itself (docs/ZOOM.md, "In an automation"): the automation Events, Zoom builds from
// what the person picked. It hears the app's esp_screens_zoom_meeting (screen_manager/app/zoom_calls.py) and fires
// esp_screens_zoom_join, whose fields are off when they are not said. Pure, with the words from the translations.
import { t } from "../i18n";
import { title, type Automation } from "./automation";

export type ZoomMoment = "planned" | "started";
export type ZoomChoice = { moment: ZoomMoment; contains: string; only: string; screen: string; microphone: boolean; speaker: boolean; camera: boolean };
export const noZoomChoice = (): ZoomChoice => ({ moment: "planned", contains: "", only: "", screen: "", microphone: false, speaker: false, camera: false });
/** What can be on or off, and so be a condition. */
export const ONLY_DOMAINS = ["light", "switch", "input_boolean", "binary_sensor"];

const MEETING = "esp_screens_zoom_meeting", JOIN = "esp_screens_zoom_join";
/** The words a title must hold, as a text inside a Home Assistant template. */
const templateText = (text: string) => `'${text.trim().toLowerCase().replace(/\\/g, "\\\\").replace(/'/g, "\\'")}'`;

/** `own`: the action goes into an automation of the person's own, which knows no meeting: then it is the next one. */
export function zoomAutomation(choice: ZoomChoice, screenName = "", own = false): Automation {
  const contains = choice.contains.trim();
  return {
    alias: title(["Zoom", contains, screenName].filter(Boolean).join(" · ")),
    description: t("editor.zoom.description"),
    triggers: [{ trigger: "event", event_type: MEETING, event_data: { moment: choice.moment } }],
    conditions: [
      ...(contains ? [{ condition: "template", value_template: `{{ ${templateText(contains)} in trigger.event.data.title | lower }}` }] : []),
      ...(choice.only ? [{ condition: "state", entity_id: choice.only, state: "on" }] : []),
    ],
    actions: [{ event: JOIN, event_data: {
      meeting: own ? "next" : "{{ trigger.event.data.meeting }}", screen: choice.screen,
      microphone: choice.microphone, speaker: choice.speaker, camera: choice.camera,
    } }],
  };
}
