<script setup lang="ts">
// The firmware behind the editor (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"): one preview that
// nobody sees, which draws everything the editor shows of a screen: the pages themselves (their top bar, sections and
// page bar), their cards, the library's, and a choice before it is picked. Who shows something asks for it
// (stores/faces.ts); this is who answers.
//
// It lives in the draft: the firmware runs the pages as they are, with the library's cards on pages behind them, so what
// it draws is what the screen draws. What is new is asked for by itself first: a name typed, a size pulled, a choice
// pointed at is a layout of that card alone, there and back in a moment, and the draft follows when the hand rests.
//
// Drawing is quick (a page takes the firmware a few milliseconds) and waiting is not, so the two are apart: everything
// that has no picture yet is drawn in one sweep over the pages, and only then is a page stood on whose cards wait for a
// picture of their own (a camera, a cover: the firmware says so). A card in motion in sight (a name that rolls by: the
// firmware says that too) is drawn again and again, as on the glass. With nothing of that left the clock takes one step
// a second, and stops while nothing is asked for or the page is out of sight.
import { useDocumentVisibility, useIntervalFn, useMediaQuery, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowRef, toRaw, watch } from "vue";
import { isPluginTile } from "../model/plugins";
import { draftLayout, faceLayout, placeFaces, type FaceRoom, type Placed } from "../model/face-layout";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { blocksOf, isAhead, useFacesStore, type Shot } from "../stores/faces";
import { paced } from "../model/pace";
import { useTileAsk } from "../composables/useTileAsk";
import { useScreenGlass } from "../composables/useScreenGlass";
import { useInventoryStore } from "../stores/inventory";
import { usePluginCodeStore } from "../stores/plugin-code";
import { useScreenStore } from "../stores/screen";
import type { PageLayout } from "../types";
import { profileOf } from "../model/preview";
import { warmFirmware } from "../wasm/load";
import FirmwarePreview from "./FirmwarePreview.vue";
import renderer from "../wasm/renderer.json";

const scr = useScreenStore();
const doc = useDocumentStore();
const canvas = useCanvasStore();
const askOf = useTileAsk();
const faces = useFacesStore();
const code = usePluginCodeStore();
const inv = useInventoryStore();
const sight = useDocumentVisibility();
const { pageOf, grid } = doc.editorLayout;

// What the open screen is drawn with: the draft's way and grid, its look and its settings.
const live = useScreenGlass();
// The code the firmware is loaded with: the screen's plugins that have a module, as one word (another set is another
// firmware), and null until the add-on has said which. Asked again whenever what the screen runs is another thing: a
// plugin added or updated while the page is open, and the add-on's plugins coming in after the screen was chosen.
// Asking also tells the store which tiles the firmware can draw (plugin-code.ts drawnBy).
const runs = computed(() => (scr.currentScreen ? `${scr.currentScreen.id}|${code.runsOn(scr.currentScreen)}` : ""));
const loaded = ref<string | null>(null);
watch(runs, async (asked) => {
  loaded.value = null;
  if (live.value) warmFirmware(live.value);
  const found = await code.codeFor(scr.currentScreen);
  if (runs.value === asked) loaded.value = found.map((plugin) => plugin.id).sort().join(",");
}, { immediate: true });

// ---- What a card is drawn for ----
// What one firmware is made for: the screen (which stands for what is installed on it and how it is set), its pixels
// and grid, its density, its look, its inks (a glass of e-paper) and its language. A preview screen of this browser is
// drawn as any other: the firmware needs nothing of a screen but its shape.
const made = computed(() => (live.value && scr.currentScreen
  ? `${scr.currentScreen.id}:${live.value.width}x${live.value.height}:${live.value.columns}x${live.value.rows}:${profileOf(live.value)?.key}:${live.value.dark ? "dark" : "light"}:${live.value.inks ? `ink${live.value.inks}:` : ""}${inv.inventory.language?.effective || "en"}`
  : ""));
// The glass a face is keyed by: that, and whether the pages have the bar under them, without which every card is a
// little higher (a screen of one page, or with its page buttons off). The cards of another glass are other cards, and
// the cards kept at the last visit to this one stand at once (stores/faces.ts drawFor). The bar comes and goes in the
// firmware that runs, so a second page does not start another one.
const glass = computed(() => (made.value ? `${made.value}${canvas.pageBarShown ? "" : ":bare"}` : ""));
watch(glass, (now) => void faces.drawFor(now), { immediate: true });

// ---- What the firmware runs (model/face-layout.ts) ----
// `own`: the draft alone, the first thing it gets; `quick`: the cards that have no picture yet, alone; `live`: the draft
// with the library's cards behind it, where it stays. `pages`: the draft's pages in it, which stand first.
type Laid = { kind: "own" | "quick" | "live"; made: string; placed: Placed[]; layout: PageLayout; examples: number[]; pages: string[]; draft: string; asking: string };
const laid = shallowRef<Laid | null>(null);
const here = computed(() => (laid.value?.made === made.value ? laid.value : null));
const placed = computed(() => here.value?.placed ?? []);
const pages = computed(() => [...new Set([...(here.value?.pages ?? []).map((_, at) => at), ...placed.value.map((item) => pageOf(item.slot))])].sort((a, b) => a - b));
// The tiles no layout takes (a draft's tile with an option half typed): they wait with their name, and are said once.
const refused = new Set<string>();
// How many times a card was looked for on its page and not found, before it is no longer waited for: a plugin whose
// code did not load draws the plain card of a missing plugin, never its own. Three, so one slow start is no miss.
const MISSES = 3;
const missed = new Map<string, number>();
// Cards that keep the picture of an earlier visit while the firmware waits for the new one.
const held = new Set<string>();
const drawn = (key: string) => { const face = faces.of(key); return Boolean(face && !face.kept); };
const settled = (key: string) => drawn(key) || held.has(key) || (missed.get(key) ?? 0) >= MISSES;
const asksNow = () => { const mine = JSON.stringify([glass.value]).slice(0, -1); return [...toRaw(faces.asks).values()].filter((ask) => ask.key.startsWith(mine) && !refused.has(ask.key)); };
// The asked cards that have no picture and are not on their way: those in sight, then those a scroll reaches next, the
// rest of what is shown, else what may be next.
function wanted() {
  const on = new Set(placed.value.map((item) => item.key)), open = asksNow().filter((ask) => !settled(ask.key) && !on.has(ask.key));
  // What is looked at first, by itself: a few cards are there and back in a moment, however far a library was scrolled.
  const shown = open.filter((ask) => !isAhead(ask)), looked = shown.filter((ask) => faces.sight.has(ask.key));
  if (looked.length) return looked;
  const next = shown.filter((ask) => faces.near.has(ask.key));
  return next.length ? next : shown.length ? shown : open;
}
// The preview holds what the largest board does (its own build says how much), whatever this screen takes: the cards of
// the library stand beside the draft in it.
const room = (): FaceRoom | null => (doc.documentGrid && made.value
  ? { columns: grid.columns, rows: grid.rows, ...renderer.most } : null);
// The draft as it is, and what of it makes a page look as it does around its cards.
const draft = computed(() => (made.value && doc.document ? JSON.stringify(doc.document) : ""));
const around = computed(() => (draft.value ? JSON.stringify([glass.value, doc.document!.homePageId, doc.document!.title,
  doc.document!.pages.map((page) => [page.id, page.topbar, page.icon, page.navigation, page.sections])]) : ""));
const asking = computed(() => [...faces.asks.values()].filter((ask) => !isAhead(ask)).map((ask) => ask.key).join("\n"));
let drawnAround = "";
function say(reasons: Map<string, string>) {
  for (const [key, why] of reasons) {
    if (!refused.has(key)) console.warn(`GlassFaces: ${JSON.parse(key)[2]} fits no layout: ${why}`);
    refused.add(key);
  }
}
function compose(kind: Laid["kind"]) {
  const takes = room();
  if (!takes || !doc.document || !doc.layout) return;
  // A card wider or higher than the grid has no place in any layout (a tile of a grid being changed).
  for (const ask of asksNow()) if (ask.columns > takes.columns || ask.rows > takes.rows) refused.add(ask.key);
  if (kind === "quick") {
    const next = faceLayout(placeFaces(wanted(), takes, settled), doc.document, takes);
    say(next.refused);
    if (next.placed.length) put(kind, next.layout, next.placed, []);
    return;
  }
  const own = doc.layout.tiles.filter((tile) => tile.in === undefined).flatMap((tile) => {
    const ask = askOf(tile, true);
    // A tile asked for otherwise than the draft has it (a template still to be written) is drawn by itself.
    return ask && ask.tile === tile ? [{ key: faces.keyOf(ask), tile, keys: ask.keys ?? [] }] : [];
  });
  const mine = new Set(own.map((item) => item.key)), left = { ...takes, pages: takes.pages - doc.document.pages.length, tiles: takes.tiles - doc.layout.tiles.length };
  const others = kind === "live" && left.pages > 0 && left.tiles > 0 ? placeFaces(asksNow().filter((ask) => !isAhead(ask) && !mine.has(ask.key)), left, (key) => !faces.sight.has(key)) : [];
  const next = draftLayout(doc.document, own, others, takes);
  say(next.refused);
  drawnAround = around.value;
  put(kind, next.layout, next.placed, next.pages);
}
function put(kind: Laid["kind"], layout: PageLayout, now: Placed[], own: string[]) {
  laid.value = { kind, made: made.value, placed: now, layout, pages: own, draft: draft.value, asking: asking.value,
    examples: now.filter((item) => item.example).map((item) => item.slot) };
}
// What the editor shows changed: another page or bar is the draft anew, a card that has no picture is asked for at once,
// and the firmware goes back to the draft when the hand rests.
const REST = 700;
const rest = useTimeoutFn(() => { if (!wanted().length && behind()) compose("live"); }, REST, { immediate: false });
// Whether the firmware should go back to the draft: it is not there, or the draft or what is shown beside it moved on. A
// card no longer asked for (a library scrolled on) is no reason.
function behind() {
  const now = here.value, on = new Set(placed.value.map((item) => item.key));
  return Boolean(now) && (now!.kind !== "live" || now!.draft !== draft.value
    || (now!.asking !== asking.value && asksNow().some((ask) => !isAhead(ask) && !on.has(ask.key))));
}
// Whether everything in the layout that runs has its picture: the pages of a screen just opened are not to be held up by
// the library beside them.
const complete = () => placed.value.every((item) => settled(item.key)) && here.value!.pages.every((id) => faces.pages.has(id));
watch([() => [...faces.asks.keys()].join("\n"), made, around, draft, () => Boolean(doc.documentGrid)], () => {
  if (!made.value || !around.value) return;
  if (!here.value || drawnAround !== around.value) compose("own");
  else if (wanted().some((ask) => !isAhead(ask)) && (here.value.kind === "quick" || complete())) compose("quick");
  if (faces.asks.size) rest.start();
}, { immediate: true });
// The add-on's own word on a tile, where its rules go further than the editor's.
function refuse(slots: Record<number, string>) {
  say(new Map(placed.value.filter((item) => slots[item.slot] !== undefined).map((item) => [item.key, slots[item.slot]!])));
  const kind = here.value?.kind ?? "own";
  if (kind !== "quick" || wanted().length) compose(kind);
}
// ---- The firmware ----
// It lives while a face is asked for, and a minute after the last one was given back: a library scrolled past its
// plugin tiles and back does not start a firmware anew each time. That minute is the glass's own (`kept`, the glass a
// face was last asked for on): on another screen, in another look or language, the firmware of the glass before goes
// at once, so a screen that asks for no face runs nothing, not for a minute either.
const asked = computed(() => Boolean(glass.value && faces.asks.size));
const kept = ref("");
const idle = useTimeoutFn(() => { kept.value = ""; }, 60000, { immediate: false });
watch(() => (asked.value ? made.value : ""), (now) => { if (now) { idle.stop(); kept.value = now; } else idle.start(); }, { immediate: true });
const alive = computed(() => Boolean(made.value) && kept.value === made.value);
// A firmware that cannot go on (it did not load, as in a browser that cannot run it, or it threw in a frame) ends it
// for this glass and this code: the cards keep the editor's own drawing. A refresh that failed does not: the add-on
// restarting or refusing one write is asked again by the preview itself, and nothing is copied until it answers.
const failed = ref(false);
watch(() => `${made.value}:${loaded.value}`, () => { failed.value = false; missed.clear(); held.clear(); drawnAround = ""; });
function stopped(message: string, final: boolean) {
  console.warn(`GlassFaces: ${message}`);
  if (final) failed.value = true;
}
const preview = ref<{ capture(page: number): Shot | null } | null>(null);

// ---- Its steps ----
// The sweep draws for this long at a time, so a long library never holds up a finger on a slow tablet.
const SWEEP = 12;
// A page whose cards wait for a picture is stood on at most this long, and gets a few more turns after the others: a
// camera may take its time, and a picture the add-on cannot get must not keep the rest waiting.
const LONGEST = 5000, TRIES = 3;
// The clock: as often as a name that rolls by needs to be read smoothly, quick while a page is waited on, and one step a
// second when all is still.
const MOVING = 50, QUICK = 100, STILL = 1000;
const calm = useMediaQuery("(prefers-reduced-motion: reduce)");
const pace = ref(STILL);
let page = 0, since = 0, minute = 0;
// The pages to look at for values or pictures that are new, and those whose glass may be; the cards in motion, by their
// keys; the count each card was last copied at, by where it stands, and the number each page's glass was last.
const due = new Set<number>(), glassDue = new Set<number>(), tries = new Map<number, number>(), moving = new Set<string>();
const copied = new Map<string, string>(), glasses = new Map<number, number>();
watch(here, () => { copied.clear(); due.clear(); glassDue.clear(); tries.clear(); glasses.clear(); });
const waits = (at: number) => glassDue.has(at) || placed.value.some((item) => pageOf(item.slot) === at && !settled(item.key));
// One step of the firmware with a page on its glass, and what of it changed. Not `whole`: only the cards that have no
// picture yet. A card that stands without its own picture (`wait`) keeps the one it had, until it was waited for long
// enough (`enough`): then it stands as the glass has it.
function look(at: number, whole: boolean, enough = false): { waiting: boolean } | null {
  const shot = preview.value?.capture(at);
  if (!shot) return null;
  if (page !== at) { page = at; since = performance.now(); }
  let waiting = false, changed = false;
  for (const item of placed.value) {
    if (pageOf(item.slot) !== at) continue;
    // A plugin's card is its face only when the plugin's own code drew it, not the plain card of a missing plugin.
    const card = shot.cards.find((found) => found.slot === item.slot && (found.plugin || !isPluginTile(item.tile.entity)));
    if (!card || card.w <= 0 || card.h <= 0) { missed.set(item.key, (missed.get(item.key) ?? 0) + 1); continue; }
    if (card.moves) moving.add(item.key); else moving.delete(item.key);
    if (card.wait) { waiting = true; if (!enough && faces.of(item.key)) { held.add(item.key); continue; } }
    const had = drawn(item.key), count = `${item.slot}:${card.n}`;
    if (had && (!whole || copied.get(item.key) === count)) continue;
    faces.take(item.key, shot.frame(), card, shot.cards);
    copied.set(item.key, count); held.delete(item.key); changed = true;
  }
  const id = here.value?.pages[at];
  if (id && glassDue.delete(at)) {
    const looks = shot.glass();
    if (glasses.get(at) !== looks || !faces.pages.has(id)) { changed = true; faces.takePage(id, shot.frame(), shot.cards, blocksOf(doc.document?.pages[at]?.sections?.map((section) => section.placement) ?? [])); }
    glasses.set(at, looks);
  }
  if (id && faces.wholeAsks.has(id) && (changed || !faces.wholes.has(id))) faces.takeWhole(id, shot.frame());
  return { waiting };
}
function everything() { for (const at of pages.value) { due.add(at); if (here.value?.pages[at]) glassDue.add(at); } }
function step() {
  if (!asked.value || failed.value || sight.value === "hidden" || !preview.value || !pages.value.length) return;
  // Everything without a picture, page after page.
  const began = performance.now();
  for (const at of pages.value) {
    if (!waits(at)) continue;
    if (!look(at, false)) { pace.value = QUICK; return; }
    if (performance.now() - began > SWEEP) { soon.start(); return; }
  }
  if (pages.value.some(waits)) { pace.value = QUICK; return; }
  // Cards that were not in this layout: the next one, until each has had its turn.
  if (wanted().length) { compose("quick"); return; }
  if (behind() && !rest.isPending.value) rest.start();
  if (here.value!.kind !== "live") return;
  // Another minute is another time on every clock.
  const now = Math.floor(Date.now() / 60000);
  if (now !== minute) { minute = now; everything(); }
  // The cards in motion that are in sight, as the glass shows them.
  const lively = calm.value ? [] : pages.value.filter((at) => placed.value.some((item) => pageOf(item.slot) === at && moving.has(item.key) && faces.sight.has(item.key)));
  const drawing = performance.now();
  for (const at of lively) look(at, true);
  const spent = performance.now() - drawing;
  // Then the pages that have something new, one at a time, and the one that waits for a picture until it is there.
  // What is in sight goes first.
  const seenOn = (at: number) => placed.value.some((item) => pageOf(item.slot) === at && faces.sight.has(item.key));
  const order = [...due].sort((a, b) => Number(seenOn(b)) - Number(seenOn(a)));
  const at = (due.has(page) && (seenOn(page) || !seenOn(order[0]!))) || !due.size ? (pages.value.includes(page) ? page : pages.value[0]!) : order[0]!;
  if (!lively.includes(at) || due.has(at)) {
    const enough = at === page && performance.now() - since >= LONGEST, seen = look(at, true, enough);
    if (seen && (!seen.waiting || enough)) {
      due.delete(at);
      const turns = tries.get(at) ?? 0;
      if (seen.waiting && turns < TRIES) { tries.set(at, turns + 1); due.add(at); since = performance.now(); page = order.find((other) => other !== at) ?? at; }
    }
  }
  pace.value = lively.length ? paced(spent, MOVING) : due.size ? QUICK : STILL;
}
// A page wanted with its cards (PageGlass `cards`) is looked at once for it.
watch(() => [...faces.wholeAsks.keys()], (ids) => { for (const id of ids) { const at = here.value?.pages.indexOf(id) ?? -1; if (at >= 0 && !faces.wholes.has(id)) due.add(at); } soon.start(); });
const clock = useIntervalFn(step, pace, { immediate: false });
watch(() => asked.value && sight.value !== "hidden", (run) => { if (run) clock.resume(); else clock.pause(); }, { immediate: true });
const soon = useTimeoutFn(step, 1, { immediate: false });
// The firmware has new values. The add-on numbers the tiles of a layout by their place, so the tile it names is the
// one at that rank among the places: its page has something to draw. A whole layout is new on every page.
function synced(changed: number[] | null) {
  if (!changed) everything();
  else {
    const slots = placed.value.map((item) => item.slot).sort((a, b) => a - b);
    for (const index of changed) if (slots[index] !== undefined) due.add(pageOf(slots[index]!));
    for (const at of pages.value) if (here.value?.pages[at]) glassDue.add(at);
  }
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
      :glass="live"
      :layout="here.layout" :examples="here.examples" manual @synced="synced" @refused="refuse" @failed="stopped" />
  </div>
</template>

<style scoped>
/* Never seen: the firmware draws here only to be read. */
.glass-faces { position: absolute; width: 0; height: 0; overflow: hidden; visibility: hidden; pointer-events: none; }
</style>
