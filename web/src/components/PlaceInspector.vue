<script setup lang="ts">
// The drawer of a page's console or widget column (docs/PAGES.md "The console and the widget column"): what goes in it and
// how full it is, the console's ground, and taking it away. The library beside it shows what it takes (Library.vue).
import { computed } from "vue";
import { t } from "../i18n";
import { placeRules, setConsoleLight, setPlace } from "../editor/places";
import { tilesOfPlace } from "../model/places";
import { dimensions, sizeOf } from "../model/layout";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import Icon from "./ui/Icon.vue";
import InspectorHead from "./ui/InspectorHead.vue";
import Section from "./ui/Section.vue";
import UiSegmented from "./ui/UiSegmented.vue";

const props = defineProps<{ id: string }>();
const doc = useDocumentStore(), insp = useInspectorStore(), scr = useScreenStore(), ui = useUiStore(), entities = useEntitiesStore();
const block = computed(() => doc.layout?.sections?.find((b) => b.id === props.id && b.place));
const grid = computed(() => (doc.documentGrid ? doc.screenGridOf(doc.documentGrid) : null));
const tiles = computed(() => (block.value && grid.value && doc.layout ? tilesOfPlace(doc.layout, block.value, grid.value) : []));
const most = computed(() => (block.value && grid.value ? block.value.place === "console" ? placeRules(grid.value).room.slots(block.value.columns) : block.value.rows : 0));
const used = computed(() => (block.value?.place === "console" ? tiles.value.length : tiles.value.reduce((n, tile) => n + dimensions(sizeOf(tile), grid.value!).rows, 0)));
const needsUpdate = computed(() => Boolean(scr.currentScreen?.online) && scr.currentScreen?.places_drawn === false);
const grounds = computed(() => [{ value: "dark", label: t("editor.places.ground_dark") }, { value: "light", label: t("editor.places.ground_light") }]);
const nameOf = (tile: (typeof tiles.value)[number]) => tile.name || entities.entityName(tile.entity);
function add() { ui.place = block.value!.place!; if (ui.phone) { insp.closeInspector(); ui.addSheet = true; } else { ui.libraryOpen = true; document.querySelector<HTMLInputElement>("#search")?.focus(); } }
</script>

<template>
  <template v-if="block">
    <InspectorHead :title="t(`editor.places.${block.place}`)" icon="view-grid-outline"
      :crumbs="[{ text: t('editor.page.label', { page: block.page + 1 }), open: () => insp.openPage(doc.document!.pages[block!.page].id) }, { text: t(`editor.places.${block.place}`) }]" />
    <div class="dr-body section-body">
      <p v-if="needsUpdate" class="notice warn section-update"><Icon name="alert-circle-outline" />{{ t("editor.places.update_screen") }}</p>
      <Section :title="t('editor.places.inside')" icon="view-grid-outline">
        <p class="help">{{ t(`editor.places.takes_${block.place}`) }}</p>
        <div class="place-tiles">
          <button v-for="tile in tiles" :key="tile.id" type="button" class="place-tile" @click="insp.openTile(tile)">{{ nameOf(tile) }}<Icon name="chevron-right" /></button>
        </div>
        <button type="button" class="btn quiet place-add" :disabled="used >= most" @click="add"><Icon name="plus" />{{ t("editor.places.add") }}</button>
        <small class="help place-room">{{ t(`editor.places.room_${block.place}`, { n: used, most }) }}</small>
      </Section>
      <Section v-if="block.place === 'console'" :title="t('editor.places.ground')" icon="palette-outline">
        <UiSegmented class="place-ground" :label="t('editor.places.ground')" :segments="grounds" :model-value="block.light ? 'light' : 'dark'" @update:model-value="(value: string) => setConsoleLight(id, value === 'light')" />
      </Section>
    </div>
    <div class="dr-foot section-foot">
      <button type="button" class="btn quiet" id="place-remove" @click="setPlace(block.page, block.place!, false)"><Icon name="close" />{{ t(`editor.places.remove_${block.place}`) }}</button>
    </div>
  </template>
</template>

<style scoped>
.place-tiles { display: grid; border-radius: 10px; overflow: hidden; border: 1px solid var(--line); }
.place-tiles:empty { display: none; }
.place-tile { display: flex; align-items: center; justify-content: space-between; gap: 8px; width: 100%; padding: 10px 12px; font: inherit; font-weight: 550; text-align: left; color: var(--ink); background: var(--surface); }
.place-tile + .place-tile { border-top: 1px solid var(--line); }
.place-tile:hover { background: var(--hover, rgb(0 0 0 / .04)); }
</style>
