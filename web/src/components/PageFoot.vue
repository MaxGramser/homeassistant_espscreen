<script setup lang="ts">
// What stands at the bottom of the screen, as one choice (composables/usePageFoot.ts): the row SettingRows.vue shows in
// place of the screen's switches Page buttons and Dock always visible, wherever those are set.
import { t } from "../i18n";
import { usePageFoot } from "../composables/usePageFoot";
import Segmented from "./Segmented.vue";

const { foot, choices, disabled, hint, pick } = usePageFoot();
</script>

<template>
  <div class="srow page-foot">
    <span id="page-foot-label" class="s-label">{{ t("editor.pages.foot.label") }}</span>
    <Segmented :choices="choices" :value="foot" :disabled="disabled" aria-labelledby="page-foot-label" @pick="pick" />
    <small class="help">{{ hint }}</small>
  </div>
</template>

<style scoped>
.page-foot { display: grid; justify-items: start; justify-content: stretch; gap: 6px; }
.insp-sec-body > .page-foot { justify-items: stretch; gap: 8px; }
.insp-sec-body > .page-foot :deep(.seg button) { flex: 1; justify-content: center; }
</style>
