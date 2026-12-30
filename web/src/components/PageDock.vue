<script setup lang="ts">
// The Dock in a page's settings, on a board that has one and for a page a swipe reaches (a detail page is never in it):
// the Dock in small, and of this page its name, its icon and whether it is there. The name is the page's title, the one
// its top bar shows. `standing`: also whether the Dock always stands at the foot of the screen; the settings of what
// stands there (PagerInspector.vue) ask that themselves (PageFoot.vue).
import { computed } from "vue";
import { t } from "../i18n";
import { revealPage } from "../composables/reveal";
import { usePageTitle } from "../composables/usePageTitle";
import { setPageIcon, showPageInDock } from "../editor/pages";
import { automaticPageIcon, dockName } from "../model/page-icon";
import DockField from "./DockField.vue";
import HelpTip from "./HelpTip.vue";
import MiniDock from "./MiniDock.vue";
import SettingRows from "./SettingRows.vue";
import Section from "./ui/Section.vue";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";
import { useSettingsStore } from "../stores/settings";

const props = defineProps<{ id: string; standing?: boolean }>();
const doc = useDocumentStore();
const insp = useInspectorStore();
const scr = useScreenStore();
const settings = useSettingsStore();
const { page, draft, key } = usePageTitle(() => props.id);
const here = computed(() => Boolean(scr.currentScreen?.dock && page.value && !page.value.navigation.excludeFromPagination));
const automatic = computed(() => automaticPageIcon(page.value!, doc.document?.homePageId === props.id));
// What the Dock says while the page has no title of its own.
const name = computed(() => dockName(doc.document!, page.value!) || t("editor.page.label", { page: doc.document!.pages.indexOf(page.value!) + 1 }));
const stands = computed(() => props.standing && !scr.currentScreen?.virtual && settings.settingsView()?.keys.includes("dock_standing"));
// Another page's settings, of the kind that are open, with that page in sight beside them.
const go = (id: string) => {
  if (insp.inspector?.kind === "pager") insp.openPager(id);
  else insp.openPage(id);
  void revealPage(id);
};
</script>

<template>
  <Section v-if="here && page" id="page-dock" :title="t('editor.pages.in_dock')" icon="view-dashboard-outline" :hint="t('editor.pages.in_dock_hint')">
    <MiniDock :id="id" @page="go" @icon="insp.iconPickerOpen = !insp.iconPickerOpen" />
    <div v-if="page.navigation.showInDock !== false" class="f">
      <span class="f-label"><label for="dock-page-title">{{ t('editor.pages.dock_name') }}</label><HelpTip :text="t('editor.pages.dock_name_hint')" /></span>
      <input id="dock-page-title" :value="draft.value.value" :placeholder="name" maxlength="60"
        @focus="doc.beginFieldEdit(key); draft.focus()" @blur="doc.endFieldEdit(); draft.blur()" @input="draft.input(($event.target as HTMLInputElement).value)" />
    </div>
    <DockField :icon="page.icon" :automatic="automatic" :shown="page.navigation.showInDock !== false" :disabled="!scr.pageReady"
      @icon="(name) => setPageIcon(id, name)" @shown="(on) => showPageInDock(id, on)" />
    <div v-if="stands" class="dock-standing">
      <SettingRows :keys="['dock_standing']" />
      <small class="help">{{ t("editor.pages.dock_standing_hint") }}</small>
    </div>
  </Section>
</template>

<style scoped>
.dock-standing { display: grid; gap: 4px; }
</style>
