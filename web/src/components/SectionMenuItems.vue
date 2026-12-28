<script setup lang="ts">
// Everything you do to a section as a whole (docs/PAGES.md "Menus" and "Sections"), on the right mouse button on its
// panel or its band: its settings, naming it, and taking it away with or without its tiles.
import { t } from "../i18n";
import UiMenuItem from "./ui/UiMenuItem.vue";
import UiMenuSeparator from "./ui/UiMenuSeparator.vue";
import { removeSection } from "../editor/sections";
import { computed } from "vue";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { setConsoleLight, setPlace } from "../editor/places";
import UiMenuCheck from "./ui/UiMenuCheck.vue";

const props = defineProps<{ id: string }>();
const insp = useInspectorStore(), doc = useDocumentStore();
const place = computed(() => doc.layout?.sections?.find((b) => b.id === props.id && b.place));
</script>

<template>
  <template v-if="place">
    <UiMenuItem icon="cog-outline" @select="insp.openSection(id)">{{ t("editor.sections.settings") }}</UiMenuItem>
    <UiMenuCheck v-if="place.place === 'console'" :model-value="Boolean(place.light)" @update:model-value="(on: boolean) => setConsoleLight(id, on)">{{ t("editor.places.light") }}</UiMenuCheck>
    <UiMenuSeparator />
    <UiMenuItem class="place-remove" icon="close" @select="setPlace(place.page, place.place!, false)">{{ t(`editor.places.remove_${place.place}`) }}</UiMenuItem>
  </template>
  <template v-else>
  <UiMenuItem icon="cog-outline" @select="insp.openSection(id)">{{ t("editor.sections.settings") }}</UiMenuItem>
  <UiMenuItem class="section-rename" icon="pencil-outline" @select="insp.renameSection(id)">{{ t("editor.naming.rename") }}</UiMenuItem>
  <UiMenuSeparator />
  <UiMenuItem icon="view-grid-outline" @select="removeSection(id)">{{ t("editor.sections.remove") }}</UiMenuItem>
  <UiMenuItem class="section-remove" icon="delete-outline" danger @select="removeSection(id, true)">{{ t("editor.sections.remove_with_tiles") }}</UiMenuItem>
  </template>
</template>
