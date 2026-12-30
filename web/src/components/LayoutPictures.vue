<script setup lang="ts">
// The pages of a layout that is not the draft, as the open screen would show them: a layout that is proposed
// (AutoLayoutDialog.vue). One firmware draws them all, page after page, and again while their pictures come in; each page
// is handed to its place in the slot as a canvas, with a count that moves when it looks different.
import { useIntervalFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowReactive, watch } from "vue";
import { useScreenGlass } from "../composables/useScreenGlass";
import { letGo } from "../model/canvas-room";
import { cut } from "../model/pixels";
import type { Shot } from "../stores/faces";
import type { PageLayout } from "../types";
import { useWhoDrawsStore } from "../stores/who-draws";
import AppPreview from "./AppPreview.vue";
import FirmwarePreview from "./FirmwarePreview.vue";

type Picture = { source: HTMLCanvasElement; stamp: number; width: number; height: number };
const props = defineProps<{ layout: PageLayout }>();
const glass = useScreenGlass(), who = useWhoDrawsStore();
const pictures = shallowReactive(new Map<string, Picture>());
const preview = ref<{ capture(page: number): Shot | null } | null>(null);
const bound = computed(() => {
  if (!glass.value) return null;
  const { values } = glass.value, paged = props.layout.pages.length > 1;
  return { ...glass.value, values: { ...values, page_buttons: paged && values.page_buttons !== false, dock_standing: paged && values.dock_standing === true } };
});
// A page is done when none of its cards waits for a picture any more; one that never comes is let go of after a while.
const ENOUGH = 8000;
const open = new Set<number>();
let since = 0, at = 0;
function take(page: number) {
  const id = props.layout.pages[page]?.id, shot = id && preview.value?.capture(page);
  if (!id || !shot) return;
  const frame = shot.frame(), had = pictures.get(id), { width, height } = frame;
  const source = cut(frame, { x: 0, y: 0, w: width, h: height }, had?.source ?? document.createElement("canvas"));
  pictures.set(id, { source, stamp: (had?.stamp ?? 0) + 1, width, height });
  if (!shot.cards.some((card) => card.wait) || performance.now() - since > ENOUGH) open.delete(page);
}
const clock = useIntervalFn(() => {
  if (!open.size) { clock.pause(); return; }
  const list = [...open];
  at = list.find((page) => page > at) ?? list[0]!;
  take(at);
}, 250, { immediate: false });
function drawn() {
  since = performance.now();
  for (let page = 0; page < props.layout.pages.length; page++) { open.add(page); take(page); }
  clock.resume();
}
function clear() { for (const { source } of pictures.values()) letGo(source); pictures.clear(); }
watch(() => props.layout, () => { clear(); open.clear(); });
onBeforeUnmount(clear);
</script>

<template>
  <div class="layout-firmware" aria-hidden="true">
    <component :is="who.byApp ? AppPreview : FirmwarePreview" v-if="bound" ref="preview" :glass="bound" :layout="layout" manual @synced="drawn"
      @failed="(_message: string, final: boolean) => { if (final && !who.byApp) who.browserEnded(); }" />
  </div>
  <slot :picture="(id: string) => pictures.get(id)" />
</template>

<style scoped>
.layout-firmware { position: absolute; width: 0; height: 0; overflow: hidden; visibility: hidden; pointer-events: none; }
</style>
