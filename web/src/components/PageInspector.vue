<script setup lang="ts">
// A page's settings (app 0.3.19): its top bar (the title, the Home button and the way to the bar's items), how you get
// to it, on a board with the Dock how it stands there, and on the map where it stands and which tiles lead to it. The
// page itself is on the canvas beside these settings, so they repeat no picture of it: the head names the page by its
// title, and each group is one question.
import { computed, ref } from "vue";
import { t } from "../i18n";
import { connections, titleOf } from "../model/pages";
import { usePageFoot } from "../composables/usePageFoot";
import Icon from "./ui/Icon.vue";
import InspectorHead from "./ui/InspectorHead.vue";
import Section from "./ui/Section.vue";
import SwitchRow from "./ui/SwitchRow.vue";
import HelpTip from "./HelpTip.vue";
import PageDock from "./PageDock.vue";
import PagePlace from "./PagePlace.vue";
import PageBarLeft from "./PageBarLeft.vue";
import { useScreenStore } from "../stores/screen";
import { duplicateEditorPage, pageCopyable, removePage, setHomePage } from "../editor/pages";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useLockStore } from "../stores/lock";
import { useUiStore } from "../stores/ui";
import { allTiles } from "../model/page-tiles";

const scr = useScreenStore();
const doc = useDocumentStore();
const insp = useInspectorStore();
const ui = useUiStore();
const lock = useLockStore();
const foot = usePageFoot();
// The page's id as text on the page: what a copy selects where the clipboard is not offered (plain http).
const idText = ref<HTMLElement | null>(null);

const props = defineProps<{ id: string }>();
const page = computed(() => doc.document?.pages.find((item) => item.id === props.id));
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
const tiles = computed(() => (page.value ? allTiles(page.value).length : 0));
</script>

<template>
  <template v-if="page">
    <InspectorHead kind="page" :title="name(id) || label" :icon="home ? 'home' : 'view-column-outline'" :crumbs="name(id) ? [{ text: label }] : []" />
    <div class="dr-body page-body">
      <!-- The top bar: what stands at its left, and the way to what stands at its right. -->
      <Section :title="t('editor.topbar.title')">
        <PageBarLeft :id="id" />
        <button type="button" class="nav-row" id="page-edit-topbar" @click="insp.openBar(-1, index)">
          <span class="tx"><b>{{ t('editor.page.edit_bar') }}</b><small>{{ t('editor.topbar.items', { used: items }, scr.topbarMax) }}</small></span>
          <Icon name="chevron-right" class="nav-row-chevron" />
        </button>
      </Section>

      <Section :title="t('editor.pages.sections.navigation')">
        <div class="switch-row">
          <span class="sr-text"><span class="sr-label"><b>{{ t('editor.pages.is_home') }}</b><HelpTip :text="t('editor.pages.home_hint')" /></span></span>
          <span v-if="home" class="chip good"><Icon name="check" />{{ t('editor.pages.home_chip') }}</span>
          <button v-else type="button" class="btn quiet mini" :disabled="!scr.pageReady" @click="setHomePage(id)"><Icon name="home-outline" />{{ t('editor.pages.set_home') }}</button>
        </div>
        <PagePlace :id="id" />
        <!-- What stands at the bottom is the screen's, for every page: said here, and set where it is. -->
        <button v-if="foot.offered.value" type="button" class="nav-row" id="page-edit-foot" @click="insp.openPager(id)">
          <span class="tx"><b>{{ t('editor.pages.foot.label') }}</b><small>{{ foot.name(foot.foot.value) }}</small></span>
          <Icon name="chevron-right" class="nav-row-chevron" />
        </button>
      </Section>

      <!-- The screen's code asked by this page alone (docs/LOCK.md): at once and without saving, as the screen's settings are. -->
      <Section v-if="lock.ready" :title="t('editor.pages.lock.title')" id="page-lock">
        <SwitchRow v-if="lock.code" :label="t('editor.pages.lock.locked')" :description="t('editor.pages.lock.hint')"
          :model-value="lock.locked(id)" @update:model-value="(on: boolean) => lock.setPage(id, on)" />
        <button type="button" class="nav-row" id="page-lock-code" @click="ui.openScreenSettings('lock')">
          <span class="tx"><b>{{ t(lock.code ? "editor.screen_settings.lock.code" : "editor.pages.lock.page") }}</b><small>{{ t(lock.code ? "editor.screen_settings.lock.set" : "editor.pages.lock.first") }}</small></span>
          <Icon name="chevron-right" class="nav-row-chevron" />
        </button>
      </Section>

      <PageDock :id="id" titled />

      <Section v-if="doc.editorMode === 'advanced'" :title="t('editor.pages.view_map')">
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

      <!-- The page's own id (docs/PAGES.md "A page's id"): what an automation names the page by, since its number is only its
           place. Few need it, so it stands after what is set here. -->
      <Section :title="t('editor.pages.automation_id')" :hint="t('editor.pages.automation_id_hint')">
        <div class="page-id">
          <code ref="idText" class="page-id-text">{{ id }}</code>
          <button type="button" class="btn quiet mini page-id-copy" @click="ui.copyText(id, idText, 'page_id')"><Icon name="content-copy" />{{ t('editor.pages.copy_id') }}</button>
        </div>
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
.page-id { display: flex; align-items: center; gap: 8px; min-width: 0; }
.page-id-text { flex: 1; min-width: 0; padding: 6px 8px; border-radius: 8px; background: var(--surface-2); color: var(--ink-2); font-size: 12px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; user-select: all; }
</style>
