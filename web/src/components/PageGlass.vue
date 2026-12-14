<script setup lang="ts">
// A page of the screen as its firmware draws it, without its cards: the top bar, the sections' panels and titles, the
// page bar (stores/faces.ts takePage, components/GlassFaces.vue). The pages of the editor stand on it, their cards and
// empty cells laid over it (DevicePage.vue), and a drawer shows the top of it (`crop`: that many pixels of the glass).
// The editor draws none of this itself: until the firmware has, the page is bare (a page of an earlier visit stands at
// once). While the page is drawn anew (another look, a title typed) the last picture stays. `cards`: the page with its
// cards on it, as the glass shows it, for a page in small (PageInspector.vue).
import { onScopeDispose, shallowRef, watch } from "vue";
import { useFacesStore, type WholePage } from "../stores/faces";
import CanvasPicture from "./CanvasPicture.vue";

const props = defineProps<{ pageId: string; crop?: number; cards?: boolean }>();
const faces = useFacesStore();
const last = shallowRef<WholePage | undefined>();
watch(() => props.pageId, () => { last.value = undefined; }, { flush: "sync" });
watch(() => (props.cards ? faces.wholes : faces.pages).get(props.pageId), (found) => { if (found) last.value = found; }, { immediate: true });
let release = () => {};
watch(() => props.cards && props.pageId, (id) => { release(); release = id ? faces.askWhole(id) : () => {}; }, { immediate: true });
onScopeDispose(() => release());
</script>

<template>
  <CanvasPicture v-if="last" class="page-glass" :source="last.canvas" :stamp="last.stamp" :width="last.width" :height="last.height" :crop="crop" aria-hidden="true" />
</template>

<style scoped>
.page-glass { display: block; width: 100%; height: auto; pointer-events: none; }
</style>
