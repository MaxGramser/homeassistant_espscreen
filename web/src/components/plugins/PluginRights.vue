<script setup lang="ts">
// What a plugin may do, in words a person uses: what it can operate, what it reads, where it connects, and that it may do
// nothing else. The names Home Assistant gives those rights are one tap away, for who wants to check.
import { computed } from "vue";
import { t, te } from "../../i18n";
import { sendsLines, type Plugin } from "../../model/plugins";
import { rights } from "../../model/plugin-store";
import Icon from "../ui/Icon.vue";

const props = defineProps<{ plugin: Plugin }>();
const may = computed(() => rights(props.plugin));
const named = (domain: string) => (te(`editor.domains.${domain}`) ? t(`editor.domains.${domain}`) : domain.replace(/_/g, " ").replace(/\b\w/g, (letter) => letter.toUpperCase()));
const operates = computed(() => [...new Set(may.value.operates.map(named))].join(", "));
const reads = computed(() => props.plugin.permissions.read_entities || []);
const exact = computed(() => [...props.plugin.permissions.home_assistant, ...reads.value]);
</script>

<template>
  <section class="pd-section" id="plugin-rights">
    <h3>{{ t("editor.plugins.may.title") }}</h3>
    <ul class="pd-list">
      <li v-if="operates"><Icon name="gesture-tap" /><span><b>{{ t("editor.plugins.may.operates", { what: operates }) }}</b></span></li>
      <li v-if="may.asks || reads.length"><Icon name="eye-outline" /><span><b>{{ t("editor.plugins.may.asks") }}</b></span></li>
      <li v-if="plugin.permissions.network.length"><Icon name="wifi-strength-4" /><span><b>{{ t("editor.plugins.may.network", { hosts: plugin.permissions.network.join(", ") }) }}</b></span></li>
      <!-- What its fetches send of this Home Assistant (plugin API 0.27): an attribute of an entity the person chooses. -->
      <li v-for="line in sendsLines(plugin)" :key="`sends-${line.host}`" class="plugin-sends"><Icon name="tray-arrow-up" /><span><b>{{ line.what }}</b></span></li>
      <li v-if="!operates"><Icon name="home-outline" /><span><b>{{ t("editor.plugins.may.ha_none") }}</b></span></li>
      <li v-if="!plugin.permissions.network.length"><Icon name="wifi-strength-off-outline" /><span><b>{{ t("editor.plugins.may.network_none") }}</b></span></li>
      <li><Icon name="check" /><span><b>{{ t("editor.plugins.may.nothing_else") }}</b></span></li>
    </ul>
    <details v-if="exact.length" class="may-exact">
      <summary>{{ t("editor.plugins.may.exact") }}<Icon name="chevron-right" /></summary>
      <p><code v-for="name in exact" :key="name">{{ name }}</code></p>
    </details>
    <p v-if="!plugin.tessera" class="pd-warning" id="plugin-warning">{{ t("editor.plugins.warning") }}</p>
  </section>
</template>

<style scoped>
.may-exact summary { display: inline-flex; align-items: center; gap: 2px; cursor: pointer; list-style: none; font-size: 12px; color: var(--muted); }
.may-exact summary::-webkit-details-marker { display: none; }
.may-exact[open] summary .ui-icon { transform: rotate(90deg); }
.may-exact p { display: flex; flex-wrap: wrap; gap: 4px; margin-top: 6px; font-size: 11.5px; }
</style>
