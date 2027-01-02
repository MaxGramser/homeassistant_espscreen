<script setup lang="ts">
// Plugins share a screen's memory, and many at once can make it unstable: one line that opens for the rest. The tray says
// it again beside Install, and a screen's room says it once it runs many (plugins/PluginsHere.vue).
import { t } from "../../i18n";
import Icon from "../ui/Icon.vue";

</script>

<template>
  <details class="plugin-risk">
    <summary><Icon name="alert-circle-outline" /><b>{{ t("editor.plugins.risk.title") }}</b><Icon name="chevron-right" class="risk-more" /></summary>
    <p>{{ t("editor.plugins.risk.text") }}</p>
  </details>
</template>

<style scoped>
.plugin-risk { font-size: 12.5px; line-height: 1.5; color: var(--ink-2); }
.plugin-risk summary { display: inline-flex; align-items: center; gap: 6px; cursor: pointer; list-style: none; color: var(--muted); border-radius: 6px; }
.plugin-risk summary::-webkit-details-marker { display: none; }
.plugin-risk summary:hover { color: var(--ink-2); }
.plugin-risk b { font-weight: 500; }
.plugin-risk .ui-icon { font-size: 16px; }
.risk-more { transition: transform 0.15s; }
.plugin-risk[open] .risk-more { transform: rotate(90deg); }
.plugin-risk p { margin: 6px 0 0 22px; max-width: 680px; }
@media (prefers-reduced-motion: reduce) { .risk-more { transition: none; } }
</style>
