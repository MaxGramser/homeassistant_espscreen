<script setup lang="ts">
// The wizard of a source of signals (Zoom, a plugin; model/signals.ts, docs/SIGNALS.md), made from what it declared: when,
// what must be on, what to do (when it can do more than one thing), which screen, how (the action's fields the event does
// not bring), then the automation into Home Assistant or its action alone (WizardFinish).
import { computed, reactive, ref, watch } from "vue";
import { useBusy } from "../../composables/useBusy";
import { t } from "../../i18n";
import { screenValue } from "../../model/alert-yaml";
import { actionYaml, triggerKind, type Automation } from "../../model/automation";
import { text } from "../../model/plugins";
import { actionOf, asked, eventOf, missing, noChoice, ONLY_DOMAINS, signalAutomation, signalTriggers, valueOf, type SignalField, type SignalSource } from "../../model/signals";
import { iconGlyph } from "../../model/ui-icons";
import { useInventoryStore } from "../../stores/inventory";
import { useUiStore } from "../../stores/ui";
import CheckRow from "../ui/CheckRow.vue";
import Icon from "../ui/Icon.vue";
import UiChoiceCards from "../ui/UiChoiceCards.vue";
import UiPicker from "../ui/UiPicker.vue";
import UiWizard from "../ui/UiWizard.vue";
import TriggerStep from "./TriggerStep.vue";
import WizardFinish, { type Finish } from "./WizardFinish.vue";

const OTHER = "__other", EVERY = "__every";
const props = defineProps<{ open: boolean; source: SignalSource; save: (automation: Automation, id?: string | null) => Promise<{ id: string }> }>();
const emit = defineEmits<{ "update:open": [open: boolean] }>();
const inv = useInventoryStore();
const ui = useUiStore();
const step = ref(1);
const finish = ref<Finish>("automation");
const choice = reactive(noChoice(props.source));
const entities = computed(() => inv.inventory.entities || []);
const nameOf = (id: string) => entities.value.find((e) => e.id === id)?.name || signalTriggers(inv.inventory.signals).find((one) => one.id === id)?.name || id;

// What starts it: the source's own events, and "something else", any entity of the person's own.
const events = computed(() => [
  ...props.source.events.map((event) => ({ value: event.id, title: text(event.label), detail: event.hint ? text(event.hint) : "", glyph: props.source.icon })),
  { value: OTHER, title: t("editor.events.wizard.other"), detail: t("editor.events.wizard.other_detail"), glyph: iconGlyph("home-assistant") },
]);
const event = computed(() => eventOf(props.source, choice));
const filters = computed(() => event.value?.fields.filter((field) => field.filter) || []);
const able = computed(() => entities.value.filter((e) => ONLY_DOMAINS.includes(e.id.split(".", 1)[0])).map((e) => ({ id: e.id, name: e.name || e.id, hint: [e.area, e.id].filter(Boolean).join(" · ") })));

const action = computed(() => actionOf(props.source, choice));
const actions = computed(() => props.source.actions.map((one) => ({ value: one.id, title: text(one.label), detail: one.hint ? text(one.hint) : "" })));
const screens = computed(() => inv.inventory.screens.filter((s) => !s.virtual && action.value.on.includes(s.id)).map((s) => ({ value: screenValue(s), title: s.name, detail: s.area || "", glyph: iconGlyph("monitor") })));
const screenCards = computed(() => (action.value.screens === "any" ? [{ value: EVERY, title: t("editor.events.wizard.every_screen") }, ...screens.value] : screens.value));
const screenName = computed(() => screens.value.find((s) => s.value === choice.screen)?.title || choice.screen);
const fields = computed(() => asked(props.source, choice));
const said = (field: SignalField) => { const value = valueOf(field, choice); return field.kind === "choice" ? text(field.options?.find((one) => one.value === value)?.label || { en: String(value ?? "") }) : String(value ?? ""); };
const how = computed(() => [...fields.value.filter((field) => field.kind === "toggle" && valueOf(field, choice)).map((field) => text(field.label)),
  ...fields.value.filter((field) => field.kind !== "toggle" && said(field)).map((field) => `${text(field.label)}: ${said(field)}`)].join(", ") || t("editor.signals.nothing"));

const steps = computed(() => [
  ...["when", "only", ...(props.source.actions.length > 1 ? ["what"] : []), "screen", ...(fields.value.length ? ["with"] : [])]
    .map((id) => ({ id, title: t(`editor.signals.steps.${id}.title`), help: t(`editor.signals.steps.${id}.help`) })),
  { id: "add", title: t("editor.doorbell.wizard.steps.add.title"), help: t("editor.doorbell.wizard.steps.add.help") }]);
const automation = computed(() => signalAutomation(props.source, choice, choice.entity ? triggerKind(choice.entity) : null, screenName.value, finish.value === "action"));
const started = computed(() => automation.value.triggers.length > 0);
const ready = computed(() => ({
  screen: action.value.screens === "any" ? screens.value.length > 0 : Boolean(choice.screen),
  with: !missing(props.source, choice).length,
} as Record<string, boolean>)[steps.value[step.value - 1]?.id] ?? true);

const { busy: saving, run: whileSaving } = useBusy();
const saved = ref<{ id: string } | null>(null);
const error = ref("");
const add = () => whileSaving(async () => {
  error.value = "";
  try { saved.value = await props.save(automation.value, saved.value?.id); } catch (e: any) { error.value = e.message; }
});
// Another action is done by other screens and asks other things; one screen that can: it is the one.
const settle = () => {
  if (!screens.value.some((s) => s.value === choice.screen)) choice.screen = "";
  if (!choice.screen && action.value.screens === "one" && screens.value.length === 1) choice.screen = screens.value[0].value;
};
watch(() => choice.action, () => { choice.values = {}; settle(); });
watch(step, (now) => { if (now === steps.value.length && !started.value && !saved.value) finish.value = "action"; });
// A new wizard starts afresh once the last one was added.
watch(() => props.open, (open) => {
  if (open && saved.value) { Object.assign(choice, noChoice(props.source)); saved.value = null; error.value = ""; step.value = 1; finish.value = "automation"; }
  if (open) settle();
});
</script>

<template>
  <UiWizard :open="open" :title="t('editor.signals.title', { name: text(source.name) })" :steps="steps" v-model:step="step" :ready="ready" @update:open="(value) => emit('update:open', value)">
    <template #when>
      <UiChoiceCards v-if="source.events.length" :model-value="choice.event || OTHER" :cards="events" :label="t('editor.signals.steps.when.title')" @update:model-value="(id) => (choice.event = id === OTHER ? '' : id)" />
      <TriggerStep v-if="!event" id="signals-trigger" v-model="choice.entity" />
      <div v-for="field in filters" :key="field.id" class="field"><label class="f-label" :for="`signals-contains-${field.id}`">{{ t("editor.signals.contains", { field: text(field.label) }) }}</label>
        <input :id="`signals-contains-${field.id}`" v-model="choice.contains[field.id]" maxlength="60" />
        <small class="hint">{{ t("editor.signals.contains_hint") }}</small></div>
    </template>
    <template #only>
      <UiPicker id="signals-only" :items="able" :placeholder="t('editor.plugin_tile.search')" :empty="t('editor.events.wizard.none')" width="var(--reka-popover-trigger-width)" @pick="(id: string) => (choice.only = id)">
        <template #trigger><button type="button" class="ghost-btn wide-pick"><Icon name="magnify" />{{ choice.only ? nameOf(choice.only) : t("editor.signals.pick_only") }}</button></template>
      </UiPicker>
      <button v-if="choice.only" type="button" class="btn quiet mini" id="signals-only-clear" @click="choice.only = ''">{{ t("editor.events.install.remove") }}</button>
    </template>
    <template #what>
      <UiChoiceCards :model-value="action.id" :cards="actions" :label="t('editor.signals.steps.what.title')" @update:model-value="(id) => (choice.action = id)" />
    </template>
    <template #screen>
      <UiChoiceCards v-if="screens.length" :model-value="choice.screen || EVERY" :cards="screenCards" :label="t('editor.signals.steps.screen.title')" @update:model-value="(id) => (choice.screen = id === EVERY ? '' : id)" />
      <p v-else class="hint" id="signals-no-screen">{{ t("editor.signals.no_screen") }}</p>
    </template>
    <template #with>
      <template v-for="field in fields" :key="field.id">
        <CheckRow v-if="field.kind === 'toggle'" :id="`signals-${field.id}`" :checked="Boolean(valueOf(field, choice))" @toggle="choice.values[field.id] = !valueOf(field, choice)"><strong>{{ text(field.label) }}</strong></CheckRow>
        <div v-else class="field"><label class="f-label" :for="`signals-${field.id}`">{{ text(field.label) }}</label>
          <UiChoiceCards v-if="field.kind === 'choice'" :id="`signals-${field.id}`" :model-value="String(valueOf(field, choice) ?? '')" :label="text(field.label)"
            :cards="(field.options || []).map((one) => ({ value: one.value, title: text(one.label) }))" @update:model-value="(id) => (choice.values[field.id] = id)" />
          <input v-else-if="field.kind === 'number'" :id="`signals-${field.id}`" v-model.number="choice.values[field.id]" type="number" step="any" :placeholder="String(field.default ?? '')" />
          <input v-else :id="`signals-${field.id}`" v-model="choice.values[field.id]" maxlength="255" :placeholder="String(field.default ?? '')" />
          <small v-if="field.hint" class="hint">{{ text(field.hint) }}</small></div>
      </template>
    </template>
    <template #add>
      <WizardFinish v-model="finish" id="signals" :automation="automation" :trigger="started ? 'ready' : ''" :saved="saved" :error="error">
        <template #summary>
          <dl class="summary">
            <dt>{{ t("editor.events.wizard.summary.starts") }}</dt><dd>{{ event ? text(event.label) : nameOf(choice.entity) }}</dd>
            <template v-for="field in filters" :key="field.id"><template v-if="choice.contains[field.id]?.trim()"><dt>{{ t("editor.signals.contains", { field: text(field.label) }) }}</dt><dd>{{ choice.contains[field.id].trim() }}</dd></template></template>
            <template v-if="choice.only"><dt>{{ t("editor.signals.only") }}</dt><dd>{{ nameOf(choice.only) }}</dd></template>
            <template v-if="source.actions.length > 1"><dt>{{ t("editor.signals.steps.what.title") }}</dt><dd>{{ text(action.label) }}</dd></template>
            <dt>{{ t("editor.events.wizard.summary.screens") }}</dt><dd>{{ screenName || t("editor.events.wizard.every_screen") }}</dd>
            <template v-if="fields.length"><dt>{{ t("editor.signals.steps.with.title") }}</dt><dd>{{ how }}</dd></template>
            <dt>{{ t("editor.events.wizard.summary.title") }}</dt><dd>{{ automation.alias }}</dd>
          </dl>
        </template>
      </WizardFinish>
    </template>
    <template #footer="{ last }">
      <template v-if="last">
        <button v-if="saved" type="button" class="btn primary" @click="emit('update:open', false)">{{ t("editor.events.wizard.done") }}</button>
        <button v-else-if="finish === 'action'" type="button" class="btn primary" id="signals-copy-action" @click="ui.copyText(actionYaml(automation.actions[0]), undefined, 'yaml')">{{ t("editor.events.wizard.finish.copy") }}</button>
        <button v-else type="button" class="btn primary" id="signals-install" :disabled="saving || !started" @click="add">{{ saving ? t("editor.events.install.saving") : t("editor.events.install.add") }}</button>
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
