<script setup lang="ts">
// A page's settings (app 0.3.19): its top bar (the title, the Home button and the way to the bar's items), how you get
// to it, on a board with the Dock how it stands there, and on the map where it stands and which tiles lead to it. The
// page itself is on the canvas beside these settings, so they repeat no picture of it: the head names the page by its
// title, and each group is one question.
import { computed, ref } from "vue";
import { t } from "../i18n";
import { connections, titleOf } from "../model/pages";
import Segmented from "./Segmented.vue";
import Icon from "./ui/Icon.vue";
import InspectorHead from "./ui/InspectorHead.vue";
import Section from "./ui/Section.vue";
import SwitchRow from "./ui/SwitchRow.vue";
import HelpTip from "./HelpTip.vue";
import DockField, { type DockMode } from "./DockField.vue";
import PageBarLeft from "./PageBarLeft.vue";
import { useScreenStore } from "../stores/screen";
import { duplicateEditorPage, pageCopyable, movePage, removePage, setHomePage, setPageExcluded, setPageDock } from "../editor/pages";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useEntitiesStore } from "../stores/entities";
import { useUiStore } from "../stores/ui";
import { glyph } from "../model/topbar";
import { allTiles } from "../model/page-tiles";

const scr = useScreenStore();
const doc = useDocumentStore();
const insp = useInspectorStore();
const entities = useEntitiesStore();
const ui = useUiStore();
// The page's id as text on the page: what a copy selects where the clipboard is not offered (plain http).
const idText = ref<HTMLElement | null>(null);

const props = defineProps<{ id: string }>();
const page = computed(() => doc.document?.pages.find((item) => item.id === props.id));
const dockMode = computed<DockMode>(() => (page.value?.navigation.showInDock === false ? "hidden" : page.value?.icon ? "icon" : "picture"));
const index = computed(() => doc.document?.pages.findIndex((item) => item.id === props.id) ?? -1);
const count = computed(() => doc.document?.pages.length || 0);
const home = computed(() => doc.document?.homePageId === props.id);
const point = computed(() => doc.workspacePositions()[props.id] || { x: 0, y: 0 });
const routes = computed(() => doc.document ? connections(doc.document).filter((route) => route.from === props.id || route.to === props.id) : []);
const name = (id: string) => { const page = doc.document?.pages.find((item) => item.id === id); return page ? titleOf(doc.document!, page) : ""; };
const canCopy = computed(() => pageCopyable(page.value ? allTiles(page.value) : undefined));
function editRoute(tileId: string) { const tile = doc.layout?.tiles.find((item) => item.id === tileId); if (tile) insp.openTile(tile); }
// The head: the page by its title, and under it which page of the row it is. A page without a title is its number.
const label = computed(() => t("editor.page.label", { page: index.value + 1 }));
const items = computed(() => page.value?.topbar.trailing.length || 0);
const orders = computed(() => (doc.document?.pages || []).map((_, at) => [at, String(at + 1)] as [number, string]));
const tiles = computed(() => (page.value ? allTiles(page.value).length : 0));
// The Dock, on a board that has it, for a page of the swipe: a detail page is never in it.
const hasDock = computed(() => Boolean(scr.currentScreen?.dock && page.value && !page.value.navigation.excludeFromPagination));
// The pages the Dock shows, in their order: each its own icon, or its picture.
const docked = computed(() => (doc.document?.pages || []).filter((item) => !item.navigation.excludeFromPagination && item.navigation.showInDock !== false)
  .map((item) => ({ id: item.id, glyph: item.icon ? entities.iconNamed(item.icon)?.cp : undefined })));
</script>

<template>
  <template v-if="page">
    <InspectorHead kind="page" :title="name(id) || label" :icon="home ? 'home' : 'view-column-outline'" :crumbs="name(id) ? [{ text: label }] : []" />
    <div class="dr-body page-body">
      <!-- The top bar: what stands at its left, and the way to what stands at its right. -->
      <Section :title="t('editor.topbar.title')" icon="page-layout-header">
        <PageBarLeft :id="id" />
        <button type="button" class="nav-row" id="page-edit-topbar" @click="insp.openBar(-1, index)">
          <span class="tx"><b>{{ t('editor.page.edit_bar') }}</b><small>{{ t('editor.topbar.items', { used: items }, scr.topbarMax) }}</small></span>
          <Icon name="chevron-right" class="nav-row-chevron" />
        </button>
      </Section>

      <Section :title="t('editor.pages.sections.navigation')" icon="gesture-swipe-horizontal">
        <div class="switch-row">
          <span class="sr-text"><span class="sr-label"><b>{{ t('editor.pages.is_home') }}</b><HelpTip :text="t('editor.pages.home_hint')" /></span></span>
          <span v-if="home" class="chip good"><Icon name="check" />{{ t('editor.pages.home_chip') }}</span>
          <button v-else type="button" class="btn quiet mini" :disabled="!scr.pageReady" @click="setHomePage(id)"><Icon name="home-outline" />{{ t('editor.pages.set_home') }}</button>
        </div>
        <SwitchRow class="page-check" :label="t('editor.pages.include_navigation')" :description="t('editor.pages.include_navigation_hint')"
          :model-value="!page.navigation.excludeFromPagination" :disabled="!scr.pageReady" @update:model-value="(on) => setPageExcluded(id, !on)" />
        <div v-if="count > 1" class="f">
          <span class="f-label"><span id="page-order-label">{{ t('editor.pages.order') }}</span><HelpTip :text="t('editor.pages.order_hint')" /></span>
          <Segmented id="page-order" :choices="orders" :value="index" aria-labelledby="page-order-label" @pick="(to) => movePage(index, Number(to))" />
        </div>
        <!-- The page's own id (docs/PAGES.md "A page's id"): what an automation names the page by, since its number is only its place. -->
        <div class="f page-id">
          <span class="f-label"><span>{{ t('editor.pages.automation_id') }}</span><HelpTip :text="t('editor.pages.automation_id_hint')" /></span>
          <div class="page-id-row">
            <code ref="idText" class="page-id-text">{{ id }}</code>
            <button type="button" class="btn quiet mini page-id-copy" @click="ui.copyText(id, idText, 'page_id')"><Icon name="content-copy" />{{ t('editor.pages.copy_id') }}</button>
          </div>
        </div>
      </Section>

      <!-- On a board with the Dock: the Dock in small, this page marked in it, and how the page stands there. An icon
           picked shows in the small Dock at once. -->
      <Section v-if="hasDock" id="page-dock" :title="t('editor.pages.in_dock')" icon="view-dashboard-outline" :hint="t('editor.pages.in_dock_hint')">
        <div class="mini-dock" role="img" :aria-label="t('editor.pages.in_dock')">
          <span v-for="item in docked" :key="item.id" class="dock-chip" :class="{ me: item.id === id }"><span v-if="item.glyph" class="mdi">{{ glyph(item.glyph) }}</span><span v-else class="dock-pic"><i></i><i></i><i></i><i></i></span></span>
          <span v-if="!docked.length" class="dock-empty">{{ t('editor.pages.dock_mode_hidden') }}</span>
        </div>
        <DockField bare :mode="dockMode" :icon="page.icon" :disabled="!scr.pageReady" @change="(value) => setPageDock(id, value.mode, value.icon)" />
      </Section>

      <Section v-if="doc.editorMode === 'advanced'" :title="t('editor.pages.view_map')" icon="sitemap-outline">
        <div class="f">
          <span class="f-label">{{ t('editor.pages.routes') }}</span>
          <button v-for="route in routes" :key="route.tileId" class="route-row" type="button" @click="editRoute(route.tileId)">
            <span class="route-page">{{ name(route.from) }}</span><Icon name="arrow-right" /><span class="route-page">{{ name(route.to) }}</span>
            <Icon name="chevron-right" class="route-end" />
          </button>
          <small v-if="!routes.length" class="help">{{ t('editor.pages.no_routes') }}</small>
        </div>
        <div class="switch-row">
          <span class="sr-text"><b>{{ t('editor.pages.map_position') }}</b></span>
          <span class="map-move" role="group" :aria-label="t('editor.pages.map_position')">
            <button v-for="[dx, dy, key, icon] in ([[-1, 0, 'left', 'chevron-left'], [0, -1, 'up', 'chevron-up'], [0, 1, 'down', 'chevron-down'], [1, 0, 'right', 'chevron-right']] as const)"
              :key="key" class="icon-btn" type="button" :aria-label="t(`editor.pages.${key}`)"
              @click="doc.moveWorkspacePage(id, point.x + dx, point.y + dy)"><Icon :name="icon" /></button>
          </span>
        </div>
        <button type="button" class="btn quiet" @click="doc.focusedPageId = id; doc.selectedPageId = id"><Icon name="pencil-outline" />{{ t('editor.pages.edit_page') }}</button>
      </Section>

      <div class="insp-actions">
        <button v-if="canCopy" class="btn quiet" type="button" @click="duplicateEditorPage(id, false)"><Icon name="content-duplicate" />{{ t('editor.pages.duplicate') }}</button>
        <button class="btn quiet" type="button" @click="duplicateEditorPage(id, true)"><Icon name="file-plus-outline" />{{ t('editor.pages.empty_copy') }}</button>
      </div>
    </div>
    <div class="dr-foot">
      <button class="btn danger" type="button" :disabled="count < 2" @click="removePage(index)"><Icon name="delete-outline" />{{ t('editor.page.remove') }}</button>
      <span class="spacer"></span>
      <small v-if="tiles && count > 1" class="help">{{ t('editor.pages.tiles_go', tiles) }}</small>
    </div>
  </template>
</template>

<style scoped>
.map-move { display: inline-flex; gap: 2px; padding: 2px; border-radius: 9px; background: var(--seg); }
.map-move .icon-btn { width: 28px; height: 28px; }
.route-row { display: flex; align-items: center; gap: 6px; padding: 7px 8px; border-radius: 8px; background: var(--surface-2); text-align: left; font-size: 12.5px; color: var(--ink-2); }
.route-row:hover { background: var(--seg); color: var(--ink); }
.route-row > .ui-icon { color: var(--accent); }
.route-page { padding: 1px 7px; border-radius: 6px; background: var(--surface); border: 1px solid var(--line); color: var(--ink); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; max-width: 40%; }
.route-end { margin-left: auto; color: var(--muted) !important; }
.page-id-row { display: flex; align-items: center; gap: 8px; min-width: 0; }
.page-id-text { flex: 1; min-width: 0; padding: 6px 8px; border-radius: 8px; background: var(--surface-2); color: var(--ink-2); font-size: 12px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; user-select: all; }
</style>
