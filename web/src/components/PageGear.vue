<script setup lang="ts">
// The gear on a page's top right corner (docs/PAGES.md "The console and the widget column"): what this page is made of.
// The console and the widget column, on or off, where the glass has room for them; and the ways to the settings of the top
// bar, of going from page to page (with the Dock, on a board that has one), and of the page itself.
import { computed } from "vue";
import { t } from "../i18n";
import { placeOffered, placeOn, setConsoleLight, setPlace } from "../editor/places";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";
import Icon from "./ui/Icon.vue";
import UiMenu from "./ui/UiMenu.vue";
import UiMenuCheck from "./ui/UiMenuCheck.vue";
import UiMenuItem from "./ui/UiMenuItem.vue";
import UiMenuSeparator from "./ui/UiMenuSeparator.vue";

const props = defineProps<{ id: string; page: number }>();
const doc = useDocumentStore();
const insp = useInspectorStore();
const scr = useScreenStore();
const open = defineModel<boolean>("open", { default: false });
const console_ = computed(() => placeOn(props.page, "console"));
const column = computed(() => placeOn(props.page, "widgets"));
const offers = computed(() => ({ console: placeOffered("console") || Boolean(console_.value), widgets: placeOffered("widgets") || Boolean(column.value) }));
</script>

<template>
  <UiMenu v-model:open="open" width="250px">
    <template #trigger>
      <button type="button" class="page-gear" :class="{ open }" :title="t('editor.places.gear')" :aria-label="t('editor.places.gear_aria', { page: page + 1 })"
        @click.stop @pointerdown="doc.selectedPageId = id"><Icon name="cog-outline" /></button>
    </template>
    <template v-if="offers.console || offers.widgets">
      <UiMenuCheck v-if="offers.console" class="gear-console" icon="gauge" :model-value="Boolean(console_)" @update:model-value="(on: boolean) => setPlace(page, 'console', on)">{{ t("editor.places.console") }}</UiMenuCheck>
      <UiMenuCheck v-if="offers.widgets" class="gear-widgets" icon="dock-left" :model-value="Boolean(column)" @update:model-value="(on: boolean) => setPlace(page, 'widgets', on)">{{ t("editor.places.widgets") }}</UiMenuCheck>
      <UiMenuCheck v-if="console_" class="gear-light" icon="white-balance-sunny" :model-value="Boolean(console_.light)" @update:model-value="(on: boolean) => setConsoleLight(console_!.id, on)">{{ t("editor.places.light") }}</UiMenuCheck>
      <UiMenuSeparator />
    </template>
    <UiMenuItem class="gear-bar" icon="page-layout-header" @select="insp.openBar(0, page)">{{ t("editor.places.bar_settings") }}</UiMenuItem>
    <UiMenuItem class="gear-pager" icon="gesture-swipe-horizontal" @select="insp.openPager(id)">{{ t(scr.currentScreen?.dock ? "editor.places.pager_settings" : "editor.inspector.kind.pager") }}</UiMenuItem>
    <UiMenuItem class="gear-page" icon="cog-outline" @select="insp.openPage(id)">{{ t("editor.places.page_settings") }}</UiMenuItem>
  </UiMenu>
</template>

<style scoped>
/* Half over the glass's corner, a button of its own beside what the page shows, as large at every scale of the page. */
.page-gear { position: absolute; z-index: 5; right: -21px; top: -19px; width: 34px; height: 34px; border-radius: 50%; display: grid; place-items: center; font-size: 19px;
  background: var(--surface); color: var(--ink-2); border: 1px solid var(--line-strong); box-shadow: 0 1px 4px rgba(20, 24, 40, 0.2); transition: color 0.12s, scale 0.12s; }
.page-gear:hover, .page-gear.open { color: var(--ink); scale: 1.06; }
.page-gear:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
@media (pointer: coarse) { .page-gear { width: 40px; height: 40px; right: -14px; } }
@media (prefers-reduced-motion: reduce) { .page-gear { transition: none; } }
</style>
