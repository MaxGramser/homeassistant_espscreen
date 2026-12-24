// The first time a browser shows a screen nothing of it is drawn yet, and what draws it is still to come in: three
// megabytes, a moment at home and half a minute from away. All there was to see of that was a page full of small spinners,
// which reads as an editor that hangs (people on dev, 2026-12-14). So the first time is said in so many words, once, with how
// far it is (components/FirstDrawing.vue), and the cards stand still meanwhile with their names.
//
// It begins when something is waited for and nothing of it has a picture, drawn now or kept from an earlier visit (which
// takes a moment to look up: until that is known nothing is said), and ends when all of it has one. What comes after (a tile added, a library scrolled on) takes a moment and says so itself.
import { useDocumentVisibility, useTimeoutFn } from "@vueuse/core";
import { defineStore } from "pinia";
import { computed, ref, shallowReactive, watch } from "vue";
import { t } from "../i18n";
import { arrival } from "../model/arrival";
import { useDocumentStore } from "./document";
import { isAhead, useFacesStore } from "./faces";
import { useUiStore } from "./ui";
import { useWhoDrawsStore } from "./who-draws";

// A first time that is over in this time says nothing; one that was said stands at least this long, so it can be read.
const SILENT = 600, READ = 1200;
// Once something is drawn the rest follows in a second or two. What does not (a tile the app refuses) ends it as well.
const LAST = 8000;
// A firmware that does not come at all (a browser that cannot run it, files that never arrive) is said for this long, and then
// it is out of the way: the pages stand with the tiles' names and everything else works on them, while it is tried again.
const SAID = 6000;
// And whatever the reason is, a first time in which nothing at all comes nearer for this long is over too: the app refuses the
// question each time it is asked, or an answer never comes. It stood for hours at a tester's home (2026-12-16).
const QUIET = 20000;
// Why is a sentence or two, and stands long enough to be read.
const TOLD = 15000;
// What of the bar is the files': they are the wait, the drawing is quick.
const FILES = 0.9;

export const useFirstDrawingStore = defineStore("first-drawing", () => {
  const faces = useFacesStore(), doc = useDocumentStore(), who = useWhoDrawsStore(), ui = useUiStore();
  // The screens of the overview that have their picture, or have none kept and wait to be drawn (ScreenPicture.vue).
  const screens = shallowReactive(new Map<symbol, boolean>());
  /** A screen's picture that is waited for, by who shows it; `null` once nobody does. */
  function screen(id: symbol, drawn: boolean | null) { if (drawn === null) screens.delete(id); else screens.set(id, drawn); }

  // The open screen's pages and the tiles on them, or the overview's screens.
  const what = computed<"tiles" | "screens">(() => (faces.glass ? "tiles" : "screens"));
  const count = computed(() => {
    if (what.value === "screens") return { total: screens.size, done: [...screens.values()].filter(Boolean).length };
    const tiles = [...faces.asks.values()].filter((ask) => ask.tile.id && !isAhead(ask)), pages = doc.document?.pages ?? [];
    return { total: tiles.length + pages.length,
      done: tiles.filter((ask) => faces.faces.has(ask.key) || faces.lacking.has(ask.key)).length + pages.filter((page) => faces.pages.has(page.id)).length };
  });

  // The pictures of an earlier visit are still being looked up. `looks` moves when one that was read is there.
  const looking = computed(() => what.value === "tiles" && (faces.looks, !faces.localRead || [...faces.asks.keys()].some((key) => faces.reading.has(key))));

  // Whether the files are still coming in, and how far all of it is: never back, whatever is asked for on the way. Where the
  // app draws (stores/who-draws.ts) this browser waits for no file, and the app fetches what it needs once in its life.
  const preparing = computed(() => who.byApp && who.preparing !== null);
  const fetching = computed(() => (who.byApp ? preparing.value : arrival.whole === 0 || arrival.got < arrival.whole));
  const share = computed(() => {
    const { total, done } = count.value;
    if (who.byApp) return Math.max(FILES * (who.preparing ?? 0) / 100, total ? done / total : 0);
    const files = arrival.whole ? arrival.got / arrival.whole : 0;
    return FILES * files + (files < 1 || !total ? 0 : (1 - FILES) * done / total);
  });

  const busy = ref(false), shown = ref(false), part = ref(0);
  let since = 0;
  const say = useTimeoutFn(() => { shown.value = true; since = Date.now(); }, SILENT, { immediate: false });
  const hide = useTimeoutFn(() => { shown.value = false; }, () => Math.max(0, READ - (Date.now() - since)), { immediate: false });
  const last = useTimeoutFn(end, LAST, { immediate: false });
  // Nothing is drawn here for now: the cards stand with their names and wait for nothing.
  const without = ref(false);
  function begin() { busy.value = true; part.value = share.value; hide.stop(); if (!shown.value) say.start(); }
  function end() { if (!busy.value) return; busy.value = false; say.stop(); last.stop(); part.value = 1; if (shown.value) hide.start(); }
  watch([what, count, looking], ([now, { total, done }, unsure], before) => {
    // Another place to look at is another first time.
    if (done || (before[0] !== undefined && before[0] !== now)) without.value = false;
    if (before[0] !== undefined && before[0] !== now) { end(); hide.stop(); shown.value = false; }
    if (!busy.value) { if (total && !done && !unsure && !without.value) begin(); return; }
    if (!total || done >= total) end();
    else if (done && !last.isPending.value) last.start();
  }, { immediate: true });

  watch(share, (now) => { if (busy.value) part.value = Math.max(part.value, now); });
  const percent = computed(() => Math.round(100 * part.value));
  // The firmware ended, or its files did not come: it is tried again by itself (GlassFaces.vue).
  const stuck = computed(() => busy.value && what.value === "tiles" && faces.stopped);
  watch(() => faces.stopped, () => { part.value = 0; });
  // Counted over the tries: each of them says for a moment that it is not stuck.
  const said = useTimeoutFn(giveUp, SAID, { immediate: false });
  watch(stuck, (now) => { if (now && !said.isPending.value) said.start(); });
  watch(busy, (now) => { if (!now) said.stop(); });
  // Out of the way, and why is said once: the person goes on with the tiles' names, and it is tried again behind them.
  function giveUp() {
    without.value = true; end();
    ui.toast(t("editor.first_drawing.without", { reason: faces.trouble || t("editor.api.no_answer") }), undefined, TOLD);
  }
  // Nothing is drawn in a hidden tab or behind the Preview (GlassFaces.vue), so that time does not count. The overview's
  // screens each end by themselves (ScreenPicture.vue).
  const sight = useDocumentVisibility();
  const quiet = useTimeoutFn(giveUp, QUIET, { immediate: false });
  watch([() => busy.value && what.value === "tiles" && sight.value !== "hidden" && !ui.previewOpen, () => arrival.got, () => who.preparing, () => count.value.done],
    ([waits]) => { if (waits) quiet.start(); else quiet.stop(); });

  return { busy, shown, what, count, fetching, preparing, percent, stuck, without, screen };
});
