<script setup lang="ts">
// The first layout (docs/AUTO_LAYOUT.md): the pages Tessera proposes for the open screen, drawn small by the screen's own
// firmware (LayoutPictures.vue), before they go in as one edit. On a screen that has tiles it asks whether they replace its pages or come
// after them. The layout itself is model/auto-layout.ts, its glue editor/auto-layout.ts.
import { computed, onMounted, ref, watch } from "vue";
import { t } from "../i18n";
import type { AutoResult } from "../model/auto-layout";
import { allTiles, titleOf } from "../model/pages";
import { applyLayout, draftEmpty, proposeLayout, type AutoMode } from "../editor/auto-layout";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useScreenStore } from "../stores/screen";
import type { Page } from "../types";
import CanvasPicture from "./CanvasPicture.vue";
import LayoutPictures from "./LayoutPictures.vue";
import Icon from "./ui/Icon.vue";
import UiChoiceCards from "./ui/UiChoiceCards.vue";

const emit = defineEmits<{ close: []; own: [] }>();
const doc = useDocumentStore();
const entities = useEntitiesStore();
const dialog = ref<HTMLDialogElement>();
const empty = draftEmpty();
// The first layout of a screen that hangs on the wall goes onto it with the same key; on one with tiles, or one that is
// only tried out here, it stays a draft until Save.
const sends = empty && !useScreenStore().currentScreen?.virtual;
const mode = ref<AutoMode>("replace");
const result = ref<AutoResult | null>(null), error = ref(""), busy = ref(false);
// Pages and tiles left for more after the ones the screen has.
const pagesLeft = computed(() => Math.min(doc.editorLayout.grid.pages - (doc.document?.pages.length ?? 0), doc.tileLimit - (doc.layout?.tiles.length ?? 0)));
const cards = computed(() => [
  { value: "replace", title: t("editor.auto.replace"), detail: t("editor.auto.replace_hint") },
  { value: "append", title: t("editor.auto.append"), detail: pagesLeft.value > 0 ? t("editor.auto.append_hint") : t("editor.auto.append_full") },
]);
const shown = computed(() => result.value?.layout.pages.filter((page) => page.tiles.length || page.sections?.length) ?? []);
const aspect = computed(() => `${doc.screenShape.width} / ${doc.screenShape.height}`);
let asked = 0;
async function propose() {
  const ask = ++asked;
  busy.value = true; error.value = "";
  try {
    const made = await proposeLayout(mode.value);
    if (ask === asked) result.value = made;
  } catch (failure: any) {
    if (ask === asked) { result.value = null; error.value = t("editor.auto.failed", { error: failure?.message || String(failure) }); }
  } finally { if (ask === asked) busy.value = false; }
}
watch(mode, () => { if (mode.value !== "append" || pagesLeft.value > 0) propose(); else result.value = null; });
const ready = computed(() => !busy.value && Boolean(result.value?.tiles) && (mode.value === "replace" || pagesLeft.value > 0));
function make() {
  if (!ready.value || !result.value) return;
  if (!applyLayout(result.value, mode.value)) return;
  if (sends) void doc.save();
  emit("close");
}
// What stands on a page, for who hears it.
const pageWords = (page: Page) => allTiles(page).map((tile) => tile.appearance.label || (tile.content.kind === "entity" ? entities.entityName(tile.content.entityId) : "")).filter(Boolean).join(", ");
onMounted(() => { dialog.value?.showModal(); propose(); });
</script>

<template>
  <dialog ref="dialog" class="auto-layout" aria-labelledby="auto-layout-title" @cancel.prevent="emit('close')">
    <header>
      <span class="auto-mark"><Icon name="auto-fix" /></span>
      <h2 id="auto-layout-title">{{ t("editor.auto.title") }}</h2>
      <button class="icon-btn" type="button" :aria-label="t('editor.common.close')" @click="emit('close')"><Icon name="close" /></button>
    </header>
    <p class="intro">{{ t("editor.auto.intro") }}</p>
    <UiChoiceCards v-if="!empty" v-model="mode" class="modes" :cards="cards" :label="t('editor.auto.title')" />
    <p v-if="mode === 'append' && pagesLeft <= 0" class="notice" role="status"><Icon name="information-outline" /><span class="notice-text">{{ t("editor.auto.append_full") }}</span></p>
    <div v-else-if="busy" class="status" role="status"><span class="spin"></span>{{ t("editor.auto.reading") }}</div>
    <div v-else-if="error" class="notice warn" role="alert"><Icon name="alert-circle-outline" /><span class="notice-text">{{ error }}</span></div>
    <template v-else-if="result">
      <p v-if="!result.tiles" class="notice" role="status"><Icon name="information-outline" /><span class="notice-text">{{ t(mode === "append" ? "editor.auto.nothing_new" : "editor.auto.nothing") }}</span></p>
      <template v-else>
        <p class="summary" role="status">
          <b>{{ t("editor.auto.summary", { pages: shown.length, tiles: result.tiles }, shown.length) }}</b>
          <span v-if="result.sections"> · {{ t("editor.auto.summary_sections", { n: result.sections }, result.sections) }}</span>
          <span v-if="result.rooms"> · {{ t("editor.auto.from_rooms", { n: result.rooms }, result.rooms) }}</span>
        </p>
        <p v-if="result.own" class="own-room" id="auto-own-room"><Icon name="home" />{{ t("editor.auto.own_room", { room: result.own }) }}</p>
        <LayoutPictures v-slot="{ picture }" :layout="result.layout">
          <ol class="thumbs" :aria-label="t('editor.auto.title')">
            <li v-for="(page, index) in shown" :key="page.id" class="thumb">
              <span class="thumb-title"><b>{{ index + 1 }}</b> {{ titleOf(result.layout, page) }}</span>
              <div class="thumb-page" :style="{ aspectRatio: aspect }" role="img" :aria-label="pageWords(page)">
                <CanvasPicture v-if="picture(page.id)" v-bind="picture(page.id)!" />
                <span v-else class="spin" aria-hidden="true"></span>
              </div>
            </li>
          </ol>
        </LayoutPictures>
        <p v-if="result.leftOut" class="help">{{ t("editor.auto.left_out", { n: result.leftOut }, result.leftOut) }}</p>
      </template>
    </template>
    <footer>
      <button v-if="empty" type="button" id="auto-layout-own" class="btn quiet" @click="emit('own')">{{ t("editor.auto.offer_empty") }}</button>
      <button v-else type="button" class="btn quiet" @click="emit('close')">{{ t("editor.common.cancel") }}</button>
      <button type="button" id="auto-layout-make" class="btn primary" :disabled="!ready" @click="make"><Icon :name="sends ? 'tray-arrow-up' : 'auto-fix'" />{{ t(sends ? "editor.auto.send" : "editor.auto.make") }}</button>
    </footer>
  </dialog>
</template>

<style scoped>
.auto-layout { width: 760px; max-width: calc(100vw - 24px); max-height: calc(100dvh - 24px); overflow: auto; padding: 22px 24px; border: 1px solid var(--line); border-radius: 16px; background: var(--surface); color: var(--ink); box-shadow: var(--shadow); }
.auto-layout::backdrop { background: var(--dim, rgb(10 12 18 / .55)); }
header { display: flex; align-items: center; gap: 10px; }
header h2 { margin: 0; font-size: 18px; flex: 1; }
.auto-mark { display: grid; place-items: center; width: 32px; height: 32px; border-radius: 50%; background: var(--accent-soft); color: var(--accent); font-size: 18px; }
.intro { margin: 10px 0 16px; color: var(--ink-2); font-size: 13px; line-height: 1.45; }
.modes { margin-bottom: 16px; grid-template-columns: repeat(2, minmax(0, 1fr)); }
.modes :deep(.choice-card) { min-width: 0; height: 100%; }
.status { display: flex; align-items: center; gap: 10px; color: var(--muted); font-size: 13px; padding: 28px 0; justify-content: center; }
.summary { margin: 0 0 10px; font-size: 13px; color: var(--ink-2); }
/* Where the layout starts, and why: the room the screen is in. */
.own-room { display: flex; align-items: center; gap: 7px; margin: 0 0 12px; font-size: 13px; color: var(--ink-2); }
.own-room .ui-icon { font-size: 17px; color: var(--accent); }
.summary b { color: var(--ink); font-weight: 600; }
.thumbs { list-style: none; margin: 0; padding: 0; display: grid; grid-template-columns: repeat(auto-fill, minmax(210px, 1fr)); gap: 14px; }
.thumb { display: grid; gap: 6px; min-width: 0; }
.thumb-title { font-size: 12px; color: var(--ink-2); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.thumb-title b { color: var(--muted); font-weight: 600; margin-right: 4px; }
.thumb-page { display: grid; place-items: center; overflow: hidden; border-radius: 10px; background: var(--glass-page, var(--surface-2)); box-shadow: 0 0 0 1px var(--line); }
.thumb-page canvas { display: block; width: 100%; height: auto; }
.help { margin: 12px 0 0; font-size: 12px; color: var(--muted); }
/* The way on stays in sight below however many pages. */
footer { position: sticky; bottom: -22px; z-index: 1; display: flex; flex-wrap: wrap; justify-content: flex-end; gap: 10px; margin: 18px -24px -22px; padding: 14px 24px; border-top: 1px solid var(--line); background: var(--surface); }
@media (max-width: 560px) { .modes { grid-template-columns: 1fr; } }
</style>
