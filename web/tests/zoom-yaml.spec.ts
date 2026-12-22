import { describe, expect, it } from "vitest";
import { actionYaml, automationYaml } from "../src/model/automation";
import { noZoomChoice, zoomAutomation } from "../src/model/zoom-yaml";

describe("a Zoom meeting that brings a screen in", () => {
  it("asks for nothing more than its moment, and goes in with everything off", () => {
    const made = zoomAutomation({ ...noZoomChoice(), screen: "studio-screen" }, "Studio");
    expect(made).toMatchObject({
      alias: "Tessera: Zoom · Studio", conditions: [],
      triggers: [{ trigger: "event", event_type: "esp_screens_zoom_meeting", event_data: { moment: "planned" } }],
      actions: [{ event: "esp_screens_zoom_join", event_data: { meeting: "{{ trigger.event.data.meeting }}", screen: "studio-screen", microphone: false, speaker: false, camera: false } }],
    });
    expect(automationYaml(made)).not.toContain("conditions");
  });
  it("holds the words of the title and what must be on as conditions", () => {
    const made = zoomAutomation({ ...noZoomChoice(), moment: "started", contains: " Max's Voice-Over ", only: "light.studio", screen: "a", speaker: true });
    expect(made.conditions).toEqual([
      { condition: "template", value_template: "{{ 'max\\'s voice-over' in trigger.event.data.title | lower }}" },
      { condition: "state", entity_id: "light.studio", state: "on" },
    ]);
    expect(automationYaml(made)).toContain('state: "on"');
  });
  it("is about the next meeting in an automation of one's own", () => {
    expect(actionYaml(zoomAutomation({ ...noZoomChoice(), screen: "a" }, "", true).actions[0])).toContain("meeting: next");
  });
});
