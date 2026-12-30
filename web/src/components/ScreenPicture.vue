<script setup lang="ts">
// A screen's home page as its own firmware drew it, for the overview: a picture, not a running screen. The picture is
// kept in this browser (model/face-cache.ts) under what it shows: the screen, its glass and look, the language, the
// firmware that drew it and the home page as it is laid out. The kept picture stands at once, but what it shows of the
// moment (a lamp that is on, a temperature, the time) is of the moment it was drawn, which may be days ago and in another
// browser. So a screen in sight is drawn again, in its turn, and its kept picture stays until the new one stands still:
// nobody reads yesterday's lamp as today's, and nobody waits for a firmware to see the overview. A firmware is let go of
// as soon as its page stands still: each is a memory of its own, and eight at once left an iPhone's page without any.
// No more than two draw at a time, however many screens a house has, and none for a screen out of sight.
import { useElementVisibility, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowRef, watch } from "vue";
import { t } from "../i18n";
import { keepFace, keptFaces, storeFaces } from "../model/face-cache";
import { faceName, shareFace, sharedFaces, sharedNames, showsCamera } from "../model/shared-faces";
import { automaticPageIcon, inDock } from "../model/page-icon";
import { letGo } from "../model/canvas-room";
import { unfold } from "../model/pixels";
import { turns } from "../model/turns";
import type { Glass } from "../composables/useScreenGlass";
import { useFirstDrawingStore } from "../stores/first-drawing";
import { useInventoryStore } from "../stores/inventory";
import type { PageLayout } from "../types";
import { glassColours } from "../model/glass-colours";
import { FIRMWARE_MARK } from "../wasm/load";
import CanvasPicture from "./CanvasPicture.vue";
import { useWhoDrawsStore } from "../stores/who-draws";
import AppPreview from "./AppPreview.vue";
import FirmwarePreview from "./FirmwarePreview.vue";

const props = defineProps<{ glass: Glass; layout: PageLayout }>();
const emit = defineEmits<{ failed: [message: string, final: boolean] }>();
const inv = useInventoryStore(), who = useWhoDrawsStore();
// What is kept, under a word of its own beside the editor's cards.
const KEPT = "overview";
// FNV-1a, as eight hex digits: a key names a picture, it does not have to be read.
const hash = (text: string) => { let h = 2166136261; for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619); return (h >>> 0).toString(16).padStart(8, "0"); };
// What the picture shows: another home page, glass, look, language or firmware is another picture.
const key = computed(() => {
  const { pluginsOf, board, width, height, columns, rows, inks, dark } = props.glass, { layout } = props;
  const home = layout.pages.find((page) => page.id === layout.homePageId) ?? layout.pages[0];
  // A Dock that always stands shows every page by its name and icon.
  const dock = props.glass.values.dock_standing === true ? layout.pages.map((page) => [page.topbar.title, page.icon ?? automaticPageIcon(page, page.id === layout.homePageId), inDock(page)]) : [];
  const shown = [home, layout.title, layout.pages.length > 1, props.glass.values.page_buttons, inv.inventory.language?.effective ?? "en", FIRMWARE_MARK, ...dock];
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
// The app may have to fetch what it draws with first (stores/who-draws.ts `preparing`).
const LONGEST = 8000, NEVER = 20000, NEVER_BY_APP = 90000;
// The picture shown, and what it is a picture of: one of an earlier layout stays until the new one is drawn.
const last = shallowRef<HTMLCanvasElement | null>(null);
watch(last, (_, before) => letGo(before), { flush: "sync" });
const stamp = ref(0), shows = ref("");
const root = ref<HTMLElement | null>(null);
const seen = useElementVisibility(root);
const running = ref(false);
// What the overview says of its first time (FirstDrawing.vue): this screen is in sight and has its picture, or went
// without, or is to be drawn since none was kept (`due`).
const first = useFirstDrawingStore(), me = Symbol("screen"), gaveUp = ref(false), due = ref(false);
watch([seen, last, gaveUp, due], () => {
  const there = Boolean(last.value) || gaveUp.value;
  first.screen(me, seen.value && (there || due.value) ? there : null);
}, { immediate: true });
let leave: (() => void) | null = null;

function done() {
  leave?.(); leave = null; coming = null;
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
// The firmware's own canvas, which it goes on painting. A screen that has no picture of what it is now shows it from the
// first frame; one that is drawn again keeps its kept picture until the page stands still, so no cover or map is seen to
// go and come back.
let drawing = "", coming: HTMLCanvasElement | null = null;
function ready(picture: HTMLCanvasElement) {
  coming = picture; never.stop(); longest.start();
  if (shows.value !== drawing) take(picture, drawing);
}
function rested() {
  if (!coming || !running.value) return;
  take(coming, drawing, true); drawnAt.set(drawing, Date.now()); done();
}
// A firmware that ended, or never came: once more, and then the app's where this browser gives up (stores/who-draws.ts).
// What fails after that is not drawn in this visit.
const TRIES = 2, round = ref(0);
let tries = 0;
function ended(message: string, final: boolean) {
  if (final && !who.byApp) who.browserEnded();
  if (final && tries < TRIES) { tries += 1; round.value += 1; never.start(); return; }
  if (final) done();
  emit("failed", message, final);
}
const longest = useTimeoutFn(rested, LONGEST, { immediate: false });
const never = useTimeoutFn(() => { gaveUp.value = true; done(); }, () => (who.byApp ? NEVER_BY_APP : NEVER), { immediate: false });
// Looked for in the keeping first, this browser's and then the app's, and then drawn, when the screen is in sight and
// the firmware did not draw it a moment ago (FRESH). The looking takes a moment (the app is asked over the network), and
// the screen may come in sight meanwhile: nothing is drawn before the looking is done, or a phone would show an empty
// place where a picture is on its way.
let looked = "", looking: Promise<void> = Promise.resolve();
async function lookUp(wanted: string) {
  const [kept] = await keptFaces([wanted]), picture = kept ? await unfold(kept) : null;
  if (key.value !== wanted) { letGo(picture); return; }
  if (picture) {
    done(); last.value = picture; stamp.value += 1; shows.value = wanted;
    // One that is shown again counts as new: it stays for as long as it is looked at now and then.
    void storeFaces([{ ...kept!, at: Date.now() }]);
    // A picture this browser kept from before the app kept any.
    if (open.value) void shareFace(kept!);
    return;
  }
  // What another browser drew of this screen as it is now, kept by the app.
  if (!open.value || !(await sharedNames(KEPT)).has(faceName(wanted))) return;
  const [theirs] = await sharedFaces(KEPT, [wanted]), shared = theirs ? await unfold(theirs) : null;
  if (key.value !== wanted || !shared) { letGo(shared); return; }
  done(); last.value = shared; stamp.value += 1; shows.value = wanted; void storeFaces([theirs!]);
}
async function show() {
  const wanted = key.value;
  if (shows.value !== wanted && looked !== wanted) { looked = wanted; looking = lookUp(wanted); }
  await looking;
  if (gone || key.value !== wanted || leave || !seen.value || (shows.value === wanted && current(wanted))) return;
  // A screen that has its picture is drawn again only once it stays in sight: an overview scrolled through starts no
  // firmware for every screen that passes.
  if (shows.value === wanted) {
    await new Promise((turn) => setTimeout(turn, STAYS));
    if (gone || key.value !== wanted || leave || !seen.value || current(wanted)) return;
  }
  drawing = wanted; due.value = true;
  leave = takeTurn(() => { tries = 0; running.value = true; never.start(); });
}
watch([key, seen], ([now], [before]) => { if (now !== before || !seen.value) done(); void show(); }, { immediate: true });
// A screen that left the page while its picture was looked for, or while it waited to be drawn again, takes no turn:
// nothing would ever give it back.
let gone = false;
onBeforeUnmount(() => { gone = true; done(); letGo(last.value); first.screen(me, null); });
</script>

<script lang="ts">
// The firmwares of the overview that draw at one time.
const takeTurn = turns(2);
// When the firmware last drew each picture on this page, and how long that counts as now: a screen that scrolls out of
// sight and back, or an overview left for a tile and come back to, is not drawn over and over.
const FRESH = 60000, STAYS = 400;
const drawnAt = new Map<string, number>();
const current = (key: string) => drawnAt.has(key) && Date.now() - drawnAt.get(key)! < FRESH;
/** For tests: nothing was drawn yet. */
export const forgetDrawn = () => drawnAt.clear();
</script>

<template>
  <span ref="root" class="screen-picture" :class="{ waiting: !last }" :style="{ ...glassColours(glass.dark, glass.inks), aspectRatio: `${glass.width} / ${glass.height}` }">
    <CanvasPicture v-if="last" :source="last" :stamp="stamp" :width="glass.width" :height="glass.height" />
    <span v-else-if="!first.busy" class="screen-wait" role="status"><span class="spin" aria-hidden="true"></span><small>{{ t("editor.preview.drawing") }}</small></span>
    <!-- Never seen itself: it draws the picture above. -->
    <component :is="who.byApp ? AppPreview : FirmwarePreview" v-if="running" :key="`${who.byApp ? 'app:' : ''}${round}:${drawing}`" class="screen-firmware" :glass="glass" :layout="layout" @ready="ready" @rested="rested"
      @failed="ended" />
  </span>
</template>

<style scoped>
/* Until anything is drawn: the screen's shape in its page's colour. */
.screen-picture { position: relative; display: block; width: 100%; background: var(--glass-page); }
.screen-picture > * { position: absolute; inset: 0; width: 100%; height: 100%; display: block; }
.screen-picture > .screen-wait { display: grid; place-content: center; justify-items: center; gap: 8px; color: var(--glass-ink-soft); font-size: 12px; text-align: center; padding: 8px; }
.screen-picture > .screen-firmware { visibility: hidden; }
</style>
