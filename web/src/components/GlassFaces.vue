<script setup lang="ts">
// The firmware behind the editor (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"): one preview that
// nobody sees, which draws the cards that are asked for (stores/faces.ts) and nothing else. What it runs is not the
// draft: it is a layout made of the asked tiles alone, each at a place of its own on pages of the screen's grid, so the
// add-on shapes messages only for those tiles, and each card is drawn in the screen's own look, whatever section it
// stands in on its page. A tile on a page is drawn with what it reads now, a tile on no page with its type's example.
//
// Asked, not polled. The firmware is handed a new layout when a card is asked for that it does not have, and new values
// when the add-on has them. A card is copied only when the firmware says its pixels changed (preview_cards' count), so a
// step in which nothing changed copies nothing.
//
// Drawing is quick (a page of cards takes the firmware a few milliseconds) and waiting is not, so the two are apart:
// every card that has no picture yet is drawn in one sweep over the pages as soon as the firmware has them, and only
// then is each page stood on for a moment, for the pictures its cards ask for (a camera, a cover) and for values that
// came in new. After that its clock takes one step a second, for a card that counts on it, and stops entirely while no
// face is asked for or the page is out of sight.
//
// Every card the editor shows is asked for here, so there can be more than the firmware's pages hold (a long library).
// Faces still to be drawn go first, the pages' own before the library's; once every face that fits is drawn and some
// are still waiting, the next round puts them in, and the last one is the pages' own again, which stay live.
import { useDocumentVisibility, useIntervalFn, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowRef, toRaw, watch } from "vue";
import { isPluginTile } from "../model/plugins";
import { FIRMWARE_MAX_TILES } from "../model/layout";
import { faceLayout, placeFaces, type FaceRoom, type Placed } from "../model/face-layout";
import { previewShapeOf } from "../model/preview";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { useFacesStore, type GlassCard } from "../stores/faces";
import { useInventoryStore } from "../stores/inventory";
import { usePluginCodeStore } from "../stores/plugin-code";
import { drawsPictures, inksOf, useScreenStore } from "../stores/screen";
import type { PageLayout } from "../types";
import { warmFirmware } from "../wasm/load";
import FirmwarePreview from "./FirmwarePreview.vue";

const scr = useScreenStore();
const doc = useDocumentStore();
const canvas = useCanvasStore();
const faces = useFacesStore();
const code = usePluginCodeStore();
const inv = useInventoryStore();
const sight = useDocumentVisibility();
const { pageOf, grid } = doc.editorLayout;

// The draft's way and grid, as the Preview takes them (NavigationPreview.vue).
const live = computed(() => (scr.currentScreen ? previewShapeOf({ shape: doc.screenShape }, doc.documentGrid) : null));
// The code the firmware is loaded with: the screen's plugins that have a module, as one word (another set is another
// firmware), and null until the add-on has said which. Asked again whenever what the screen runs is another thing: a
// plugin added or updated while the page is open, and the add-on's plugins coming in after the screen was chosen.
// Asking also tells the store which tiles the firmware can draw (plugin-code.ts drawnBy).
const runs = computed(() => (scr.currentScreen ? `${scr.currentScreen.id}|${code.runsOn(scr.currentScreen)}` : ""));
const loaded = ref<string | null>(null);
watch(runs, async (asked) => {
  loaded.value = null;
  if (live.value) warmFirmware();
  const found = await code.codeFor(scr.currentScreen);
  if (runs.value === asked) loaded.value = found.map((plugin) => plugin.id).sort().join(",");
}, { immediate: true });

// ---- What a card is drawn for ----
// What one firmware is made for: the screen (which stands for what is installed on it and how it is set), its pixels
// and grid, its density, its look, its inks (a glass of e-paper) and its language. A preview screen of this browser is
// drawn as any other: the firmware needs nothing of a screen but its shape.
const dark = computed(() => scr.currentScreen?.settings?.values?.dark_mode === true);
const inks = computed(() => inksOf(scr.currentScreen ?? undefined));
const made = computed(() => (live.value && scr.currentScreen
  ? `${scr.currentScreen.id}:${live.value.width}x${live.value.height}:${live.value.columns}x${live.value.rows}:${live.value.dpi}:${live.value.look}:${dark.value ? "dark" : "light"}:${inks.value ? `ink${inks.value}:` : ""}${inv.inventory.language?.effective || "en"}`
  : ""));
// The glass a face is keyed by: that, and whether the pages have the bar under them, without which every card is a
// little higher (a screen of one page, or with its page buttons off). The cards of another glass are other cards, and
// the cards kept at the last visit to this one stand at once (stores/faces.ts drawFor). The bar comes and goes in the
// firmware that runs, so a second page does not start another one.
const glass = computed(() => (made.value ? `${made.value}${canvas.pageBarShown ? "" : ":bare"}` : ""));
watch(glass, (now) => void faces.drawFor(now), { immediate: true });

// ---- The layout of what is asked for (model/face-layout.ts) ----
// Made again when a card is asked for that is not in it, never because one is no longer asked for (a library scrolled
// on): a new layout makes every card anew, and nothing on the page would look different for it.
const laid = shallowRef<{ made: string; placed: Placed[]; layout: PageLayout; examples: number[] } | null>(null);
// The tiles no layout takes (a draft's tile with an option half typed): they wait with their name, and are said once.
const refused = new Set<string>();
// How many times a card was looked for on its page and not found, before it is no longer waited for: a plugin whose
// code did not load draws the plain card of a missing plugin, never its own. Three, so one slow start is no miss.
const MISSES = 3;
const missed = new Map<string, number>();
const drawn = (key: string) => { const face = faces.of(key); return Boolean(face && !face.kept); };
const settled = (key: string) => drawn(key) || (missed.get(key) ?? 0) >= MISSES;
const asksNow = () => { const mine = JSON.stringify([glass.value]).slice(0, -1); return [...toRaw(faces.asks).values()].filter((ask) => ask.key.startsWith(mine) && !refused.has(ask.key)); };
// The preview takes what the largest board does, and so at least what every board does, also for a screen whose version
// is not known and whose own limit is therefore low.
const room = (): FaceRoom | null => (doc.documentGrid && made.value
  ? { columns: grid.columns, rows: grid.rows, pages: grid.pages, tiles: Math.max(doc.tileLimit, FIRMWARE_MAX_TILES) } : null);
function compose() {
  const takes = room();
  if (!takes) return;
  // A card wider or higher than the grid has no place on any round (a tile of a grid being changed).
  for (const ask of asksNow()) if (ask.columns > takes.columns || ask.rows > takes.rows) refused.add(ask.key);
  const places = placeFaces(asksNow(), takes, settled);
  if (!places.length) return;
  const next = faceLayout(places, doc.document, takes);
  for (const [key, why] of next.refused) {
    refused.add(key);
    console.warn(`GlassFaces: ${JSON.parse(key)[2]} fits no layout: ${why}`);
  }
  if (next.placed.length) laid.value = { made: made.value, placed: next.placed, layout: next.layout,
    examples: next.placed.filter((item) => item.example).map((item) => item.slot) };
}
// The add-on's own word on them, where its rules go further than the editor's (a template tile without its template).
function refuse(slots: Record<number, string>) {
  for (const item of placed.value) if (slots[item.slot] !== undefined) {
    refused.add(item.key);
    console.warn(`GlassFaces: ${item.tile.entity} is taken by no screen: ${slots[item.slot]}`);
  }
  compose();
}
const here = computed(() => (laid.value?.made === made.value ? laid.value : null));
const placed = computed(() => here.value?.placed ?? []);
const pages = computed(() => [...new Set(placed.value.map((item) => pageOf(item.slot)))].sort((a, b) => a - b));
const misses = () => { const held = new Set(placed.value.map((item) => item.key)); return asksNow().filter((ask) => !held.has(ask.key)); };
// The draft's pages as a tile that goes to one is drawn with: another title there is another card.
const ways = computed(() => ([...faces.asks.values()].some((ask) => /^screen\.page_/.test(ask.tile.entity))
  ? JSON.stringify((doc.document?.pages ?? []).map((page) => [page.id, page.topbar?.title, page.icon])) : ""));
const asking = computed(() => [...faces.asks.keys()].join("\n"));
watch([asking, made, ways, () => Boolean(doc.documentGrid)], ([, , way], [, , was]) => { if (way !== was || misses().length) compose(); }, { immediate: true });

// ---- The firmware ----
// It lives while a face is asked for, and a minute after the last one was given back: a library scrolled past its
// plugin tiles and back does not start a firmware anew each time. That minute is the glass's own (`kept`, the glass a
// face was last asked for on): on another screen, in another look or language, the firmware of the glass before goes
// at once, so a screen that asks for no face runs nothing, not for a minute either.
const asked = computed(() => Boolean(glass.value && faces.asks.size));
const kept = ref("");
const rest = useTimeoutFn(() => { kept.value = ""; }, 60000, { immediate: false });
watch(() => (asked.value ? made.value : ""), (now) => { if (now) { rest.stop(); kept.value = now; } else rest.start(); }, { immediate: true });
const alive = computed(() => Boolean(made.value) && kept.value === made.value);
// A firmware that cannot go on (it did not load, as in a browser that cannot run it, or it threw in a frame) ends it
// for this glass and this code: the cards keep the editor's own drawing. A refresh that failed does not: the add-on
// restarting or refusing one write is asked again by the preview itself, and nothing is copied until it answers.
const failed = ref(false);
watch(() => `${made.value}:${loaded.value}`, () => { failed.value = false; missed.clear(); });
function stopped(message: string, final: boolean) {
  console.warn(`GlassFaces: ${message}`);
  if (final) failed.value = true;
}
type Shot = { cards: GlassCard[]; canvas: () => HTMLCanvasElement };
const preview = ref<{ capture(page: number): Shot | null; busy(): boolean } | null>(null);

// ---- Its steps ----
// The sweep draws for this long at a time, so a long library never holds up a finger on a slow tablet.
const SWEEP = 12;
// A page turned to is stood on at least this long, so its cards can ask for their pictures (the firmware does each
// quarter of a second), longer while one is on its way, and at most LONGEST: a picture the add-on cannot get must not
// keep the other pages waiting, and after a few turns it is not waited for.
const DWELL = 600, LONGEST = 5000, TRIES = 3;
// A page with nothing new is still looked at once in this long, for a card that follows the clock (a countdown, a
// time of day): out of sight nothing ticks it, and it would stand still for as long as its page is away.
const AGAIN = 60000;
// The clock: quick while pages are waited on, one step a second when all is still.
const QUICK = 100, STILL = 1000;
const pace = ref(STILL);
let page = 0, since = 0;
// The pages to stand on, and when each was last; the count each card was last copied at, by where it stands.
const due = new Set<number>(), tries = new Map<number, number>(), visited = new Map<number, number>(), copied = new Map<string, string>();
watch(here, () => { copied.clear(); visited.clear(); due.clear(); tries.clear(); });
let ended = "";
const waits = (at: number) => placed.value.some((item) => pageOf(item.slot) === at && !settled(item.key));
// One step of the firmware with a page on its glass, and the pictures of its cards that changed. Not `whole`: only those
// that have none yet. A page just turned to draws the place of a picture before the picture, and a card that has one
// keeps it until the page has had its time. False while the firmware has nothing to show.
function look(at: number, whole: boolean): boolean {
  const shot = preview.value?.capture(at);
  if (!shot) return false;
  if (page !== at) { page = at; since = performance.now(); }
  for (const item of placed.value) {
    if (pageOf(item.slot) !== at) continue;
    const had = drawn(item.key);
    if (had && !whole) continue;
    // A plugin's card is its face only when the plugin's own code drew it, not the plain card of a missing plugin.
    const card = shot.cards.find((found) => found.slot === item.slot && (found.plugin || !isPluginTile(item.tile.entity)));
    if (!card || card.w <= 0 || card.h <= 0) { missed.set(item.key, (missed.get(item.key) ?? 0) + 1); continue; }
    const count = `${item.slot}:${card.n}`;
    if (had && copied.get(item.key) === count) continue;
    faces.take(item.key, shot.canvas(), card, shot.cards);
    copied.set(item.key, count);
  }
  return true;
}
function step() {
  if (!asked.value || failed.value || sight.value === "hidden" || !preview.value || !pages.value.length) return;
  // Every card without a picture, page after page.
  const began = performance.now();
  for (const at of pages.value) {
    if (!waits(at)) continue;
    if (!look(at, false)) return;
    if (performance.now() - began > SWEEP) { soon.start(); return; }
  }
  // Cards that found no room: the next round, until each has had its turn. Then, once for what is asked for now, the
  // pages' own cards that made room for the library's come back in.
  if (!pages.value.some(waits)) {
    const left = misses(), more = left.some((ask) => !settled(ask.key));
    if (more || (ended !== asking.value && left.some((ask) => ask.tile.id))) {
      if (!more) ended = asking.value;
      compose();
      return;
    }
  }
  // Then the pages that have something to wait for, one at a time.
  if (!pages.value.includes(page)) { page = pages.value[0]!; since = performance.now(); }
  const stood = performance.now() - since, done = stood >= LONGEST || (stood >= DWELL && !preview.value.busy());
  if (!look(page, done)) return;
  let turned = false;
  if (done) {
    const now = performance.now();
    due.delete(page); visited.set(page, now);
    // Left with a picture still on its way (a camera that takes its time): it gets another turn, after the others.
    if (preview.value.busy() && (tries.get(page) ?? 0) < TRIES) { tries.set(page, (tries.get(page) ?? 0) + 1); due.add(page); }
    const at = pages.value.indexOf(page), others = [...pages.value.slice(at + 1), ...pages.value.slice(0, at)];
    const next = [...due].find((other) => other !== page) ?? others.find((other) => now - (visited.get(other) ?? now) >= AGAIN);
    if (next !== undefined) turned = look(next, false);
  }
  pace.value = !done || turned ? QUICK : STILL;
}
const clock = useIntervalFn(step, pace, { immediate: false });
watch(() => asked.value && sight.value !== "hidden", (run) => { if (run) clock.resume(); else clock.pause(); }, { immediate: true });
const soon = useTimeoutFn(step, 10, { immediate: false });
// The firmware has new values. The add-on numbers the tiles of a layout by their place, so the tile it names is the
// one at that rank among the places: its page has something to draw. A whole layout is new on every page, and the page
// on the glass asks for its pictures again.
function synced(changed: number[] | null) {
  const slots = placed.value.map((item) => item.slot).sort((a, b) => a - b);
  for (const index of changed ?? slots.map((_, at) => at)) if (slots[index] !== undefined) due.add(pageOf(slots[index]!));
  if (!changed) since = performance.now();
  if (due.size) pace.value = QUICK;
  soon.start();
}

// What the firmware drew is kept for the next visit, every while and when the page is left.
useIntervalFn(() => faces.remember(), 20000);
watch(sight, (now) => { if (now === "hidden") faces.remember(); });
// A firmware that cannot draw: nobody is shown a card of an earlier visit as if it were today's.
watch(failed, (now) => { if (now) faces.forget(); });
onBeforeUnmount(() => { faces.remember(); void faces.drawFor(""); });
</script>

<template>
  <div v-if="alive && live && here && loaded !== null && !failed" class="glass-faces" aria-hidden="true">
    <FirmwarePreview ref="preview" :key="`${made}:${loaded}`"
      :width="live.width" :height="live.height" :dpi="live.dpi" :columns="live.columns" :rows="live.rows"
      :pictures="drawsPictures(scr.currentScreen)" :inks="inks" :dark="dark" :plugins-of="scr.currentScreen"
      :layout="here.layout" :examples="here.examples" :page-bar="canvas.pageBarShown" still manual @synced="synced" @refused="refuse" @failed="stopped" />
  </div>
</template>

<style scoped>
/* Never seen: the firmware draws here only to be read. */
.glass-faces { position: absolute; width: 0; height: 0; overflow: hidden; visibility: hidden; pointer-events: none; }
</style>
