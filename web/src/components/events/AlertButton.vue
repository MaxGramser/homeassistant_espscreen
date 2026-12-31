<script setup lang="ts">
// One button of an alert in its wizard (AlertWizard): its words, its colour (a key colour of theme.h's KEY_SWATCHES, or
// the button's own paint) and what it does when pressed: nothing but closing the alert, or one of Home Assistant's own
// actions for an entity the person picks (entity-actions, the actions Home Assistant offers for that entity, as a
// tile's Perform action lists them). The app performs it once, from whichever screen it is pressed on.
import { t } from "../../i18n";
import type { AlertButtonChoice } from "../../model/alert-yaml";
import EntityAction from "./EntityAction.vue";
import theme from "virtual:esp-screens-theme";

const props = defineProps<{ modelValue: AlertButtonChoice; id: string; label: string; maxlength?: number }>();
const emit = defineEmits<{ "update:modelValue": [value: AlertButtonChoice] }>();
const set = (part: Partial<AlertButtonChoice>) => emit("update:modelValue", { ...props.modelValue, ...part });
const hex = (value: number) => `#${value.toString(16).padStart(6, "0")}`;
</script>

<template>
  <section class="alert-button" :id="id" :aria-label="label">
    <header class="button-head">{{ label }}</header>
    <div class="field"><label class="f-label" :for="`${id}-text`">{{ t("editor.alerts.try.button") }}</label>
      <input :id="`${id}-text`" :value="modelValue.text" :maxlength="maxlength ?? 16" @input="set({ text: ($event.target as HTMLInputElement).value })" /></div>
    <div class="field"><span class="f-label">{{ t("editor.alerts.wizard.buttons.color") }}</span>
      <div class="keys">
        <button type="button" class="key plain" :aria-pressed="!modelValue.color ? 'true' : 'false'" :title="t('editor.alerts.wizard.buttons.own_color')" @click="set({ color: '' })" />
        <button v-for="k in theme.keys" :key="k.name" type="button" class="key" :style="{ background: hex(k.key) }" :aria-pressed="modelValue.color === k.name ? 'true' : 'false'" :title="k.name" @click="set({ color: k.name })" />
      </div></div>
    <div class="field"><span class="f-label">{{ t("editor.alerts.wizard.buttons.does") }}</span>
      <EntityAction :id="`${id}-entity`" :entity="modelValue.entity" :action="modelValue.action" :empty="t('editor.alerts.wizard.buttons.only_close')" clearable @pick="set" />
    </div>
  </section>
</template>

<style scoped>
.alert-button { display: grid; gap: 12px; align-content: start; padding: 14px; border: 1px solid var(--line); border-radius: 12px; background: var(--surface); min-width: 0; }
.button-head { font-size: 13px; font-weight: 600; color: var(--ink); }
.keys { display: flex; flex-wrap: wrap; gap: 6px; }
.key { width: 22px; height: 22px; border-radius: 50%; border: 1px solid var(--line); cursor: pointer; padding: 0; }
.key.plain { background: var(--surface-2); }
.key[aria-pressed="true"] { box-shadow: 0 0 0 2px var(--surface), 0 0 0 4px var(--accent); }
</style>
