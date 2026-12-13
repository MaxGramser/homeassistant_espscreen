<script setup lang="ts">
// A screen's home page as its own firmware draws it, for the overview: a screen in small. The firmware runs only while
// the picture is in sight, since each is a memory of its own and a phone gives a page little (the overview of eight
// screens stood empty on an iPhone while all eight ran); scrolled away, it goes and its last picture stays. The picture
// of the last visit stands at once, from this browser's own keeping (model/face-cache.ts); with none, it says it is drawn.
import { refDebounced, useElementVisibility } from "@vueuse/core";
import { computed, onMounted, ref, shallowRef } from "vue";
import { t } from "../i18n";
import { keepFace, keptFaces } from "../model/face-cache";
import { unfold } from "../model/pixels";
import type { Glass } from "../composables/useScreenGlass";
import type { PageLayout } from "../types";
import CanvasPicture from "./CanvasPicture.vue";
import FirmwarePreview from "./FirmwarePreview.vue";

const props = defineProps<{ glass: Glass; layout: PageLayout }>();
const emit = defineEmits<{ failed: [message: string, final: boolean] }>();
// What is kept, under a word of its own beside the editor's cards; another glass or look is another picture.
const KEPT = "overview";
const key = computed(() => { const { pluginsOf, board, width, height, columns, rows, inks, dark } = props.glass; return JSON.stringify([KEPT, pluginsOf.id, board, width, height, columns, rows, inks, dark]); });
const last = shallowRef<HTMLCanvasElement | null>(null);
// Gone from sight for a moment (a quick scroll) is not gone: the firmware waits that long before it goes.
const LEAVES_AFTER = 2000;
const root = ref<HTMLElement | null>(null);
const seen = useElementVisibility(root), lingering = refDebounced(seen, LEAVES_AFTER);
const runs = computed(() => seen.value || lingering.value);
const running = ref(false);
function ready(picture: HTMLCanvasElement) {
  last.value = picture; running.value = true;
  void keepFace(KEPT, key.value, picture, 0, 0);
}
onMounted(async () => {
  const kept = (await keptFaces(KEPT)).find((picture) => picture.key === key.value);
  const picture = kept && !last.value ? await unfold(kept) : null;
  last.value ??= picture;
});
</script>

<template>
  <span ref="root" class="screen-picture" :class="{ dark: glass.dark, waiting: !last }" :style="{ aspectRatio: `${glass.width} / ${glass.height}` }">
    <CanvasPicture v-if="last && !(runs && running)" :source="last" :stamp="1" :width="glass.width" :height="glass.height" />
    <span v-if="!last" class="screen-wait" role="status"><span class="spin" aria-hidden="true"></span><small>{{ t("editor.preview.drawing") }}</small></span>
    <FirmwarePreview v-if="runs" :glass="glass" :layout="layout" @ready="ready" @failed="(message: string, final: boolean) => emit('failed', message, final)" @vue:unmounted="running = false" />
  </span>
</template>

<style scoped>
/* Until anything is drawn: the screen's shape in its page's colour. */
.screen-picture { position: relative; display: block; width: 100%; background: var(--glass-page-light); }
.screen-picture.dark { background: var(--glass-page-dark); }
.screen-picture > * { position: absolute; inset: 0; width: 100%; height: 100%; display: block; }
.screen-picture > .screen-wait { display: grid; place-content: center; justify-items: center; gap: 8px; color: var(--glass-ink-soft); font-size: 12px; text-align: center; padding: 8px; }
.screen-picture.dark > .screen-wait { color: rgba(255, 255, 255, 0.7); }
</style>
