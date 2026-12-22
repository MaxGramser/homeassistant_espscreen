<script setup lang="ts">
// Zoom, a part of Events (EventsView, docs/ZOOM.md "In an automation"): the wizard that builds an automation which brings a
// screen into a meeting (ZoomWizard) and the Zoom automations of Tessera. The part is there only in a home with a bridge.
import { ref } from "vue";
import { useAutomations } from "../composables/useAutomations";
import { t } from "../i18n";
import AutomationList from "./events/AutomationList.vue";
import ZoomWizard from "./events/ZoomWizard.vue";
import Icon from "./ui/Icon.vue";

const automations = useAutomations("zoom");
const wizard = ref(false);
</script>

<template>
  <div class="zoom-part" id="zoom-part">
    <section class="card event-create" id="zoom-create">
      <div class="event-create-text">
        <h2>{{ t("editor.zoom.hero.title") }}</h2>
        <p>{{ t("editor.zoom.hero.text") }}</p>
        <button type="button" class="btn primary event-create-button" id="zoom-wizard-open" @click="wizard = true"><Icon name="plus" />{{ t("editor.zoom.hero.create") }}</button>
      </div>
    </section>
    <section class="card" id="zoom-automations">
      <h2>{{ t("editor.events.install.listed") }}</h2>
      <AutomationList :listed="automations.listed.value" :empty="t('editor.events.parts.no_automation')" :refresh="automations.refresh" :remove="automations.remove" />
    </section>
    <ZoomWizard v-model:open="wizard" :save="automations.save" />
  </div>
</template>

<style scoped>
.zoom-part { display: grid; gap: 14px; }
.zoom-part h2 { font-size: 15px; margin: 0 0 10px; }
</style>
