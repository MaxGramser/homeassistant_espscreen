<script setup lang="ts">
// A screen's home page as its own firmware drew it, for the overview: a picture, not a running screen. The picture is
// kept in this browser (model/face-cache.ts) under what it shows: the screen, its glass and look, the language, the
// firmware that drew it and the home page as it is laid out. While all of that stays as it is the picture stays, for
// months if need be, and no firmware is started for it. Only a screen without a picture of what it is now has its
// firmware started, once it is in sight, and let go of as soon as the page stands still: each firmware is a memory of its
// own, and eight at once left an iPhone's page without any. No more than two draw at a time, however many screens a house
// has. What a picture shows of the moment (a temperature, the time) is of the moment it was drawn.
import { useElementVisibility, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowRef, watch } from "vue";
import { t } from "../i18n";
import { keepFace, keptFaces, storeFace, touchFace } from "../model/face-cache";
import { faceName, shareFace, sharedFaces, sharedNames, showsCamera } from "../model/shared-faces";
import { unfold } from "../model/pixels";
import { turns } from "../model/turns";
import type { Glass } from "../composables/useScreenGlass";
import { useInventoryStore } from "../stores/inventory";
import type { PageLayout } from "../types";
import { FIRMWARE_MARK } from "../wasm/load";
import CanvasPicture from "./CanvasPicture.vue";
import FirmwarePreview from "./FirmwarePreview.vue";

const props = defineProps<{ glass: Glass; layout: PageLayout }>();
const emit = defineEmits<{ failed: [message: string, final: boolean] }>();
const inv = useInventoryStore();
// What is kept, under a word of its own beside the editor's cards.
const KEPT = "overview";
// FNV-1a, as eight hex digits: a key names a picture, it does not have to be read.
const hash = (text: string) => { let h = 2166136261; for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619); return (h >>> 0).toString(16).padStart(8, "0"); };
// What the picture shows: another home page, glass, look, language or firmware is another picture.
const key = computed(() => {
  const { pluginsOf, board, width, height, columns, rows, inks, dark } = props.glass, { layout } = props;
  const home = layout.pages.find((page) => page.id === layout.homePageId) ?? layout.pages[0];
  const shown = [home, layout.title, layout.pages.length > 1, props.glass.values.page_buttons, inv.inventory.language?.effective ?? "en", FIRMWARE_MARK];
  return JSON.stringify([KEPT, pluginsOf.id, board, width, height, columns, rows, inks, dark, hash(JSON.stringify(shown))]);
});
// Whether the picture may be kept by the app for other browsers (model/shared-faces.ts): not one whose page names a
// camera or an image entity anywhere, as a tile, in a plugin's tile, in a bar or in an option.
const open = computed(() => {
  const { layout } = props, home = layout.pages.find((page) => page.id === layout.homePageId) ?? layout.pages[0];
  return Boolean(home) && !showsCamera(home);
});
// A firmware that drew its page stays this long at most for a picture that is slow to come (a camera), and one that draws
// nothing is let go of.
const LONGEST = 8000, NEVER = 20000;
// The picture shown, and what it is a picture of: one of an earlier layout stays until the new one is drawn.
const last = shallowRef<HTMLCanvasElement | null>(null);
const stamp = ref(0), shows = ref("");
const root = ref<HTMLElement | null>(null);
const seen = useElementVisibility(root);
const running = ref(false);
let leave: (() => void) | null = null;

function done() {
  leave?.(); leave = null;
  running.value = false;
  longest.stop(); never.stop();
}
// The firmware's own picture is taken as it stands: it is kept, and shown from then on. `whole`: the page stands
// still, with its pictures: that one the app gets, for the next browser.
function take(picture: HTMLCanvasElement, of: string, whole = false) {
  last.value = picture; stamp.value += 1; shows.value = of;
  const mayShare = whole && open.value;
  void keepFace(KEPT, of, picture, 0, 0).then((kept) => { if (kept && mayShare) void shareFace(kept); });
}
let drawing = "";
function ready(picture: HTMLCanvasElement) { take(picture, drawing); never.stop(); longest.start(); }
function rested() { if (last.value && running.value && shows.value === drawing) { take(last.value, drawing, true); done(); } }
const longest = useTimeoutFn(rested, LONGEST, { immediate: false });
const never = useTimeoutFn(done, NEVER, { immediate: false });
// Looked for in the keeping first, this browser's and then the app's; drawn only when there is no picture of what the
// screen is now, and it is in sight. The looking takes a moment (the app is asked over the network), and the screen may
// come in sight meanwhile: nothing is drawn before the looking is done, or a phone would start a firmware for a picture
// that is on its way.
let looked = "", looking: Promise<void> = Promise.resolve();
async function lookUp(wanted: string) {
  const kept = (await keptFaces(KEPT)).find((picture) => picture.key === wanted), picture = kept ? await unfold(kept) : null;
  if (key.value !== wanted) return;
  if (picture) {
    done(); last.value = picture; stamp.value += 1; shows.value = wanted; void touchFace(wanted);
    // A picture this browser kept from before the app kept any.
    if (open.value) void shareFace(kept!);
    return;
  }
  // What another browser drew of this screen as it is now, kept by the app.
  if (!open.value || !(await sharedNames(KEPT)).has(faceName(wanted))) return;
  const [theirs] = await sharedFaces(KEPT, [wanted]), shared = theirs ? await unfold(theirs) : null;
  if (key.value !== wanted || !shared) return;
  done(); last.value = shared; stamp.value += 1; shows.value = wanted; void storeFace(theirs!);
}
async function show() {
  const wanted = key.value;
  if (shows.value === wanted) return;
  if (looked !== wanted) { looked = wanted; looking = lookUp(wanted); }
  await looking;
  if (key.value !== wanted || shows.value === wanted || leave || !seen.value) return;
  drawing = wanted;
  leave = takeTurn(() => { running.value = true; never.start(); });
}
watch([key, seen], ([now], [before]) => { if (now !== before || !seen.value) done(); void show(); }, { immediate: true });
onBeforeUnmount(done);
</script>

<script lang="ts">
// The firmwares of the overview that draw at one time.
const takeTurn = turns(2);
</script>

<template>
  <span ref="root" class="screen-picture" :class="{ dark: glass.dark, waiting: !last }" :style="{ aspectRatio: `${glass.width} / ${glass.height}` }">
    <CanvasPicture v-if="last" :source="last" :stamp="stamp" :width="glass.width" :height="glass.height" />
    <span v-else class="screen-wait" role="status"><span class="spin" aria-hidden="true"></span><small>{{ t("editor.preview.drawing") }}</small></span>
    <!-- Never seen itself: it draws the picture above. -->
    <FirmwarePreview v-if="running" :key="drawing" class="screen-firmware" :glass="glass" :layout="layout" @ready="ready" @rested="rested"
      @failed="(message: string, final: boolean) => { if (final) done(); emit('failed', message, final); }" />
  </span>
</template>

<style scoped>
/* Until anything is drawn: the screen's shape in its page's colour. */
.screen-picture { position: relative; display: block; width: 100%; background: var(--glass-page-light); }
.screen-picture.dark { background: var(--glass-page-dark); }
.screen-picture > * { position: absolute; inset: 0; width: 100%; height: 100%; display: block; }
.screen-picture > .screen-wait { display: grid; place-content: center; justify-items: center; gap: 8px; color: var(--glass-ink-soft); font-size: 12px; text-align: center; padding: 8px; }
.screen-picture.dark > .screen-wait { color: rgba(255, 255, 255, 0.7); }
.screen-picture > .screen-firmware { visibility: hidden; }
</style>
