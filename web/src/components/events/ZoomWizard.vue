<script setup lang="ts">
// Zoom's wizard (Events, Zoom; docs/ZOOM.md "In an automation"): when, what must be on, which screen, what it goes in with,
// then the automation into Home Assistant or its action alone (WizardFinish). Everything starts off: a screen nobody
// touched opens no microphone, sound or camera unless the person says so here.
import { computed, reactive, ref, watch } from "vue";
import { useBusy } from "../../composables/useBusy";
import { t } from "../../i18n";
import { screenValue } from "../../model/alert-yaml";
import { actionYaml } from "../../model/automation";
import { iconGlyph } from "../../model/ui-icons";
import { noZoomChoice, ONLY_DOMAINS, zoomAutomation } from "../../model/zoom-yaml";
import { useInventoryStore } from "../../stores/inventory";
import { useUiStore } from "../../stores/ui";
import CheckRow from "../ui/CheckRow.vue";
import Icon from "../ui/Icon.vue";
import UiChoiceCards from "../ui/UiChoiceCards.vue";
import UiPicker from "../ui/UiPicker.vue";
import UiWizard from "../ui/UiWizard.vue";
import WizardFinish, { type Finish } from "./WizardFinish.vue";

const props = defineProps<{ open: boolean; save: (automation: ReturnType<typeof zoomAutomation>, id?: string | null) => Promise<{ id: string }> }>();
const emit = defineEmits<{ "update:open": [open: boolean] }>();
const inv = useInventoryStore();
const ui = useUiStore();
const steps = computed(() => [...["when", "only", "screen", "starts"].map((id) => ({ id, title: t(`editor.zoom.steps.${id}.title`), help: t(`editor.zoom.steps.${id}.help`) })),
  { id: "add", title: t("editor.doorbell.wizard.steps.add.title"), help: t("editor.doorbell.wizard.steps.add.help") }]);
const step = ref(1);
const finish = ref<Finish>("automation");
const choice = reactive(noZoomChoice());
const moments = computed(() => (["planned", "started"] as const).map((id) => ({ value: id, title: t(`editor.zoom.moment.${id}`), detail: t(`editor.zoom.moment.${id}_detail`),
  glyph: iconGlyph(id === "planned" ? "clock-outline" : "video") })));
const entities = computed(() => inv.inventory.entities || []);
const nameOf = (id: string) => entities.value.find((e) => e.id === id)?.name || id;
const able = computed(() => entities.value.filter((e) => ONLY_DOMAINS.includes(e.id.split(".", 1)[0])).map((e) => ({ id: e.id, name: e.name || e.id, hint: [e.area, e.id].filter(Boolean).join(" · ") })));
const screens = computed(() => inv.inventory.screens.filter((s) => !s.virtual && s.zoom_tiles).map((s) => ({ value: screenValue(s), title: s.name, detail: s.area || "", glyph: iconGlyph("monitor") })));
const screenName = computed(() => screens.value.find((s) => s.value === choice.screen)?.title || choice.screen);
const PARTS = ["microphone", "speaker", "camera"] as const;
const on = computed(() => PARTS.filter((part) => choice[part]).map((part) => t(`editor.zoom.with.${part}`)).join(", ") || t("editor.zoom.with.nothing"));
const automation = computed(() => zoomAutomation(choice, screenName.value, finish.value === "action"));
const ready = computed(() => steps.value[step.value - 1]?.id !== "screen" || Boolean(choice.screen));

const { busy: saving, run: whileSaving } = useBusy();
const saved = ref<{ id: string } | null>(null);
const error = ref("");
const add = () => whileSaving(async () => {
  error.value = "";
  try { saved.value = await props.save(automation.value, saved.value?.id); } catch (e: any) { error.value = e.message; }
});
// One screen that can: it is the one. A new wizard starts afresh once the last one was added.
watch(() => props.open, (open) => {
  if (open && saved.value) { Object.assign(choice, noZoomChoice()); saved.value = null; error.value = ""; step.value = 1; finish.value = "automation"; }
  if (open && !choice.screen && screens.value.length === 1) choice.screen = screens.value[0].value;
});
</script>

<template>
  <UiWizard :open="open" :title="t('editor.zoom.title')" :steps="steps" v-model:step="step" :ready="ready" @update:open="(value) => emit('update:open', value)">
    <template #when>
      <UiChoiceCards :model-value="choice.moment" :cards="moments" :label="t('editor.zoom.steps.when.title')" @update:model-value="(id) => (choice.moment = id as 'planned' | 'started')" />
      <div class="field"><label class="f-label" for="zoom-contains">{{ t("editor.zoom.contains") }}</label>
        <input id="zoom-contains" v-model="choice.contains" maxlength="60" placeholder="voice-over" />
        <small class="hint">{{ t("editor.zoom.contains_hint") }}</small></div>
    </template>
    <template #only>
      <UiPicker id="zoom-only" :items="able" :placeholder="t('editor.plugin_tile.search')" :empty="t('editor.events.wizard.none')" width="var(--reka-popover-trigger-width)" @pick="(id: string) => (choice.only = id)">
        <template #trigger><button type="button" class="ghost-btn wide-pick"><Icon name="magnify" />{{ choice.only ? nameOf(choice.only) : t("editor.zoom.pick_only") }}</button></template>
      </UiPicker>
      <button v-if="choice.only" type="button" class="btn quiet mini" id="zoom-only-clear" @click="choice.only = ''">{{ t("editor.events.install.remove") }}</button>
    </template>
    <template #screen>
      <UiChoiceCards v-if="screens.length" :model-value="choice.screen" :cards="screens" :label="t('editor.zoom.steps.screen.title')" @update:model-value="(id) => (choice.screen = id)" />
      <p v-else class="hint" id="zoom-no-screen">{{ t("editor.zoom.no_screen") }}</p>
    </template>
    <template #starts>
      <CheckRow v-for="part in PARTS" :id="`zoom-${part}`" :key="part" :checked="choice[part]" @toggle="choice[part] = !choice[part]"><strong>{{ t(`editor.zoom.with.${part}`) }}</strong></CheckRow>
    </template>
    <template #add>
      <WizardFinish v-model="finish" id="zoom" :automation="automation" trigger="zoom" :saved="saved" :error="error">
        <template #summary>
          <dl class="summary">
            <dt>{{ t("editor.events.wizard.summary.starts") }}</dt><dd>{{ t(`editor.zoom.moment.${choice.moment}`) }}</dd>
            <template v-if="choice.contains.trim()"><dt>{{ t("editor.zoom.contains") }}</dt><dd>{{ choice.contains.trim() }}</dd></template>
            <template v-if="choice.only"><dt>{{ t("editor.zoom.only") }}</dt><dd>{{ nameOf(choice.only) }}</dd></template>
            <dt>{{ t("editor.events.wizard.summary.screens") }}</dt><dd>{{ screenName }}</dd>
            <dt>{{ t("editor.zoom.steps.starts.title") }}</dt><dd>{{ on }}</dd>
            <dt>{{ t("editor.events.wizard.summary.title") }}</dt><dd>{{ automation.alias }}</dd>
          </dl>
        </template>
      </WizardFinish>
    </template>
    <template #footer="{ last }">
      <template v-if="last">
        <button v-if="saved" type="button" class="btn primary" @click="emit('update:open', false)">{{ t("editor.events.wizard.done") }}</button>
        <button v-else-if="finish === 'action'" type="button" class="btn primary" id="zoom-copy-action" @click="ui.copyText(actionYaml(automation.actions[0]), undefined, 'yaml')">{{ t("editor.events.wizard.finish.copy") }}</button>
        <button v-else type="button" class="btn primary" id="zoom-install" :disabled="saving" @click="add">{{ saving ? t("editor.events.install.saving") : t("editor.events.install.add") }}</button>
      </template>
    </template>
  </UiWizard>
</template>

<style scoped>
.wide-pick { width: 100%; justify-content: flex-start; }
.summary { display: grid; grid-template-columns: max-content 1fr; gap: 8px 16px; margin: 0; font-size: 13.5px; }
.summary dt { color: var(--muted); }
.summary dd { margin: 0; overflow-wrap: anywhere; }
</style>
