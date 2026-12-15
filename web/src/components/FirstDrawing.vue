<script setup lang="ts">
// The first time, said once and with how far it is (stores/first-drawing.ts): over the pages or the screens that are still
// to be drawn, in the middle of them, and out of the way of every click.
import { computed } from "vue";
import { t } from "../i18n";
import { useFirstDrawingStore } from "../stores/first-drawing";
import Icon from "./ui/Icon.vue";

const first = useFirstDrawingStore();
const step = computed(() => (first.stuck ? t("editor.first_drawing.again")
  : first.preparing ? t("editor.first_drawing.preparing", { percent: first.percent })
  : first.fetching ? t("editor.first_drawing.fetching", { percent: first.percent })
    : t(`editor.first_drawing.drawing_${first.what}`)));
</script>

<template>
  <Transition name="first-drawing">
    <div v-if="first.shown" class="first-drawing" :class="{ stuck: first.stuck }">
      <div class="first-drawing-card">
        <span class="first-drawing-icon" aria-hidden="true"><Icon name="view-dashboard-outline" /></span>
        <!-- Heard once: the steps under it change too often to be read out. -->
        <div role="status"><b>{{ t(`editor.first_drawing.${first.what}`) }}</b><p>{{ t("editor.first_drawing.hint") }}</p></div>
        <span class="first-drawing-bar" role="progressbar" :aria-label="t(`editor.first_drawing.${first.what}`)" aria-valuemin="0" aria-valuemax="100" :aria-valuenow="first.percent">
          <i :style="{ width: `${Math.max(4, first.percent)}%` }"></i>
        </span>
        <small>{{ step }}</small>
      </div>
    </div>
  </Transition>
</template>

<style scoped>
/* Over the page beside the sidebar, which a phone has none of. */
.first-drawing { position: fixed; inset: 0 0 0 var(--side-w, 0px); z-index: 30; display: grid; place-items: center; padding: 16px; pointer-events: none; }
.app.phone .first-drawing { left: 0; }
.first-drawing-card { width: min(380px, 100%); display: grid; gap: 12px; justify-items: center; padding: 24px 24px 20px; border-radius: 18px; text-align: center;
  background: var(--surface); color: var(--ink); border: 1px solid var(--line); box-shadow: var(--pop-shadow); }
.first-drawing-icon { display: grid; place-items: center; width: 44px; height: 44px; border-radius: 13px; background: var(--accent-soft); color: var(--accent); font-size: 24px; }
.first-drawing-card b { display: block; font-size: 17px; line-height: 1.3; }
.first-drawing-card p { margin: 4px 0 0; font-size: 14px; line-height: 1.45; color: var(--ink-2); }
.first-drawing-bar { width: 100%; height: 6px; margin-top: 4px; border-radius: 3px; background: var(--seg); overflow: hidden; }
.first-drawing-bar i { display: block; height: 100%; border-radius: inherit; background: var(--accent); transition: width 0.35s ease-out; }
.stuck .first-drawing-bar i { background: var(--warn); }
.first-drawing-card small { font-size: 12.5px; color: var(--muted); font-variant-numeric: tabular-nums; }
.first-drawing-enter-active, .first-drawing-leave-active { transition: opacity 0.25s ease; }
.first-drawing-enter-from, .first-drawing-leave-to { opacity: 0; }
@media (prefers-reduced-motion: reduce) { .first-drawing-bar i, .first-drawing-enter-active, .first-drawing-leave-active { transition: none; } }
</style>
