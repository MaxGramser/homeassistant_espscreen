import { describe, expect, it } from "vitest";
import { actionYaml, automationYaml, trigger, triggerKind } from "../src/model/automation";
import { asked, missing, noChoice, signalAutomation, signalTriggers, type SignalSource } from "../src/model/signals";

const en = (words: string) => ({ en: words });
const meeting: SignalSource = {
  id: "calls_app", name: en("Calls"), icon: "", events: [
    { id: "started", label: en("It starts"), fields: [{ id: "title", kind: "text", label: en("Title"), filter: true }, { id: "room", kind: "text", label: en("Room") }] }],
  actions: [
    { id: "join", label: en("Join"), screens: "one", on: ["text.a"], fields: [{ id: "room", kind: "text", label: en("Room"), default: "next" }, { id: "camera", kind: "toggle", label: en("Camera"), default: false }] },
    { id: "leave", label: en("Leave"), screens: "any", on: [], fields: [] }],
};

describe("an automation of a source of signals", () => {
  it("hears its event, takes along what the event brings and leaves the rest at its default", () => {
    const choice = { ...noChoice(meeting), screen: "studio-screen" };
    expect(asked(meeting, choice).map((field) => field.id)).toEqual(["camera"]);
    const made = signalAutomation(meeting, choice, null, "Studio");
    expect(made).toMatchObject({
      alias: "Tessera: Calls · Join · Studio", conditions: [],
      triggers: [{ trigger: "event", event_type: "esp_screens_event", event_data: { source: "calls_app", event: "started" } }],
      actions: [{ event: "esp_screens_action", event_data: { source: "calls_app", action: "join", screen: "studio-screen", room: "{{ trigger.event.data.room }}", camera: false } }],
    });
    expect(automationYaml(made)).not.toContain("conditions");
  });
  it("holds the words of a text and what must be on as conditions", () => {
    const made = signalAutomation(meeting, { ...noChoice(meeting), contains: { title: " Alex's Voice-Over " }, only: "light.studio", screen: "a", values: { camera: true } }, null);
    expect(made.conditions).toEqual([
      { condition: "template", value_template: "{{ 'alex\\'s voice-over' in trigger.event.data.title | lower }}" },
      { condition: "state", entity_id: "light.studio", state: "on" },
    ]);
    expect(automationYaml(made)).toContain("camera: true");
  });
  it("starts from anything else as well, and then asks for what the event would have brought", () => {
    const choice = { ...noChoice(meeting), event: "", entity: "input_button.join", screen: "a", values: { room: "" } };
    expect(asked(meeting, choice).map((field) => field.id)).toEqual(["room", "camera"]);
    const made = signalAutomation(meeting, choice, "press");
    expect(made.triggers).toEqual([{ trigger: "state", entity_id: "input_button.join", not_from: ["unavailable", "unknown"] }]);
    expect(made.actions[0].event_data).toMatchObject({ room: "next" });
    expect(actionYaml(signalAutomation(meeting, { ...choice, event: "started" }, null, "", true).actions[0])).toContain("room: next");
  });
  it("means every screen without one, and waits for a field that has no default", () => {
    expect(actionYaml(signalAutomation(meeting, { ...noChoice(meeting), action: "leave" }, null).actions[0])).not.toContain("screen:");
    const needy = { ...meeting, events: [], actions: [{ ...meeting.actions[1], fields: [{ id: "minutes", kind: "number" as const, label: en("Minutes") }] }] };
    expect(missing(needy, noChoice(needy)).map((field) => field.id)).toEqual(["minutes"]);
    expect(missing(needy, { ...noChoice(needy), values: { minutes: 0 } })).toEqual([]);
  });
  it("gives its events to every other wizard as what starts it", () => {
    const [first] = signalTriggers([meeting]);
    expect(first).toMatchObject({ id: "signal:calls_app.started", name: "Calls · It starts" });
    expect(triggerKind(first.id)).toBe("signal");
    expect(trigger(first.id, "signal")).toEqual({ trigger: "event", event_type: "esp_screens_event", event_data: { source: "calls_app", event: "started" } });
  });
});
