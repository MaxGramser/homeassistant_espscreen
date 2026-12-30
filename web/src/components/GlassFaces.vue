<script setup lang="ts">
// The firmware behind the editor (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"): one preview that
// nobody sees, which draws everything the editor shows of a screen: the pages themselves (their top bar, sections and
// page bar), their cards, the library's, and a choice before it is picked. Who shows something asks for it
// (stores/faces.ts); this is who answers.
//
// It lives in the draft: the firmware runs the pages as they are, so what it draws is what the screen draws. What has no
// picture yet is asked for by itself, a handful at a time and what matters most first: a tile of the draft (one just put on
// a page, a name typed, a size pulled, a choice pointed at) before anything of the library, then the library's cards in
// sight, then those a scroll reaches next. Such a layout is small, so it is there and back in a moment, and the draft
// follows when the hand rests. A tile the library offers is drawn once and kept (model/face-cache.ts): it shows what the
// tile would be, not what it reads this minute, so a library seen before costs nothing.
//
// Drawing is quick (a page takes the firmware a few milliseconds) and waiting is not, so the two are apart: everything
// that has no picture yet is drawn in one sweep over the pages, and only then is a page stood on whose cards wait for a
// picture of their own (a camera, a cover: the firmware says so). What moves (a name that rolls by: the firmware says that
// too) moves on the page that is pointed at, as on the glass; every other page is a picture that stands, its names at their
// beginning. One firmware has one page on its glass: with a name rolling on each of two pages it turned between them forty
// times a second and drew both whole, a sixth of a computer's time with nobody at it (2026-12-15). With nothing of that
// left the clock takes one step a second, and stops while nothing is asked for or the page is out of sight.
import { useDocumentVisibility, useIdle, useIntervalFn, useMediaQuery, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowRef, toRaw, watch } from "vue";
import { withPageOnly } from "../model/faces";
import { coversPage } from "../model/sizes";
import { takesPage } from "../model/page-validation";
import { isPluginTile } from "../model/plugins";
import { draftLayout, faceLayout, placeFaces, type FaceRoom, type Placed } from "../model/face-layout";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { blocksOf, isAhead, useFacesStore, type FaceAsk, type Shot } from "../stores/faces";
import { paced } from "../model/pace";
import { useOwnCards } from "../composables/useTileAsk";
import { useScreenGlass } from "../composables/useScreenGlass";
import { useInventoryStore } from "../stores/inventory";
import { usePluginCodeStore } from "../stores/plugin-code";
import { useTopbarStore } from "../stores/topbar";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import { useWhoDrawsStore } from "../stores/who-draws";
import type { PageLayout, PageTile } from "../types";
import { profileOf } from "../model/preview";
import { warmFirmware } from "../wasm/load";
import AppPreview from "./AppPreview.vue";
import FirmwarePreview from "./FirmwarePreview.vue";
import renderer from "../wasm/renderer.json";

const scr = useScreenStore();
const doc = useDocumentStore();
const canvas = useCanvasStore();
const ownCards = useOwnCards();
const faces = useFacesStore();
const code = usePluginCodeStore();
const topbar = useTopbarStore();
const inv = useInventoryStore();
const ui = useUiStore();
// This browser's firmware, or the app's where this browser cannot: both are asked the same and answer the same.
const who = useWhoDrawsStore();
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
  if (live.value && !who.byApp) warmFirmware(live.value);
  const found = await code.codeFor(scr.currentScreen);
  if (runs.value === asked) loaded.value = found.map((plugin) => plugin.id).sort().join(",");
}, { immediate: true });

// ---- What a card is drawn for ----
// What one firmware is made for: the screen (which stands for what is installed on it and how it is set), its pixels
// and grid, its density, its look, its inks (a glass of e-paper) and its language. A preview screen of this browser is
// drawn as any other: the firmware needs nothing of a screen but its shape.
const barExamples = computed(() => [...new Set((doc.document?.pages ?? []).flatMap((page) => page.topbar.trailing).filter(topbar.stoodIn).map((item) => item.item!))]);
const made = computed(() => (live.value && scr.currentScreen
  ? `${scr.currentScreen.id}:${live.value.width}x${live.value.height}:${live.value.columns}x${live.value.rows}:${profileOf(live.value)?.key}:${live.value.dark ? "dark" : "light"}:${live.value.inks ? `ink${live.value.inks}:` : ""}${inv.inventory.language?.effective || "en"}`
  : ""));
// The glass a face is keyed by: that, and what stands under the pages, without which every card is a
// little higher (a screen of one page, or with its page buttons off) and under a Dock a little lower. The cards of another glass are other cards, and
// the cards kept at the last visit to this one stand at once (stores/faces.ts drawFor). The bar comes and goes in the
// firmware that runs, so a second page does not start another one.
const glass = computed(() => (made.value ? `${made.value}${{ bar: "", dock: ":dock", none: ":bare" }[canvas.foot ?? "none"]}` : ""));
watch(glass, (now) => void faces.drawFor(now), { immediate: true });

// ---- What the firmware runs (model/face-layout.ts) ----
// `own`: the draft alone, the first thing it gets; `quick`: the cards that have no picture yet, alone, a handful at a
// time; `live`: the draft again, where it stays and follows its values. `pages`: the draft's pages in it, which stand first.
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
// Cards of the draft whose picture was taken while they waited for their own: the firmware's card with its spinner.
const spun = new Set<string>();
// Cards the library offers whose own picture is still on its way (a map, a camera, a cover), each with how long the
// firmware stood on its page for it: they show that they wait until the picture came, or did not come in this long.
// Only that time counts: the firmware fetches the pictures of the page on its glass, the others wait their turn.
const pending = new Map<string, number>(), WAIT_MOST = 6000;
// The app fetches a picture after it was asked twice, and one page after the other.
const waitMost = () => (who.byApp ? 4 * WAIT_MOST : WAIT_MOST);
const asksNow = () => { const mine = JSON.stringify([glass.value]).slice(0, -1); return [...toRaw(faces.asks).values()].filter((ask) => ask.key.startsWith(mine) && !refused.has(ask.key)); };
// A tile of the draft follows its values; a tile that is only offered (the library's, with no id) is a picture of what it
// would be, drawn once and kept: the one of an earlier visit is as good.
const offered = (key: string) => !toRaw(faces.asks).get(key)?.tile.id;
const drawn = (key: string) => { const face = faces.of(key); return Boolean(face && (!face.kept || offered(key))); };
const settled = (key: string) => drawn(key) || held.has(key) || toRaw(faces.lacking).has(key) || (missed.get(key) ?? 0) >= MISSES;
const waiting = (key: string) => pending.has(key) && !settled(key);
// The asked cards that have no picture and are not on their way, what matters most first and alone: the tiles of the
// draft (one just put on a page never waits for the library), then what the library offers in sight, then a handful of
// what a scroll reaches next, and last what may be next of the draft (a choice not pointed at yet). What the library holds
// further away is not drawn until it comes near: a house has a thousand entities, and the pages go on living meanwhile.
const BATCH = 24;
// A card that is drawn with its page alone (model/faces.ts withPageOnly) is asked for once it is on the draft: as a choice
// that is only pointed at it has no drawing.
const drawable = (ask: FaceAsk & { key: string }) => !withPageOnly(ask) || ownCards().some((item) => item.key === ask.key);
function wanted() {
  // What the library offers may be kept by the app (stores/faces.ts): it is not drawn before the app said what it has,
  // nor while its picture is on its way from there. A tile of the draft waits for nothing.
  const fromApp = (ask: { key: string; tile: { id?: string } }) => !ask.tile.id && (!faces.appKnown || faces.looking.has(ask.key) || faces.reading.has(ask.key));
  const on = new Set(placed.value.map((item) => item.key)), open = asksNow().filter((ask) => !settled(ask.key) && !on.has(ask.key) && !fromApp(ask) && drawable(ask));
  const shown = open.filter((ask) => !isAhead(ask)), own = shown.filter((ask) => ask.tile.id);
  if (own.length) return own;
  const looked = shown.filter((ask) => faces.sight.has(ask.key));
  if (looked.length) return looked;
  const next = shown.filter((ask) => faces.near.has(ask.key));
  return (next.length ? next : open.filter((ask) => ask.tile.id)).slice(0, BATCH);
}
// The cards of the layout that runs that are still to be drawn. One that nobody shows any more (a library scrolled on)
// is not waited for: it would hold up what is looked at now.
const unsettled = () => placed.value.filter((item) => toRaw(faces.asks).has(item.key) && !settled(item.key));
// A tile of the draft without a picture: it goes before whatever the firmware is busy with.
const urgent = () => wanted().some((ask) => ask.tile.id && !isAhead(ask));
// The preview holds what the largest board does (its own build says how much), whatever this screen takes: the cards of
// the library stand beside the draft in it.
const room = (): FaceRoom | null => (doc.documentGrid && made.value
  ? { columns: grid.columns, rows: grid.rows, ...renderer.most } : null);
// The draft as it is, and what of it makes a page look as it does around its cards. A tile that may take the page over (a
// plugin's, a player) draws there too, by all its options.
const draft = computed(() => (made.value && doc.document ? JSON.stringify(doc.document) : ""));
const mayTakeOver = ({ content, appearance }: PageTile) => appearance.takeover !== false && (content.kind === "plugin"
  ? appearance.presentation === "full"
  : content.kind === "entity" && takesPage(content.entityId, appearance.display) && coversPage(appearance.presentation, grid));
const around = computed(() => (draft.value ? JSON.stringify([glass.value, doc.document!.homePageId, doc.document!.title,
  doc.document!.pages.map((page) => [page.id, page.topbar, page.icon, page.navigation, page.sections, page.tiles.filter(mayTakeOver)])]) : ""));
const asking = computed(() => [...faces.asks.values()].filter((ask) => !isAhead(ask)).map((ask) => ask.key).join("\n"));
let drawnAround = "";
function say(reasons: Map<string, string>) {
  for (const [key, why] of reasons) {
    if (!refused.has(key)) console.warn(`GlassFaces: ${JSON.parse(key)[2]} fits no layout: ${why}`);
    refused.add(key);
  }
}
// `again`: the layout that runs was not taken (a tile of it refused): what it held and still lacks is asked once more.
function compose(kind: Laid["kind"], again = false) {
  const takes = room();
  if (!takes || !doc.document || !doc.layout) return;
  // A card wider or higher than the grid has no place in any layout (a tile of a grid being changed).
  for (const ask of asksNow()) if (ask.columns > takes.columns || ask.rows > takes.rows) refused.add(ask.key);
  if (kind === "quick") {
    // The cards of the layout before whose pictures are still on their way come along.
    const carried = asksNow().filter((ask) => (again ? !settled(ask.key) : waiting(ask.key)) && placed.value.some((item) => item.key === ask.key));
    const next = faceLayout(placeFaces([...new Set([...wanted(), ...carried])], takes, settled), doc.document, takes);
    say(next.refused);
    if (next.placed.length) put(kind, next.layout, next.placed, []);
    return;
  }
  const own = ownCards();
  // Beside the draft only what shows a tile of it another way (a choice pointed at): it follows its values as the draft
  // does. What the library offers is never part of it.
  const mine = new Set(own.map((item) => item.key)), left = { ...takes, pages: takes.pages - doc.document.pages.length, tiles: takes.tiles - doc.layout.tiles.length };
  const beside = asksNow().filter((ask) => ask.tile.id && !isAhead(ask) && !mine.has(ask.key));
  const others = kind === "live" && left.pages > 0 && left.tiles > 0 ? placeFaces(beside, left, (key) => !faces.sight.has(key)) : [];
  const next = draftLayout(doc.document, own, others, takes);
  say(next.refused);
  drawnAround = around.value;
  put(kind, next.layout, next.placed, next.pages);
}
// The cards that wait: by themselves, or the draft anew when one of them is drawn with its page alone.
const composeNext = () => compose(wanted().some(withPageOnly) ? "own" : "quick");
// When the layout that runs was put.
let putAt = 0;
// What is looked at goes before what a scroll may reach: a layout on its way to the firmware that holds nothing in sight
// any more (the library was scrolled on) makes room for the cards that are. Not twice in a blink: a library that is
// being scrolled asks the add-on for one layout where it comes to rest, not for one at every row.
const HASTE = 400;
const first = (item: { key: string; tile: { id?: string } }) => Boolean(item.tile.id) || faces.sight.has(item.key);
function overtaken() {
  return here.value?.kind === "quick" && running !== toRaw(here.value.layout) && performance.now() - putAt > HASTE
    && !unsettled().some(first) && wanted().some(first);
}
function put(kind: Laid["kind"], layout: PageLayout, now: Placed[], own: string[]) {
  putAt = performance.now();
  laid.value = { kind, made: made.value, placed: now, layout, pages: own, draft: draft.value, asking: asking.value,
    examples: now.filter((item) => item.example).map((item) => item.slot) };
}
// What the editor shows changed: another page or bar is the draft anew, a card that has no picture is asked for at once,
// and the firmware goes back to the draft when the hand rests.
const REST = 700;
const rest = useTimeoutFn(() => { if (!wanted().length && !placed.value.some((item) => waiting(item.key)) && behind()) compose("live"); }, REST, { immediate: false });
// Whether the firmware should go back to the draft: it is not there, or the draft or a tile of it shown beside it moved
// on. A card no longer asked for, and what the library offers, is no reason.
function behind() {
  const now = here.value, on = new Set(placed.value.map((item) => item.key));
  return Boolean(now) && (now!.kind !== "live" || now!.draft !== draft.value
    || (now!.asking !== asking.value && asksNow().some((ask) => ask.tile.id && !isAhead(ask) && !on.has(ask.key))));
}
// Whether the firmware drew every page of the draft from the layout that runs: the picture a page still shows may be of
// the draft before.
const paged = () => here.value!.pages.every((_, at) => glasses.has(at));
// Whether everything in the layout that runs has its picture, or only waits for one of its own: the next cards are not
// asked for while these are on their way, so a library scrolled fast never has the firmware start over and over.
const complete = () => unsettled().every((item) => waiting(item.key)) && paged();
watch([() => [...faces.asks.keys()].join("\n"), made, around, draft, () => Boolean(doc.documentGrid)], () => {
  if (!made.value || !around.value) return;
  if (!here.value || drawnAround !== around.value) compose("own");
  // The draft's own pages come first; after them a tile of the draft interrupts what is drawn of the library.
  else if ((here.value.kind === "quick" || complete()) && urgent()) composeNext();
  // The library's cards wait for the next step: by then it is known which of them are in sight (useSight).
  else if (wanted().length) pace.value = QUICK;
  if (faces.asks.size) rest.start();
}, { immediate: true });
// A card came in sight or went out of it: the step that follows knows at once.
watch(() => faces.looks, () => { if (made.value && here.value && pace.value !== QUICK && wanted().length) { pace.value = QUICK; soon.start(); } });
// The add-on's own word on a tile, where its rules go further than the editor's.
function refuse(slots: Record<number, string>) {
  say(new Map(placed.value.filter((item) => slots[item.slot] !== undefined).map((item) => [item.key, slots[item.slot]!])));
  const kind = here.value?.kind ?? "own";
  compose(kind, true);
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
watch(() => `${made.value}:${loaded.value}`, () => { failed.value = false; faces.trouble = ""; again.stop(); ended = 0; missed.clear(); held.clear(); spun.clear(); pending.clear(); drawnAround = ""; });
// One that ended is started again after a while, longer each time: a page left open for hours may lose its firmware to one
// bad frame or to a browser short of memory, and every card then waited for a picture until the page was loaded again.
let ended = 0;
function anew() { failed.value = false; missed.clear(); pending.clear(); held.clear(); spun.clear(); laid.value = null; drawnAround = ""; compose("own"); }
const again = useTimeoutFn(anew, () => Math.min(60000, 2000 * 2 ** ended), { immediate: false });
function stopped(message: string, final: boolean) {
  console.warn(`GlassFaces: ${message}`);
  faces.trouble = message;
  if (!final) return;
  const before = who.byApp;
  if (!before) who.browserEnded();
  // Now it is the other's turn, which begins at once; else the same one is started again after a while.
  if (who.byApp === before) { failed.value = true; again.start(); ended += 1; }
}
// Another draws from now on: it gets the draft from the start. What was drawn stands meanwhile, since it is the same drawing.
watch(() => who.byApp, () => { again.stop(); ended = 0; if (made.value && doc.document) anew(); });
const preview = ref<{ capture(page: number, alive?: boolean): Shot | null } | null>(null);
// The layout the firmware runs, as it last said.
let running: PageLayout | undefined;

// ---- Its steps ----
// The sweep draws for this long at a time, so a long library never holds up a finger on a slow tablet.
const SWEEP = 12;
// A page whose cards wait for a picture is stood on at most this long, and is then left alone for this long: a camera
// may take its time, and a picture the add-on cannot get must not keep the names on the other pages from rolling.
const HANG_MOST = 6000, HANG_AGAIN = 60000;
// The clock: as often as a name that rolls by needs to be read smoothly, quick while a page is waited on, and one step a
// second when all is still.
const MOVING = 50, QUICK = 100, STILL = 1000;
const calm = useMediaQuery("(prefers-reduced-motion: reduce)");
const pace = ref(STILL);
let page = 0, since = 0, lookedAt = 0, minute = 0, hang = -1, hangSince = 0;
// The pages left alone after their picture did not come, each until when.
const rested = new Map<number, number>();
// The pages to look at for values or pictures that are new, and those whose glass may be; the cards in motion, by their
// keys; the count each card was last copied at, by where it stands, and the number each page's glass was last.
const due = new Set<number>(), glassDue = new Set<number>(), moving = new Set<string>();
const copied = new Map<string, string>(), glasses = new Map<number, number>();
watch(here, () => { copied.clear(); due.clear(); glassDue.clear(); glasses.clear(); rested.clear(); hang = -1; });
const waits = (at: number) => glassDue.has(at) || unsettled().some((item) => pageOf(item.slot) === at);
// A page on which nothing is left to draw but cards that wait for a picture of their own. The firmware fetches the
// pictures of the page on its glass and lets those of other pages wait, so turning between such pages every step would
// leave none of them the time: the glass stands on one of them for this long.
const STAND = 3000;
const lingers = (at: number) => !glassDue.has(at) && unsettled().filter((item) => pageOf(item.slot) === at).every((item) => pending.has(item.key));
// The page that moves, as on the glass: the one pointed at, while somebody is there. A pointer left on a page by someone
// who went to do something else keeps nothing busy.
const AWAY = 30000;
const { idle: away } = useIdle(AWAY);
const living = computed(() => (calm.value || away.value ? "" : faces.pointed));
const lives = (at: number) => Boolean(living.value) && here.value?.pages[at] === living.value;
// One step of the firmware with a page on its glass, and what of it changed. Not `whole`: only the cards that have no
// picture yet. A card that stands without its own picture (`wait`) keeps the one it had, until it was waited for long
// enough (`enough`): then it stands as the glass has it.
function look(at: number, whole: boolean, enough = false): { waiting: boolean } | null {
  // Only what the firmware was handed is read from it: a layout on its way there is another one's cards.
  if (running !== toRaw(here.value?.layout)) return null;
  const shot = preview.value?.capture(at, lives(at));
  if (!shot) return null;
  // How long the glass has been on this page since the look before, a pause (a hidden tab) left out.
  const now = performance.now(), stayed = page === at ? Math.min(now - lookedAt, 1000) : 0;
  lookedAt = now;
  if (page !== at) { page = at; since = now; }
  let waits = false, changed = false;
  for (const item of placed.value) {
    if (pageOf(item.slot) !== at) continue;
    // A plugin's card is its face only when the plugin's own code drew it, not the plain card of a missing plugin.
    const card = shot.cards.find((found) => found.slot === item.slot && (found.plugin || !isPluginTile(item.tile.entity)));
    if (!card || card.w <= 0 || card.h <= 0) { missed.set(item.key, (missed.get(item.key) ?? 0) + 1); continue; }
    if (card.moves) moving.add(item.key); else moving.delete(item.key);
    if (card.wait) {
      waits = true;
      // It keeps the picture it had. Not one that was itself taken while it waited (`spun`): that is a spinner, which
      // goes on turning.
      if (!enough && faces.of(item.key) && !spun.has(item.key)) { held.add(item.key); continue; }
      // No picture of any kind yet. A tile of the draft is taken as the glass has it, at once: its page lives, so
      // its picture follows when it comes and a spinner in it turns. What the library offers is drawn once and kept, so
      // it says that it waits (TileFace) until its picture is there; one that never gets it (a camera that is away, a
      // map without a map yet) stands with its name and is not asked for again: its picture would be a spinner that
      // stands still.
      if (offered(item.key)) {
        const stood = (pending.get(item.key) ?? 0) + stayed;
        pending.set(item.key, stood);
        if (enough || stood >= waitMost()) { missed.set(item.key, MISSES); pending.delete(item.key); faces.lacking.set(item.key, Date.now()); }
        continue;
      }
    }
    const had = drawn(item.key), count = `${item.slot}:${card.n}`;
    if (had && (!whole || copied.get(item.key) === count)) continue;
    faces.take(item.key, shot.frame(), card, shot.cards);
    copied.set(item.key, count); held.delete(item.key); pending.delete(item.key); changed = true;
    if (card.wait) spun.add(item.key); else spun.delete(item.key);
    // What it draws runs on over the page: the two are one picture, taken from one frame.
    if (card.over) glassDue.add(at);
  }
  const id = here.value?.pages[at];
  if (id && glassDue.delete(at)) {
    const looks = shot.glass();
    if (glasses.get(at) !== looks || !faces.pages.has(id)) { changed = true; faces.takePage(id, shot.frame(), shot.cards, blocksOf(doc.document?.pages[at]?.sections?.map((section) => section.placement) ?? [])); }
    glasses.set(at, looks);
  }
  if (id && faces.wholeAsks.has(id) && (changed || !faces.wholes.has(id))) faces.takeWhole(id, shot.frame());
  return { waiting: waits };
}
function everything() { for (const at of pages.value) { due.add(at); if (here.value?.pages[at]) glassDue.add(at); } }
function step() {
  if (!asked.value || failed.value || sight.value === "hidden" || ui.previewOpen || !preview.value || !pages.value.length) return;
  // Everything without a picture, page after page.
  const began = performance.now(), lingering: number[] = [];
  for (const at of pages.value) {
    if (!waits(at)) continue;
    if (lingers(at)) { lingering.push(at); continue; }
    if (!look(at, false)) { if (overtaken()) composeNext(); pace.value = QUICK; return; }
    if (performance.now() - began > SWEEP) { soon.start(); return; }
  }
  // The pages whose cards only wait for their pictures, one at a time: the glass stays on one for a while, then the next.
  if (lingering.length) {
    const on = lingering.includes(page) && performance.now() - since < STAND ? page : lingering[(lingering.indexOf(page) + 1) % lingering.length]!;
    if (!look(on, false)) { if (overtaken()) composeNext(); pace.value = QUICK; return; }
  }
  // Still drawing; cards that only wait for a picture of their own hold nothing up.
  const open = unsettled();
  if (open.some((item) => !waiting(item.key)) || here.value!.pages.some((id, at) => glassDue.has(at) && !faces.pages.has(id))) { pace.value = QUICK; return; }
  // The draft's own pages come before anything else: until the firmware has drawn them it keeps the draft.
  if (!paged()) { pace.value = QUICK; return; }
  // Cards that were not in this layout: the next one, until each has had its turn.
  if (wanted().length) { composeNext(); return; }
  if (open.length) { pace.value = QUICK; return; }
  if (behind() && !rest.isPending.value) rest.start();
  if (here.value!.kind !== "live") return;
  // Another minute is another time on every clock.
  const now = Math.floor(Date.now() / 60000);
  if (now !== minute) { minute = now; everything(); }
  // A page whose card waits for a picture has the glass to itself (`hang`). The firmware fetches a picture for the page
  // on its glass, and only once no page was turned for most of a second (camera_view.h SETTLE_MS): turning to another
  // page at every step for a name that rolls by there, as below, would keep it from ever starting. Until the picture is
  // there or this long has passed; after that the page is left alone for a minute and the cards stand as the glass has
  // them.
  const clock = performance.now();
  if (hang >= 0) {
    const over = clock - hangSince >= HANG_MOST, seen = pages.value.includes(hang) ? look(hang, true, over) : null;
    if (!seen || !seen.waiting || over) { if (seen?.waiting) rested.set(hang, clock + HANG_AGAIN); due.delete(hang); hang = -1; }
    pace.value = QUICK;
    return;
  }
  const hangs = (at: number, seen: { waiting: boolean } | null) => {
    if (!seen?.waiting || (rested.get(at) ?? 0) > clock) return false;
    hang = at; hangSince = clock; pace.value = QUICK;
    return true;
  };
  // The cards in motion that are in sight, as the glass shows them: of the page pointed at, and a spinner wherever it
  // turns, since one that stands still reads as a page that hangs.
  const lively = calm.value ? [] : pages.value.filter((at) => placed.value.some((item) => pageOf(item.slot) === at && moving.has(item.key) && faces.sight.has(item.key)
    && (lives(at) || spun.has(item.key))));
  const drawing = performance.now();
  for (const at of lively) if (hangs(at, look(at, true))) return;
  const spent = performance.now() - drawing;
  // Then the pages that have something new, one at a time. What is in sight goes first.
  const seenOn = (at: number) => placed.value.some((item) => pageOf(item.slot) === at && faces.sight.has(item.key));
  const order = [...due].sort((a, b) => Number(seenOn(b)) - Number(seenOn(a)));
  const at = (due.has(page) && (seenOn(page) || !seenOn(order[0]!))) || !due.size ? (pages.value.includes(page) ? page : pages.value[0]!) : order[0]!;
  if (!lively.includes(at) || due.has(at)) {
    const seen = look(at, true);
    if (hangs(at, seen)) return;
    if (seen) due.delete(at);
  }
  pace.value = lively.length ? paced(spent, MOVING) : due.size ? QUICK : STILL;
}
// A page wanted with its cards (PageGlass `cards`) is looked at once for it.
watch(() => [...faces.wholeAsks.keys()], (ids) => { for (const id of ids) { const at = here.value?.pages.indexOf(id) ?? -1; if (at >= 0 && !faces.wholes.has(id)) due.add(at); } soon.start(); });
// Pointed at another page: that one comes to life at once, and the one left is drawn once more, standing.
watch(living, (_, left) => { const at = here.value?.pages.indexOf(left) ?? -1; if (left && at >= 0) due.add(at); soon.start(); });
const clock = useIntervalFn(step, pace, { immediate: false });
// The Preview stands in front of the pages and runs a firmware of its own (PreviewDialog.vue): this one rests meanwhile.
watch(() => asked.value && sight.value !== "hidden" && !ui.previewOpen, (run) => { if (run) clock.resume(); else clock.pause(); }, { immediate: true });
const soon = useTimeoutFn(step, 1, { immediate: false });
// The firmware has new values. The add-on numbers the tiles of a layout by their place, so the tile it names is the
// one at that rank among the places: its page has something to draw. A whole layout is new on every page.
function synced(changed: number[] | null, layout: PageLayout) {
  running = toRaw(layout);
  faces.trouble = "";
  if (!changed) everything();
  else {
    const slots = placed.value.map((item) => item.slot).sort((a, b) => a - b);
    for (const index of changed) if (slots[index] !== undefined) due.add(pageOf(slots[index]!));
    for (const at of pages.value) if (here.value?.pages[at]) glassDue.add(at);
  }
  soon.start();
}

// What the firmware drew is kept for the next visit, every while and when the page is left.
useIntervalFn(() => void faces.remember(), 20000);
watch(sight, (now) => { if (now === "hidden") void faces.remember(true); });
// A firmware that cannot draw: nobody is shown a card of an earlier visit as if it were today's.
watch(failed, (now) => { faces.stopped = now; if (now) faces.forget(); });
onBeforeUnmount(() => { faces.stopped = false; faces.trouble = ""; void faces.drawFor(""); });
</script>

<template>
  <div v-if="alive && live && here && loaded !== null && !failed" class="glass-faces" aria-hidden="true">
    <component :is="who.byApp ? AppPreview : FirmwarePreview" ref="preview" :key="`${who.byApp ? 'app:' : ''}${made}:${loaded}`"
      :glass="live"
      :layout="here.layout" :examples="here.examples" :bar-examples="barExamples" manual :quiet="ui.previewOpen" @synced="synced" @refused="refuse" @failed="stopped" />
  </div>
</template>

<style scoped>
/* Never seen: the firmware draws here only to be read. */
.glass-faces { position: absolute; width: 0; height: 0; overflow: hidden; visibility: hidden; pointer-events: none; }
</style>
