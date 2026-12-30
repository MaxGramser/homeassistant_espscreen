<script setup lang="ts">
// The page bar under a page, clicked on the canvas (docs/PAGES.md "The page bar"): how you go from page to page. First what is
// this page's (its place in the row, how it stands in the Dock), then what is the screen's for every page (what stands
// there, swiping, going round). The first is part of the draft, the second are the screen's own settings, which apply
// at once, as on the Settings tab, and the line under them says so.
import { computed } from "vue";
import { t } from "../i18n";
import { pageReachWarning, pageTitleShown } from "../editor/pages";
import PageDock from "./PageDock.vue";
import PageFoot from "./PageFoot.vue";
import PagePlace from "./PagePlace.vue";
import SettingRows from "./SettingRows.vue";
import Icon from "./ui/Icon.vue";
import InspectorHead from "./ui/InspectorHead.vue";
import Section from "./ui/Section.vue";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";
import { useSettingsStore } from "../stores/settings";
import { useUiStore } from "../stores/ui";

const props = defineProps<{ id: string }>();
const doc = useDocumentStore();
const insp = useInspectorStore();
const scr = useScreenStore();
const settings = useSettingsStore();
const ui = useUiStore();
const index = computed(() => doc.document?.pages.findIndex((item) => item.id === props.id) ?? -1);
const label = computed(() => t("editor.page.label", { page: index.value + 1 }));
const title = computed(() => pageTitleShown(index.value) || label.value);
const view = computed(() => settings.settingsView());
// A screen whose Dock can always stand there chooses between that and the page buttons.
const chooses = computed(() => ["page_buttons", "dock_standing"].every((key) => view.value?.keys.includes(key)));
const keys = computed(() => [...(chooses.value ? [] : ["page_buttons"]), "swipe_pages", "loop_pages"]);
const shown = computed(() => !scr.currentScreen?.virtual && keys.value.some((key) => view.value?.keys.includes(key)));
const offline = computed(() => view.value?.owner === "screen" && !scr.currentScreen?.online);
const reach = computed(() => pageReachWarning());
function allNavigation() { insp.closeInspector(); ui.tab = "settings"; ui.openScreenSettings("navigation"); }
</script>

<template>
  <template v-if="index >= 0">
    <InspectorHead kind="pager" :title="title" icon="gesture-swipe-horizontal" :crumbs="[{ text: title === label ? t('editor.pages.page_settings') : label, open: () => insp.openPage(id) }]" />
    <div class="dr-body page-body">
      <Section :title="label" icon="view-column-outline"><PagePlace :id="id" /></Section>
      <PageDock :id="id" />
      <Section v-if="shown" id="pager-screen" :title="t('editor.pages.every_page')" icon="gesture-swipe-horizontal">
        <PageFoot v-if="chooses" />
        <div class="pager-rows"><SettingRows :keys="keys" /></div>
        <small v-if="reach" class="help warn">{{ reach }}</small>
        <small class="help">{{ t(offline ? "editor.screen_settings.status.offline" : "editor.screen_settings.status.screen") }}</small>
        <button type="button" class="nav-row" id="pager-all" @click="allNavigation">
          <span class="tx"><b>{{ t("editor.screen_settings.parts.navigation.title") }}</b><small>{{ t("editor.screen_view.tabs.settings") }}</small></span>
          <Icon name="chevron-right" class="nav-row-chevron" />
        </button>
      </Section>
    </div>
  </template>
</template>

<style scoped>
.pager-rows > :deep(.srow:first-child) { border-top: 0; }
</style>
