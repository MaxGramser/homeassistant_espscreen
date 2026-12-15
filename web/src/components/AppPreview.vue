<script setup lang="ts">
// The firmware's drawing made by the app, for a browser that cannot (stores/who-draws.ts, docs/EMULATOR_ARCHITECTURE.md "Who
// draws"). It stands where FirmwarePreview.vue stands and is asked the same: a layout goes to the app (POST
// api/firmware-preview/draw) and comes back as its pages, each a picture with its cards beside it, and `capture` hands them
// on as if the firmware had just drawn them here. `manual` as there; without it the home page alone, for the overview.
//
// What is another than here: the pages stand (names at their beginning, and what a lamp reads comes a little later), and a
// card's own picture (a camera, a cover, a map) is fetched by the app, so a layout that has any is asked for twice: at once
// as it is, and then with its pictures.
import { useDocumentVisibility, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, onMounted, watch } from "vue";
import { send } from "../api";
import type { Glass } from "../composables/useScreenGlass";
import { letGo } from "../model/canvas-room";
import { cut, pixelsOf } from "../model/pixels";
import { profileOf } from "../model/preview";
import { within } from "../model/within";
import type { GlassCard, Shot } from "../stores/faces";
import { useInventoryStore } from "../stores/inventory";
import { PREVIEW_NUMBER, usePluginCodeStore } from "../stores/plugin-code";
import { useWhoDrawsStore } from "../stores/who-draws";
import type { PageLayout } from "../types";
import { settingsOf } from "../wasm/session";

const props = withDefaults(defineProps<{ glass: Glass; layout: PageLayout; examples?: number[]; barExamples?: string[]; manual?: boolean; quiet?: boolean }>(), { manual: false, quiet: false });
const emit = defineEmits<{ ready: [picture: HTMLCanvasElement]; rested: []; failed: [message: string, final: boolean]; synced: [changed: number[] | null, layout: PageLayout];
  refused: [slots: Record<number, string>] }>();
const inv = useInventoryStore(), code = usePluginCodeStore(), who = useWhoDrawsStore();

type Page = { at: number; looks: number; glass: number; cards: GlassCard[]; png?: string };
type Answer = { refused?: Record<number, string>; state?: "preparing" | "unable"; percent?: number; why?: string; pages?: Page[]; waits?: boolean };
// The pages as they last came, and the layout they are of.
let pages: (Omit<Page, "png"> & { frame: ImageData })[] = [], of: PageLayout | null = null, waits = false;
let asking = 0, gone = false;
const downloads = new AbortController();
// The app draws in a fraction of a second; a machine that builds a screen's firmware meanwhile takes longer.
const ANSWER = 45000;
// What the tiles read now, asked for this often; a question that was not answered is asked again after this long; and how far
// the app is with what it fetches.
const FRESH = 15000, AGAIN = 10000, FAR = 1000;
const home = () => Math.max(0, props.layout.pages.findIndex((page) => page.id === props.layout.homePageId));

async function ask(patient = false) {
  const { layout, glass } = props, mine = ++asking, wait = within(ANSWER, downloads.signal), known = of === layout ? pages : [];
  const mineStill = () => !gone && mine === asking;
  later.stop();
  let next = AGAIN, then = patient;
  try {
    const plugins = (await code.codeFor(glass.pluginsOf)).map((plugin) => plugin.id);
    const { width, height, columns, rows, dpi, inks, pictures, dark, board } = glass;
    const answer = await send<Answer>("firmware-preview/draw", "POST", {
      shape: { width, height, columns, rows, ...(board ? { board } : {}) },
      layout,
      ...(props.manual ? { cards: true } : { only: home() }),
      ...(props.examples?.length ? { examples: props.examples } : {}),
      ...(props.barExamples?.length ? { bar_examples: props.barExamples } : {}),
      ...(plugins.length ? { plugins: { screen: glass.pluginsOf.id, abi: PREVIEW_NUMBER, ids: plugins } } : {}),
      glass: { width, height, columns, rows, dpi, inks, pictures, dark, profile: profileOf(glass)?.key },
      language: inv.inventory.language?.effective || "en",
      settings: { name: layout.title || "", values: settingsOf(glass.values) },
      offset: -new Date().getTimezoneOffset() * 60,
      have: layout.pages.map((_, at) => known.find((page) => page.at === at)?.looks ?? 0),
      patient,
    }, { signal: wait.signal });
    if (!mineStill()) return;
    if (answer.state === "preparing") { who.preparing = answer.percent ?? 0; next = FAR; return; }
    if (answer.state === "unable") { emit("failed", `The app cannot draw: ${answer.why ?? "no reason"}`, true); who.appCannot(); return; }
    who.preparing = null;
    if (answer.refused) { emit("refused", answer.refused); return; }
    const came = await Promise.all((answer.pages ?? []).map(async ({ png, ...page }) => ({ ...page, frame: png ? await pixelsOf(png) : known.find((one) => one.at === page.at)!.frame })));
    if (!mineStill()) return;
    pages = came; of = layout; waits = Boolean(answer.waits); next = FRESH; then = waits;
    emit("synced", null, layout);
    show();
    if (waits && !patient) { next = 0; then = true; } else if (!props.manual) { next = -1; emit("rested"); }
  } catch (e) {
    if (mineStill()) emit("failed", e instanceof Error ? e.message : String(e), false);
  } finally {
    wait.done();
    if (mineStill() && next >= 0) { patience = then; pause = next; later.start(); }
  }
}

// The next question: values that are new, the pictures of what stands, or the one that was not answered. Never from a page
// nobody sees.
let patience = false, due = false, pause = FRESH;
const seen = useDocumentVisibility();
const awake = computed(() => seen.value !== "hidden" && !props.quiet);
const later = useTimeoutFn(() => { if (awake.value) void ask(patience); else due = true; }, () => pause, { immediate: false });
watch(awake, (now) => { if (now && due) { due = false; void ask(patience); } });
// A draft that changes goes once the hand rests for a moment, as the firmware of this browser gets it.
const PAUSE = 25;
const soon = useTimeoutFn(() => ask(), PAUSE, { immediate: false });
watch(() => props.layout, () => soon.start());
watch(() => JSON.stringify([props.glass.dark, props.glass.values, inv.inventory.language?.effective, props.barExamples ?? []]), () => soon.start());
onMounted(() => ask());

// The home page on a canvas of its own, for who shows it as a picture.
const picture = document.createElement("canvas");
let readied = false;
function show() {
  const page = pages[0];
  if (props.manual || !page) return;
  cut(page.frame, { x: 0, y: 0, w: page.frame.width, h: page.frame.height }, picture);
  if (!readied) { readied = true; emit("ready", picture); }
}
/** A page of the layout as the app drew it, and its cards; null until it came. Nothing moves in a picture. */
function capture(page: number): Shot | null {
  const shown = of === props.layout ? pages.find((one) => one.at === page) : undefined;
  return shown ? { cards: shown.cards, glass: () => shown.glass, frame: () => shown.frame } : null;
}
defineExpose({ capture });
onBeforeUnmount(() => { gone = true; asking += 1; downloads.abort(); who.preparing = null; pages = []; letGo(picture); });
</script>

<template><span class="app-preview" hidden></span></template>
