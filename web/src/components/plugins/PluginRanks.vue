<script setup lang="ts">
// The most used plugins as a numbered list: what runs in most homes, with the stars people gave it.
import { editorNumber, t } from "../../i18n";
import { text, type Plugin } from "../../model/plugins";
import { glyph } from "../../model/topbar";
import type { Status } from "../../stores/plugins";
import PluginAdd from "./PluginAdd.vue";
import Icon from "../ui/Icon.vue";

defineProps<{ list: { plugin: Plugin; status: Status; staged: boolean | null }[]; chosen: string | null }>();
defineEmits<{ open: [plugin: Plugin]; add: [plugin: Plugin] }>();
</script>

<template>
  <section class="store-shelf" id="plugin-ranks">
    <header class="shelf-head"><h3>{{ t("editor.plugins.store.used") }}</h3></header>
    <ol class="ranks">
      <li v-for="({ plugin, status, staged }, i) in list" :key="plugin.id" tabindex="0" :class="{ chosen: chosen === plugin.id }" :data-rank="plugin.id"
        @click="$emit('open', plugin)" @keydown.enter.self="$emit('open', plugin)">
        <b class="rank-n">{{ i + 1 }}</b>
        <span class="plugin-icon" :class="{ tessera: plugin.tessera }" aria-hidden="true"><span class="mdi">{{ glyph(plugin.icon) }}</span></span>
        <span class="plugin-words">
          <b>{{ text(plugin.name) }}</b>
          <small><template v-if="plugin.rating != null"><Icon name="star" class="star" />{{ editorNumber(plugin.rating.toFixed(1)) }} · </template>{{ t("editor.plugins.store.homes", { n: plugin.homes || 0 }, plugin.homes || 0) }}</small>
        </span>
        <PluginAdd v-if="staged != null" :staged="staged" :name="text(plugin.name)" @add="$emit('add', plugin)" />
        <span v-else-if="status.kind === 'installed' || status.kind === 'update'" class="plugin-state" :class="status.kind" :title="status.label"><Icon :name="status.kind === 'update' ? 'update' : 'check'" /></span>
      </li>
    </ol>
  </section>
</template>

<style scoped>
.ranks { list-style: none; margin: 0; padding: 0; display: grid; grid-template-columns: repeat(auto-fill, minmax(min(330px, 100%), 1fr)); gap: 2px 20px; }
.ranks li { display: grid; grid-template-columns: 20px auto minmax(0, 1fr) auto; align-items: center; gap: 12px; padding: 9px 10px; border-radius: 12px; cursor: pointer; transition: background 0.12s; }
.ranks li:hover { background: color-mix(in srgb, var(--ink) 4%, transparent); }
.ranks li.chosen { background: var(--accent-soft); }
.rank-n { text-align: right; font-size: 15px; font-weight: 600; color: var(--muted); font-variant-numeric: tabular-nums; }
.ranks small { display: flex; align-items: center; gap: 3px; white-space: nowrap; overflow: hidden; }
.ranks .star { color: var(--star); font-size: 13px; }
</style>
