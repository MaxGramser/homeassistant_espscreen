<script setup lang="ts">
// What stands under the tiles of every page, as one choice: the page buttons, the Dock or nothing. On the screen and in
// Home Assistant these are two switches, Page buttons and Dock always visible, of which the Dock goes first. Only for a
// screen that has both; another has the switch for its page buttons.
import { computed } from "vue";
import { t } from "../i18n";
import Segmented from "./Segmented.vue";
import { useScreenStore } from "../stores/screen";
import { useSettingsStore } from "../stores/settings";

type Foot = "buttons" | "dock" | "none";
const settings = useSettingsStore();
const scr = useScreenStore();
const view = computed(() => settings.settingsView());
const values = computed(() => settings.settingValues());
const foot = computed<Foot>(() => (values.value.dock_standing ? "dock" : values.value.page_buttons === false ? "none" : "buttons"));
const choices = computed(() => (["buttons", "dock", "none"] as const).map((key) => [key, t(`editor.pages.foot.${key}`)] as const));
const disabled = computed(() => (view.value?.owner === "screen" && !scr.currentScreen?.online) || Boolean(view.value?.unavailable.some((key) => key === "dock_standing" || key === "page_buttons")));
function pick(next: Foot) {
  if (next === foot.value) return;
  if (Boolean(values.value.dock_standing) !== (next === "dock")) settings.setSetting("dock_standing", next === "dock", 150);
  // The Dock leaves the page buttons as they were, so turning it off brings back what stood there.
  if (next !== "dock" && (values.value.page_buttons !== false) !== (next === "buttons")) settings.setSetting("page_buttons", next === "buttons", 150);
}
</script>

<template>
  <div class="f page-foot">
    <span id="page-foot-label" class="f-label">{{ t("editor.pages.foot.label") }}</span>
    <Segmented :choices="choices" :value="foot" :disabled="disabled" aria-labelledby="page-foot-label" @pick="pick" />
    <small class="help">{{ t(`editor.pages.foot.hint_${foot}`) }}</small>
  </div>
</template>
