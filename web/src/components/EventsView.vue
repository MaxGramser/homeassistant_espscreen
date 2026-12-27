<script setup lang="ts">
// Events (app 0.4.91): what Home Assistant shows on the screens, a page of parts like Settings (model/parts.ts,
// docs/PAGES.md "Pages of parts"). It opens on a list of its parts, each with one line of what is set now, and a part
// opens on its own address (#/events/<kind>, ui.eventsKind): an alert (AlertsView) and a doorbell's ring (DoorbellView)
// that an automation fires, the alarm going off (AlarmView), which the screens follow themselves, and what rings when one
// screen calls another (CallsView). Zoom and every plugin that has something for automations bring a part of their own
// (SignalsView, docs/SIGNALS.md).
import { computed, onMounted, watch } from "vue";
import { t } from "../i18n";
import type { PartRow } from "../model/parts";
import { text } from "../model/plugins";
import { PART_LOOK, SIGNAL_LOOK, type EventPart } from "../model/settings-parts";
import { useAlarmsStore } from "../stores/alarms";
import { useAutomationsStore, type AutomationKind } from "../stores/automations";
import { useInventoryStore } from "../stores/inventory";
import { useSoundsStore } from "../stores/sounds";
import { useUiStore } from "../stores/ui";
import AlarmView from "./AlarmView.vue";
import AlertsView from "./AlertsView.vue";
import CallsView from "./CallsView.vue";
import DoorbellView from "./DoorbellView.vue";
import PartsPage from "./parts/PartsPage.vue";
import SignalsView from "./SignalsView.vue";

const ui = useUiStore();
const sounds = useSoundsStore();
const inv = useInventoryStore();

// What the list says of each part, from the stores every part reads too: the automations of Tessera in Home Assistant
// (stores/automations.ts), the alarm panels (stores/alarms.ts), the ring of a call (stores/sounds.ts). A change in a part
// shows here at once.
const automations = useAutomationsStore();
const alarms = useAlarmsStore();
onMounted(() => {
  void automations.refresh("alert", false);
  void automations.refresh("doorbell", false);
  void alarms.load().catch(() => undefined);
  void sounds.load().catch(() => undefined);
});
const sources = computed(() => inv.inventory.signals || []);
watch(() => sources.value.map((source) => source.id).join(), () => { for (const source of sources.value) if (source.actions.length) void automations.refresh(source.id, false); }, { immediate: true });
const automationsLine = (kind: AutomationKind) => {
  if (!automations.known[kind]) return "";
  const n = automations.listed[kind].length;
  return n ? t("editor.events.parts.automations", { n }, n) : t("editor.events.parts.no_automation");
};
const alarmLine = computed(() => {
  const n = alarms.view?.alarms.length;
  return n === undefined ? "" : n ? t("editor.events.parts.alarm_panels", { n }, n) : t("editor.events.parts.no_alarm");
});
const callLine = computed(() => {
  const ring = sounds.view?.kinds.call?.default;
  return ring ? t("editor.events.parts.rings_with", { sound: sounds.nameOf(ring) }) : "";
});

const fixed = (id: EventPart, title: string, summary: string): PartRow => ({ id, title, summary, ...PART_LOOK[id] });
const rows = computed<PartRow[]>(() => [
  fixed("alerts", t("editor.events.alerts"), automationsLine("alert")),
  fixed("doorbell", t("editor.events.doorbell"), automationsLine("doorbell")),
  ...sources.value.map((source) => ({ id: source.id, title: text(source.name), glyph: source.icon,
    summary: source.actions.length ? automationsLine(source.id) : source.events.map((event) => text(event.label)).join(" · "), ...SIGNAL_LOOK })),
  fixed("alarm", t("editor.events.alarm"), alarmLine.value),
  fixed("calls", t("editor.events.calls"), callLine.value),
]);
// The part the address names, null for the list: also for a source this home no longer has (its plugin is gone).
const open = computed(() => (rows.value.some((row) => row.id === ui.eventsKind) ? ui.eventsKind : null));
const source = computed(() => sources.value.find((one) => one.id === open.value));
</script>

<template>
  <PartsPage id="events-page" close-id="close-events" list-id="events-parts" row-prefix="events-part" :wide="Boolean(open)"
    :eyebrow="t('editor.events.eyebrow')" :title="t('editor.nav.events')" :intro="t('editor.events.intro')" :close-label="t('editor.common.back')"
    :rows="rows" :open="open" @open="ui.openEvents" @close="ui.go('')">
    <AlertsView v-if="open === 'alerts'" />
    <DoorbellView v-else-if="open === 'doorbell'" />
    <SignalsView v-else-if="source" :key="source.id" :source="source" />
    <AlarmView v-else-if="open === 'alarm'" />
    <CallsView v-else />
  </PartsPage>
</template>
