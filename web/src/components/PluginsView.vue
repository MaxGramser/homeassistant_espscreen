<script setup lang="ts">
// Plugins (design for the plugins proposal): every plugin there is, and on which of your screens it is. A plugin lives
// in a screen's firmware, so this page does not install anything for "the app": its details tick the screens it goes
// on, greyed out where it does not fit. A screen's own Plugins tab does the same for that one screen. The list is the
// add-on's: the plugin index, and the plugins someone is making in a folder of Home Assistant's config (a test).
import { computed, ref, watch } from "vue";
import { t } from "../i18n";
import { boardTitle } from "../model/boards";
import type { CommunityBoard } from "../model/community-boards";
import type { Plugin } from "../model/plugins";
// The folder as Home Assistant shows it (config/...), not as the app's container mounts it (/homeassistant/...).
const folderShown = (path: string) => path.replace(/^\/(homeassistant|config)\//, "config/");
import BoardDetail from "./BoardDetail.vue";
import BoardsPage from "./BoardsPage.vue";
import BuildLog from "./BuildLog.vue";
import PluginIndex from "./PluginIndex.vue";
import PluginLink from "./PluginLink.vue";
import PluginMaker from "./PluginMaker.vue";
import PluginTray from "./PluginTray.vue";
import PluginWindow from "./plugins/PluginWindow.vue";
import StoreWindow from "./plugins/StoreWindow.vue";
import PluginRisk from "./plugins/PluginRisk.vue";
import Icon from "./ui/Icon.vue";
import UiSegmented from "./ui/UiSegmented.vue";
import { useUiStore } from "../stores/ui";
import { useBuildsStore } from "../stores/builds";
import { useCommunityStore } from "../stores/community";
import { usePluginsStore } from "../stores/plugins";

const ui = useUiStore();
const builds = useBuildsStore();
const plugins = usePluginsStore();
const community = useCommunityStore();

plugins.loadPlugins();
const everything = computed(() => [...plugins.index, ...plugins.allTests()]);
const panel = ref<"plugin" | "link" | null>(null);
const openId = ref<string | null>(null);
const open = computed(() => everything.value.find((plugin) => plugin.id === openId.value) || null);
// The tray folds to its head while details are open, and opens again when they close.
// `row`: the plugins it was opened from between, which the window walks through.
const row = ref<readonly Plugin[]>([]);
function show(plugin: Plugin, from: readonly Plugin[] = []) { openId.value = plugin.id; panel.value = "plugin"; row.value = from; plugins.tray.open = false; }
function close() { panel.value = null; openId.value = null; plugins.tray.open = true; }
// A plugin that left the list while its details were open (Remove, a test folder that went) closes them: the details are
// gone before their own close could reach this page, which left an empty column.
watch(open, (plugin) => { if (panel.value === "plugin" && !plugin) close(); });
// ⌘K sends a person to a plugin: its details open once the page has it (the screen's Plugins tab does the same).
watch(() => [plugins.focus, everything.value.length] as const, ([id]) => {
  const plugin = id ? everything.value.find((p) => p.id === id) : null;
  if (plugin) { show(plugin); plugins.focus = null; }
}, { immediate: true });
// The boards other people keep up stand beside the plugins (BoardsPage.vue); one opened there has the
// same window as a plugin.
const shelves = computed(() => [{ value: "plugins", label: t("editor.plugins.title"), icon: "puzzle-outline" as const }, { value: "boards", label: t("editor.boards.shelf"), icon: "tablet-dashboard" as const }]);
const onBoards = computed(() => ui.pluginsShelf === "boards");
const boardId = ref<string | null>(null);
const boardRow = ref<readonly CommunityBoard[]>([]);
const board = computed(() => (onBoards.value ? community.boards.find((one) => one.id === boardId.value) || null : null));
watch(onBoards, () => { boardId.value = null; close(); });
const pluginBuilds = computed(() => builds.buildingScreens.filter((screen) => builds.buildOf(screen)?.by === "plugins"));
</script>

<template>
  <div class="setup plugins" id="plugins" :class="{ 'with-detail': panel === 'link' }">
    <header class="setup-head">
      <span class="setup-brand">{{ t("editor.plugins.title") }}</span>
      <span class="setup-steps-spacer"></span>
      <div class="plugins-head-actions">
        <button v-if="onBoards" type="button" class="btn quiet" id="boards-add" @click="community.addOne()"><Icon name="link-variant" />{{ t("editor.installer.own.title") }}</button>
        <button v-else type="button" class="btn quiet" id="plugin-add-link" :aria-pressed="panel === 'link'" @click="panel = 'link'; openId = null"><Icon name="link-variant" />{{ t("editor.plugins.add_link") }}</button>
        <button type="button" class="icon-btn" id="close-plugins" :aria-label="t('editor.common.close')" :title="t('editor.common.close')" @click="ui.go('')"><Icon name="close" /></button>
      </div>
    </header>

    <div class="plugins-frame">
      <section class="plugins-list">
        <h1>{{ t(onBoards ? "editor.boards.shelf" : "editor.plugins.title") }}</h1>
        <UiSegmented class="plugins-shelf" id="plugins-shelf" :label="t('editor.plugins.title')" :segments="shelves" :model-value="ui.pluginsShelf" @update:model-value="(shelf: string) => ui.openShelf(shelf as 'plugins' | 'boards')" />
        <BoardsPage v-if="onBoards" :chosen="boardId" @open="(id: string, row: readonly CommunityBoard[]) => { boardId = id; boardRow = row; }" />
        <template v-else>
        <p class="setup-lead">{{ t("editor.plugins.intro") }}</p>
        <!-- The screens building their plugins now, each with its progress and log (the builds store, stores/builds.ts). -->
        <div v-if="pluginBuilds.length" class="plugin-builds" id="plugin-builds">
          <BuildLog v-for="screen in pluginBuilds" :key="screen.id" :screen="screen" name />
        </div>
        <PluginIndex :list="everything" :chosen="openId" @open="show" />
        <PluginRisk id="plugin-risk" />
        <PluginMaker :folder="plugins.folders.path ? folderShown(plugins.folders.path) : ''" @link="panel = 'link'; openId = null" />
        <p v-for="(why, folder) in plugins.folders.errors" :key="folder" class="pd-misfit plugins-folder-error"><Icon name="information-outline" />{{ t("editor.plugins.folder_error", { folder, why }) }}</p>
        <PluginTray @open="(plugin) => show(plugin)" />
        </template>
      </section>

      <Transition name="drawer">
        <aside v-if="panel === 'link'" class="plugin-detail" id="plugin-link-panel" @click.stop>
          <div class="plugin-detail-inner">
            <PluginLink @close="close" @found="(plugin: Plugin) => show(plugin)" />
          </div>
        </aside>
      </Transition>
      <PluginWindow v-if="panel === 'plugin' && open" :plugin="open" :row="row" @open="(plugin: Plugin) => show(plugin, row)" @close="close" />
      <StoreWindow v-if="board" kind="board" :item="board" :row="boardRow" :name="(one) => boardTitle({ name: one.name, inch: one.glass.inch })" @open="(one) => (boardId = one.id)" @close="boardId = null">
        <BoardDetail :board="board" />
      </StoreWindow>
    </div>
  </div>
</template>

<style scoped>
.plugins-shelf { justify-self: start; }
.plugins-shelf :deep(button) { padding-inline: 16px; }
</style>
