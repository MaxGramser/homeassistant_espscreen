<script setup lang="ts">
// A part of Events for one source of signals (model/signals.ts, docs/SIGNALS.md): Zoom, or a plugin. Everything on it
// comes from what the source declared: the wizard for what it can do (SignalWizard), the automations there are, and what
// it tells Home Assistant, each with its trigger to paste into an automation of the person's own.
import { ref } from "vue";
import { useAutomations } from "../composables/useAutomations";
import { t } from "../i18n";
import { actionYaml } from "../model/automation";
import { text } from "../model/plugins";
import { eventTrigger, type SignalSource } from "../model/signals";
import { useUiStore } from "../stores/ui";
import AutomationList from "./events/AutomationList.vue";
import SignalWizard from "./events/SignalWizard.vue";
import Icon from "./ui/Icon.vue";

const props = defineProps<{ source: SignalSource }>();
const ui = useUiStore();
const automations = useAutomations(props.source.id);
const wizard = ref(false);
const copy = (event: string) => ui.copyText(actionYaml(eventTrigger(props.source.id, event)), undefined, "yaml");
</script>

<template>
  <div class="signals-part" id="signals-part" :data-source="source.id">
    <section v-if="source.actions.length" class="card event-create" id="signals-create">
      <div class="event-create-text">
        <h2>{{ source.actions.length === 1 ? text(source.actions[0].label) : text(source.name) }}</h2>
        <p v-if="source.summary">{{ text(source.summary) }}</p>
        <button type="button" class="btn primary event-create-button" id="signals-wizard-open" @click="wizard = true"><Icon name="plus" />{{ t("editor.signals.create") }}</button>
      </div>
    </section>
    <section v-if="source.actions.length" class="card" id="signals-automations">
      <h2>{{ t("editor.events.install.listed") }}</h2>
      <AutomationList :listed="automations.listed.value" :empty="t('editor.events.parts.no_automation')" :refresh="automations.refresh" :remove="automations.remove" />
    </section>
    <section v-if="source.events.length" class="card" id="signals-tells">
      <h2>{{ t("editor.signals.tells") }}</h2>
      <div v-for="event in source.events" :key="event.id" class="tell" :data-event="event.id">
        <span><b>{{ text(event.label) }}</b><small v-if="event.hint">{{ text(event.hint) }}</small></span>
        <button type="button" class="btn quiet mini" @click="copy(event.id)">{{ t("editor.events.wizard.finish.copy") }}</button>
      </div>
      <p class="hint">{{ t("editor.signals.tells_hint") }}</p>
    </section>
    <SignalWizard v-if="source.actions.length" v-model:open="wizard" :source="source" :save="automations.save" />
  </div>
</template>

<style scoped>
.signals-part { display: grid; gap: 14px; }
.signals-part > .card:not(.event-create) h2 { font-size: 15px; margin: 0 0 10px; }
.tell { display: flex; align-items: center; gap: 12px; padding: 8px 0; border-bottom: 1px solid var(--line); }
.tell > span { display: grid; gap: 2px; flex: 1; min-width: 0; }
.tell b { font-size: 13.5px; }
.tell small { color: var(--muted); font-size: 12px; }
</style>
