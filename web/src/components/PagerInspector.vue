<script setup lang="ts">
// How you go from page to page, opened by a click on the page bar or the Dock on the canvas (docs/PAGES.md "The page
// bar"). First what is the screen's for every page (what stands at the bottom, swiping, going round): its own settings,
// which apply at once, as on the Settings tab, and the line under them says so. Then what is this page's (its place in
// the row, how it stands in the Dock), which is part of the draft.
import { computed } from "vue";
import { t } from "../i18n";
import { pageReachWarning, pageTitleShown } from "../editor/pages";
import { SCREEN_PART_ROWS } from "../model/settings-parts";
import PageDock from "./PageDock.vue";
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
const keys = SCREEN_PART_ROWS.navigation!.find((block) => block.block === "pages")!.keys;
const shown = computed(() => !scr.currentScreen?.virtual && keys.some((key) => view.value?.keys.includes(key)));
const offline = computed(() => view.value?.owner === "screen" && !scr.currentScreen?.online);
const reach = computed(() => pageReachWarning());
function allNavigation() { insp.closeInspector(); ui.tab = "settings"; ui.openScreenSettings("navigation"); }
</script>

<template>
  <template v-if="index >= 0">
    <InspectorHead kind="pager" :title="title" icon="gesture-swipe-horizontal" :crumbs="[{ text: title === label ? t('editor.pages.page_settings') : label, open: () => insp.openPage(id) }]" />
    <div class="dr-body page-body">
      <Section v-if="shown" id="pager-screen" :title="t('editor.pages.every_page')">
        <SettingRows :keys="keys" />
        <button type="button" class="nav-row" id="pager-all" @click="allNavigation">
          <span class="tx"><b>{{ t("editor.screen_settings.parts.navigation.title") }}</b><small>{{ t("editor.screen_view.tabs.settings") }}</small></span>
          <Icon name="chevron-right" class="nav-row-chevron" />
        </button>
        <template #foot>
          <small v-if="reach" class="help warn">{{ reach }}</small>
          <small class="help">{{ t(offline ? "editor.screen_settings.status.offline" : "editor.screen_settings.status.screen") }}</small>
        </template>
      </Section>
      <Section :title="label"><PagePlace :id="id" /></Section>
      <PageDock :id="id" />
    </div>
  </template>
</template>
