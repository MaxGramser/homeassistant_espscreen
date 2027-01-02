<script setup lang="ts">
// What a screen runs, at the top of its Plugins tab: each plugin as an app is on a phone, its icon with its name, and a
// mark on the ones that want something (an update, a build that failed, one that does not run). Under them its updates in
// one card, and how much room is left, in words.
import { computed } from "vue";
import { t } from "../../i18n";
import { text, type Plugin } from "../../model/plugins";
import { glyph } from "../../model/topbar";
import type { Screen } from "../../types";
import { usePluginsStore } from "../../stores/plugins";
import Icon from "../ui/Icon.vue";
import PluginRisk from "./PluginRisk.vue";
import ScreenUpdates from "./ScreenUpdates.vue";

const plugins = usePluginsStore();
const props = defineProps<{ screen: Screen; list: Plugin[]; chosen: string | null }>();
defineEmits<{ open: [plugin: Plugin, row: readonly Plugin[]] }>();

const rows = computed(() => props.list.map((plugin) => ({ plugin, status: plugins.statusOn(plugin, props.screen), off: plugins.isTakingOff(props.screen, plugin.id) })));
const room = computed(() => plugins.roomFor(props.screen));
</script>

<template>
  <section class="here" id="screen-plugins-here">
    <header class="here-head">
      <h3>{{ t("editor.plugins.store.on", { screen: screen.name }) }}</h3>
      <small v-if="list.length">{{ t("editor.plugins.tray.count", { n: list.length }, list.length) }}</small>
      <span class="here-room" :class="room.kind" id="screen-plugin-room">{{ t(`editor.plugins.space.${room.kind}`, { kb: room.kb, n: room.n }) }}</span>
    </header>
    <div v-if="rows.length" class="here-icons" role="list">
      <button v-for="{ plugin, status, off } in rows" :key="plugin.id" type="button" role="listitem" class="here-plugin" :class="[status.kind, { chosen: chosen === plugin.id, off }]"
        :data-plugin="plugin.id" :title="[text(plugin.name), status.label].filter(Boolean).join(': ')" @click="$emit('open', plugin, list)">
        <span class="plugin-icon" :class="{ tessera: plugin.tessera }" aria-hidden="true"><span class="mdi">{{ glyph(plugin.icon) }}</span>
          <i v-if="status.kind === 'building'" class="here-mark"><span class="spin"></span></i>
          <i v-else-if="status.kind === 'update'" class="here-mark"><Icon name="arrow-up" /></i>
          <i v-else-if="status.kind === 'failed' || status.kind === 'missing'" class="here-mark wrong">!</i>
        </span>
        <span class="here-name">{{ text(plugin.name) }}</span>
        <span v-if="status.kind !== 'installed'" class="sr-only">{{ status.label }}</span>
      </button>
    </div>
    <p v-else class="sp-empty">{{ t("editor.plugins.none_installed") }}</p>
    <ScreenUpdates :screen="screen" />
    <PluginRisk id="screen-plugin-risk" />
  </section>
</template>

<style scoped>
.here { display: grid; grid-template-columns: minmax(0, 1fr); gap: 14px; padding: 16px 18px; border: 1px solid var(--line); border-radius: 16px; background: var(--surface); }
.here-head { display: flex; align-items: baseline; flex-wrap: wrap; gap: 2px 8px; }
.here-head h3 { font-size: 15px; font-weight: 600; letter-spacing: -0.01em; color: var(--ink); }
.here-head small { font-size: 12.5px; color: var(--muted); }
.here-room { margin-left: auto; font-size: 12.5px; color: var(--muted); }
.here-room.tight, .here-room.many { color: var(--warn); font-weight: 500; }
.here-icons { display: grid; grid-template-columns: repeat(auto-fill, minmax(92px, 1fr)); gap: 8px 4px; margin: 0 -6px; }
.here-plugin { display: grid; justify-items: center; align-content: start; gap: 7px; min-width: 0; padding: 8px 4px; border-radius: 12px; transition: background 0.12s; }
.here-plugin:hover { background: var(--surface-2); }
.here-plugin.chosen { background: var(--accent-soft); }
.here-plugin .plugin-icon { position: relative; width: 48px; height: 48px; border-radius: 14px; font-size: 26px; }
.here-plugin.off .plugin-icon { opacity: 0.45; }
.here-name { width: 100%; font-size: 12px; line-height: 1.3; text-align: center; color: var(--ink-2); display: -webkit-box; -webkit-line-clamp: 2; -webkit-box-orient: vertical; overflow: hidden; hyphens: auto; overflow-wrap: break-word; }
.here-mark { position: absolute; top: -5px; right: -5px; display: grid; place-items: center; min-width: 20px; height: 20px; border-radius: 999px; background: var(--accent); color: var(--surface); box-shadow: 0 0 0 2px var(--surface); font-size: 12px; font-style: normal; font-weight: 700; }
.here-mark .ui-icon { font-size: 14px; }
.here-mark.wrong { background: var(--danger); }
.here-plugin.building .here-mark { background: var(--surface); }
.here :deep(.sp-updates) { background: var(--surface-2); border: 0; }
</style>
