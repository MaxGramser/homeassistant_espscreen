<script setup lang="ts">
// How a page stands in the Dock, on a board that has one and for a page of the swipe (a detail page is never in it): the
// Dock in small with this page marked in it, and the page's choice. An icon picked shows in the small Dock at once. In
// the page's settings and in those of the page bar.
import { computed } from "vue";
import { t } from "../i18n";
import { setPageDock } from "../editor/pages";
import { glyph } from "../model/topbar";
import DockField, { type DockMode } from "./DockField.vue";
import Section from "./ui/Section.vue";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useScreenStore } from "../stores/screen";

const props = defineProps<{ id: string }>();
const doc = useDocumentStore();
const scr = useScreenStore();
const entities = useEntitiesStore();
const page = computed(() => doc.document?.pages.find((item) => item.id === props.id));
const hasDock = computed(() => Boolean(scr.currentScreen?.dock && page.value && !page.value.navigation.excludeFromPagination));
const mode = computed<DockMode>(() => (page.value?.navigation.showInDock === false ? "hidden" : page.value?.icon ? "icon" : "picture"));
// The pages the Dock shows, in their order: each its own icon, or its picture.
const docked = computed(() => (doc.document?.pages || []).filter((item) => !item.navigation.excludeFromPagination && item.navigation.showInDock !== false)
  .map((item) => ({ id: item.id, glyph: item.icon ? entities.iconNamed(item.icon)?.cp : undefined })));
</script>

<template>
  <Section v-if="page && hasDock" id="page-dock" :title="t('editor.pages.in_dock')" icon="view-dashboard-outline" :hint="t('editor.pages.in_dock_hint')">
    <div class="mini-dock" role="img" :aria-label="t('editor.pages.in_dock')">
      <span v-for="item in docked" :key="item.id" class="dock-chip" :class="{ me: item.id === id }"><span v-if="item.glyph" class="mdi">{{ glyph(item.glyph) }}</span><span v-else class="dock-pic"><i></i><i></i><i></i><i></i></span></span>
      <span v-if="!docked.length" class="dock-empty">{{ t('editor.pages.dock_mode_hidden') }}</span>
    </div>
    <DockField bare :mode="mode" :icon="page.icon" :disabled="!scr.pageReady" @change="(value) => setPageDock(id, value.mode, value.icon)" />
  </Section>
</template>
