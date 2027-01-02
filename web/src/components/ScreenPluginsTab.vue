<script setup lang="ts">
// A screen's Plugins tab, beside Layout and Screen settings: the store of the Plugins page (PluginIndex.vue: search,
// shelves, tabs, filter, order) for this screen alone, with what the screen runs at its top (plugins/PluginsHere.vue).
import { computed, ref, watch } from "vue";
import { t } from "../i18n";
import type { Plugin } from "../model/plugins";
import PluginIndex from "./PluginIndex.vue";
import PluginLink from "./PluginLink.vue";
import PluginTray from "./PluginTray.vue";
import PluginWindow from "./plugins/PluginWindow.vue";
import BuildLog from "./BuildLog.vue";
import PluginFailures from "./plugins/PluginFailures.vue";
import PluginsHere from "./plugins/PluginsHere.vue";
import BuildHistory from "./BuildHistory.vue";
import Icon from "./ui/Icon.vue";
import { useUiStore } from "../stores/ui";
import { usePluginsStore } from "../stores/plugins";
import { useScreenStore } from "../stores/screen";

const ui = useUiStore();
const plugins = usePluginsStore();
const scr = useScreenStore();

plugins.loadPlugins();
const screen = computed(() => scr.currentScreen!);
const here = computed(() => [...plugins.index.filter((p) => plugins.installedOn(screen.value, p.id) || plugins.buildingOn(screen.value, p.id)), ...plugins.testsOn(screen.value)]);
const others = computed(() => plugins.index.filter((p) => !here.value.includes(p)));

const panel = ref<"plugin" | "link" | null>(null);
const openId = ref<string | null>(null);
const open = computed(() => [...plugins.index, ...plugins.testsOn(screen.value)].find((p) => p.id === openId.value) || null);
// The tray folds to its head while details are open, and opens again when they close.
// `row`: the plugins it was opened from between, which the window walks through.
const row = ref<readonly Plugin[]>([]);
function show(plugin: Plugin, from: readonly Plugin[] = []) { openId.value = plugin.id; panel.value = "plugin"; row.value = from; plugins.tray.open = false; }
function close() { panel.value = null; openId.value = null; plugins.tray.open = true; }
// Screen settings sends a person to a plugin's settings: open its details once the tab shows.
watch(() => plugins.focus, (id) => {
  const plugin = id ? [...plugins.index, ...plugins.testsOn(screen.value)].find((p) => p.id === id) : null;
  if (plugin) show(plugin);
  if (id) plugins.focus = null;
}, { immediate: true });
</script>

<template>
  <div class="screen-plugins" id="screen-plugins" :class="{ 'with-detail': panel === 'link' }">
    <div class="sp-list">
      <!-- What did not build on this screen, first: why, the build's log to download, and the way to try again. -->
      <PluginFailures :screen="screen" @open="(plugin: Plugin) => show(plugin)" />

      <!-- This screen's build, whoever asked for it, with its log; a failed one stays until the next build. -->
      <BuildLog :screen="screen" />

      <!-- The store for this screen: the search on top, then what the screen runs, then everything else there is. -->
      <section id="screen-plugin-add">
        <PluginIndex :list="others" :searched="here" :screen="screen" :chosen="openId" @open="show">
          <PluginsHere :screen="screen" :list="here" :chosen="openId" @open="show" />
        </PluginIndex>
      </section>

      <div class="sp-actions">
        <button type="button" class="btn quiet" id="screen-plugin-link" :aria-pressed="panel === 'link'" @click="panel = 'link'; openId = null"><Icon name="link-variant" />{{ t("editor.plugins.add_link") }}</button>
        <button type="button" class="btn link" id="screen-plugin-all" @click="ui.go('#plugins')">{{ t("editor.plugins.tab.all") }}<Icon name="arrow-right" /></button>
      </div>

      <!-- What happened to this screen's builds, each with its log. -->
      <BuildHistory :screen="screen" />

      <PluginTray @open="(plugin) => show(plugin)" />
    </div>

    <Transition name="drawer">
      <aside v-if="panel === 'link'" class="plugin-detail" id="plugin-link-panel" @click.stop>
        <div class="plugin-detail-inner">
          <PluginLink :screen="screen" @close="close" @found="(plugin: Plugin) => show(plugin)" />
        </div>
      </aside>
    </Transition>
    <PluginWindow v-if="panel === 'plugin' && open" :plugin="open" :screen="screen" :row="row" @open="(plugin: Plugin) => show(plugin, row)" @close="close" />
  </div>
</template>
