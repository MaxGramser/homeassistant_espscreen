<script lang="ts">
// Why cards stood without a picture, as the console was told: each reason once for the page.
const said = new Set<string>();
</script>

<script setup lang="ts">
// A tile's card as the screen draws it: the card the firmware drew, cut from the editor's firmware preview
// (stores/faces.ts useFace, components/GlassFaces.vue, model/faces.ts faceOf). The editor draws no card of its own: the
// one drawing of every card is the firmware's, on the glass and here (docs/EMULATOR_ARCHITECTURE.md, "The page
// editor's own cards"). Over the picture lie the parts the firmware says the card has (`parts`): its icon and its name,
// which the editor answers on, and a bedside clock's keys, each a key to open and a place to drop a tile on.
//
// Until the firmware has drawn the card (it starts in a few seconds, a card kept from the last visit stands at once,
// dimmed) the card waits with its name, and while a card drawn for other cells is all there is, that picture stands
// dimmed until the new one comes: stretched over its new place where the card was made larger, and cut to it from the top
// left where it was made smaller, so its words are never pressed together. A plugin that runs on a screen only (it brings hardware or
// entities of its own) has no code in the preview, so its tile says which tile of which plugin stands here; one that can be
// drawn on the add-on's machine has the key for it (PluginDrawing.vue).
import { useDocumentVisibility, useTimeoutFn } from "@vueuse/core";
import { computed, inject, onBeforeUnmount, ref, watch } from "vue";
import CanvasPicture from "./CanvasPicture.vue";
import PluginDrawing from "./PluginDrawing.vue";
import { useSight } from "../composables/useSight";
import { SAMPLE_PLACE } from "../composables/useSectionGrid";
import { useTileAsk } from "../composables/useTileAsk";
import { t } from "../i18n";
import { keyRoom, withPageOnly } from "../model/faces";
import { domainInfo, keysOf } from "../model/layout";
import { useFace, useFacesStore, type Box } from "../stores/faces";
import { useDocumentStore } from "../stores/document";
import { useDragStore } from "../stores/drag";
import { isPluginTile, pluginOfTile, text as pluginText } from "../model/plugins";
import { glyph } from "../model/topbar";
import { useEntitiesStore } from "../stores/entities";
import { usePluginsStore } from "../stores/plugins";
import { useInspectorStore } from "../stores/inspector";
import { useFirstDrawingStore } from "../stores/first-drawing";
import { usePluginCodeStore } from "../stores/plugin-code";
import { useScreenStore } from "../stores/screen";
import type { Tile } from "../types";

// `editable`: a card of the page being edited, whose keys open and take a dropped tile; `name`: its name, for the card
// while it waits and for the words a reader hears; `placed`: a card that stands on its page, not one shown by itself.
const props = defineProps<{ tile: Tile; name: string; editable: boolean; placed?: boolean }>();
const doc = useDocumentStore();
const faces = useFacesStore();
const code = usePluginCodeStore();
const scr = useScreenStore();
const insp = useInspectorStore();
const dragging = useDragStore();
const plugins = usePluginsStore();
const entities = useEntitiesStore();
// The first time is said once for all of them (FirstDrawing.vue): no card turns a spinner of its own beside it.
const first = useFirstDrawingStore();

const askOf = useTileAsk(), offeredIn = inject(SAMPLE_PLACE, null);
// In sight, a card whose name rolls by is drawn as often as that asks, and one near it is drawn before the rest; out of
// sight it rests (stores/faces.ts sight, near). A card that is only offered (the library's, with no id) is asked for while
// it is near, and lets go of its picture further away: a home has a thousand of them, and a canvas each is more than
// Safari gives a page.
const here = ref<HTMLElement | null>(null);
const { seen, near } = useSight(here);
const far = computed(() => !props.placed && !props.tile.id && !near.value);
// Nor is it asked for before it is known which tile it is (stores/entities.ts learn): near is early enough to find out.
const unknown = computed(() => !props.placed && !props.tile.id && !entities.isLearned(props.tile.entity));
watch(() => unknown.value && !far.value, (ask) => { if (ask) entities.learnSoon(props.tile.entity); }, { immediate: true });
const ask = computed(() => (far.value || unknown.value ? null : askOf(props.tile, Boolean(props.placed), offeredIn?.value)));
const { face, key: faceKey } = useFace(() => ask.value);
// How the picture fills the card while it is still the one of other cells: a card made smaller shows the part that fits,
// and an instrument of a console stays whole and round. A card shown off its page has corners of its own.
const fill = computed(() => ({ instrument: Boolean(ask.value && withPageOnly(ask.value)), loose: Boolean(ask.value?.within?.alone) && !props.placed }));
for (const [on, place] of [[seen, "sight"], [near, "near"]] as const) {
  watch(() => (on.value ? faceKey.value : ""), (now, before) => { if (before) faces.stands(place, before, false); if (now) faces.stands(place, now, true); });
  onBeforeUnmount(() => { if (on.value && faceKey.value) faces.stands(place, faceKey.value, false); });
}
const unseen = computed(() => {
  if (face.value || !isPluginTile(props.tile.entity) || code.drawnBy(scr.currentScreen, props.tile.entity)) return null;
  const known = plugins.pluginTileOf(props.tile.entity);
  return { icon: glyph(known?.tile.icon || known?.plugin.icon || "F0431"), plugin: known ? pluginText(known.plugin.name) : pluginOfTile(props.tile.entity),
    id: pluginOfTile(props.tile.entity), example: known?.tile.example ? pluginText(known.tile.example) : "" };
});

// What the editor knows of a tile by itself, for a browser in which nothing can be drawn (first.without): its icon in the
// colours of its kind, as the drawer's head and the list of chosen tiles show it, and what kind of thing it is.
const known = computed(() => {
  const [kind, , ink, ground] = domainInfo(props.tile.entity), plugin = plugins.pluginTileOf(props.tile.entity);
  return { icon: glyph(entities.tileIconCp(props.tile)), ink, ground, kind: plugin ? pluginText(plugin.plugin.name) : kind };
});

// No card waits for good. One that has no picture after this long stands with its icon, its name and its kind, as in a
// browser that cannot draw, and can be dragged, added and set as ever; its picture is still asked for and takes its place
// when it comes. Every wait before a picture has a time of its own, but a card that turned its spinner for as long as the
// page stood is what a new way to wait looks like, and reads as an editor that hangs. The console says why, each reason
// once. Not counted: a hidden tab, where nothing is drawn, and the first time, which says itself what it waits for.
const OVERDUE = 8000;
const shown = useDocumentVisibility();
const waits = computed(() => !face.value && !far.value && !unseen.value && !faces.lacking.has(faceKey.value) && !first.without && !first.busy && shown.value !== "hidden");
const overdue = ref(false);
const late = useTimeoutFn(() => {
  overdue.value = true;
  const why = unknown.value ? "Home Assistant has not said what it can do" : faces.trouble || (faces.stopped ? "the firmware ended"
    : faces.looking.has(faceKey.value) || faces.reading.has(faceKey.value) ? "its kept picture did not come" : "it was not drawn");
  if (!said.has(why)) { said.add(why); console.warn(`TileFace: no picture after ${OVERDUE / 1000} s, first for ${props.tile.entity}: ${why}`); }
}, OVERDUE, { immediate: false });
watch(waits, (now) => { if (now) late.start(); else { late.stop(); overdue.value = false; } }, { immediate: true });

// A part's place on the card, as a share of the picture, so it stands where the firmware drew it at any zoom.
const place = (box: Box) => {
  const found = face.value!;
  return { left: `${(100 * box.x) / found.width}%`, top: `${(100 * box.y) / found.height}%`,
    width: `${(100 * box.w) / found.width}%`, height: `${(100 * box.h) / found.height}%` };
};
const parts = computed(() => (face.value && !face.value.stale ? face.value.parts : {}));
// A bedside clock's keys on the page: each opens its key, and a free place takes the next tile (the library's, or one
// dropped on it: drag.ts reads `data-key` and `data-holder`).
const keys = computed(() => (props.editable && props.tile.id ? keysOf(doc.layout, props.tile) : []));
const free = computed(() => {
  if (!props.editable || !props.tile.id) return -1;
  const room = keyRoom(props.tile.entity), taken = new Set(keys.value.map((key) => key.key ?? 0));
  for (let place = 0; place < room; place++) if (!taken.has(place)) return place;
  return -1;
});
const keyAt = (place: number) => keys.value.find((key) => (key.key ?? 0) === place);
function openKey(place: number) {
  const key = keyAt(place);
  if (key) insp.openTile(key);
}
function markKey(place: number) {
  const holder = props.tile.id!, marked = insp.insertKey?.holder === holder && insp.insertKey?.key === place;
  insp.insert = marked ? null : { kind: "key", holder, key: place };
  if (insp.insertKey) document.querySelector<HTMLInputElement>("#search")?.focus();
}
const marked = (place: number) => (insp.insertKey?.holder === props.tile.id && insp.insertKey?.key === place)
  || (dragging.key?.holder === props.tile.id && dragging.key?.key === place);
</script>

<template>
  <span ref="here" class="face-here" aria-hidden="true"></span>
  <template v-if="face">
    <CanvasPicture class="face-glass" :class="{ kept: (face.kept && Boolean(tile.id)) || face.stale, cut: face.stale && face.smaller && !fill.instrument, ...fill }" :source="face.canvas" :stamp="face.stamp" :width="face.width" :height="face.height" :aria-label="name" role="img" />
    <span v-if="parts.icon" class="face-part ic" :style="place(parts.icon)" aria-hidden="true"></span>
    <span v-if="parts.name" class="face-part nm" :style="place(parts.name)" aria-hidden="true"></span>
    <template v-if="editable">
      <span v-for="key in parts.keys ?? []" :key="key.place" class="face-part face-key" :class="{ 'insert-here': marked(key.place) }"
        :style="place(key.box)" :data-key="key.place" :data-holder="tile.id" role="button" :aria-label="keyAt(key.place)?.name || keyAt(key.place)?.entity"
        @click.stop="openKey(key.place)"></span>
    </template>
  </template>
  <span v-else-if="unseen" class="face-unseen" :title="t('editor.plugin_tile.on_screen')">
    <span class="mdi" aria-hidden="true">{{ unseen.icon }}</span>
    <span class="words"><b>{{ name }}</b><small v-if="unseen.plugin !== name">{{ unseen.plugin }}</small><small v-if="unseen.example" class="example">{{ unseen.example }}</small>
      <PluginDrawing v-if="unseen.id" :plugin="unseen.id" small /></span>
  </span>
  <span v-else-if="faces.lacking.has(faceKey)" class="face-wait still" aria-hidden="true"><span class="words"><b class="nm">{{ name }}</b><small>{{ t('editor.preview.no_picture') }}</small></span></span>
  <span v-else-if="first.without || overdue" class="face-wait still named" aria-hidden="true">
    <span class="mdi" :style="{ color: known.ink, background: known.ground }">{{ known.icon }}</span>
    <span class="words"><b class="nm">{{ name }}</b><small v-if="known.kind !== name">{{ known.kind }}</small></span>
  </span>
  <span v-else-if="!far" class="face-wait" aria-hidden="true"><span v-if="!first.busy" class="spin small"></span><span class="nm">{{ name }}</span></span>
  <button v-if="free >= 0" type="button" class="face-key-free" :class="{ 'insert-here': marked(free) }" :data-key="free" :data-holder="tile.id"
    :title="t('editor.page.cell.title')" @click.stop="markKey(free)"><span>+</span></button>
</template>
