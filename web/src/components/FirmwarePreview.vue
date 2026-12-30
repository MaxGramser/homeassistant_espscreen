<script setup lang="ts">
// The shared firmware and LVGL in WebAssembly, fed the same packets a screen gets: a screen as it would show a layout, to
// be looked at. It draws the first page at a few frames a second, as often as its cards move (the home page's
// thumbnails). `manual` draws nothing by itself: its owner lets the firmware take a step and asks for a page's cards and
// the page around them as the firmware drew them (capture), which is how the editor shows everything of a screen
// (GlassFaces.vue, LayoutPictures.vue). The plugins a screen runs draw their own tiles in it: their code is loaded into
// the firmware (stores/plugin-code.ts). `walk`: somebody walks through it, with a finger on the glass and every window a tap
// opens (composables/useWalk.ts, PreviewDialog.vue). Without it no finger touches this glass and nothing reaches Home Assistant.
import { useDocumentVisibility, useMediaQuery, useRafFn, useTimeoutFn } from "@vueuse/core";
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import type { FirmwarePreviewModule } from "../wasm/firmware_preview.js";
import { loadFirmware, startPlugins } from "../wasm/load";
import { openSession, settingsOf, type Session } from "../wasm/session";
import { t } from "../i18n";
import { api, send } from "../api";
import type { Glass } from "../composables/useScreenGlass";
import { useWalk, type Walk } from "../composables/useWalk";
import type { PageLayout } from "../types";
import CanvasPicture from "./CanvasPicture.vue";
import { useInventoryStore } from "../stores/inventory";
import { useDocumentStore } from "../stores/document";
import { usePluginCodeStore } from "../stores/plugin-code";
import { PREVIEW_NUMBER } from "../wasm/plugin-abi";
import type { GlassCard, Shot } from "../stores/faces";
import { paced } from "../model/pace";
import { letGo } from "../model/canvas-room";
import { cut } from "../model/pixels";
import { pictureLine, turnOf } from "../model/turns";
import { within } from "../model/within";
import { allTiles } from "../model/page-tiles";

const inv = useInventoryStore();
const doc = useDocumentStore();
const code = usePluginCodeStore();

const props = withDefaults(defineProps<{
  // What it draws on and with (composables/useScreenGlass.ts). Another board, size, grid or set of inks or plugins is
  // another firmware: its owner keys the preview by them.
  glass: Glass;
  layout?: PageLayout | null;
  // Its owner draws: no frames of its own, only what capture() is asked for.
  manual?: boolean;
  // The slots of the layout whose tile is shown with its type's own example (a plugin's example of its tile) instead
  // of what it reads now: a tile that is on no page yet has nothing of its own to show.
  examples?: number[];
  // The plugins' items in the top bars that are shown by their plugin's example, by their key: this preview does not
  // have the plugin's code, and without it nothing would stand there (stores/topbar.ts stoodIn).
  barExamples?: string[];
  walk?: Walk;
  // Something stands in front of it (the Preview over the pages): it rests as in a hidden tab.
  quiet?: boolean;
}>(), { manual: false, quiet: false });
// `synced`: the firmware has the layout (the one handed along) and its values as they are now. `changed`: the tiles (their indexes in the
// layout) whose values came in new this time, or null when the whole layout did.
// `ready`: its first frame of the layout, with the canvas it keeps drawing on; `rested`: asked each second, no card of
// the page waits for a picture.
// `refused`: the tiles of a layout of cards (`manual`) the add-on takes in no layout, by their slots, each with why: the
// firmware keeps what it had until its owner hands it a layout without them.
// `failed` says with `final` whether that was the end: a refresh the add-on refused or did not answer is asked again
// by itself ten seconds on (final false), a firmware that did not load or that threw in a frame goes no further.
// `held`: a tap that would have done something at home, and may not (Walk); `refusal`: one Home Assistant refused, and why.
const emit = defineEmits<{ held: []; refusal: [message: string]; ready: [picture: HTMLCanvasElement]; rested: []; failed: [message: string, final: boolean]; synced: [changed: number[] | null, layout: PageLayout];
  refused: [slots: Record<number, string>] }>();
// What it shows by itself: the glass's own pixels, scaled to its place with care (CanvasPicture.vue).
const picture = document.createElement("canvas");
const error = ref("");
let module: FirmwarePreviewModule | null = null;
let disposed = false, generation = 0, synced = false, ready = false;
let lastLayout = "", lastMessages = new Map<string, string>();
let session: Session | null = null;
let events: EventSource | null = null;
let fetchingImage = false;
let lastDraw = 0;
// Every page but the one on the glass, on the largest board (page_protocol.h MAX_PAGES).
const KEPT_PAGES = 31;
// The draft changed and the firmware does not have it yet, or is being handed it now: what it shows is the layout
// before, so capture() gives nothing until it is in.
let behind = false, receiving = 0;
// The layout the firmware was last handed.
let handed: PageLayout | null | undefined;
const downloads = new AbortController();
// Four frames a second for a clock and the states coming in; as many as a name that rolls by takes while one does, which
// the firmware is asked once a second.
const CALM_FRAME = 250, MOVING_FRAME = 50, ASK_MOVES = 1000;
let frame = CALM_FRAME, askedMoves = 0, spent = 0;
const drawn = ref(0);
// A draft that changes with every key typed (a tile's name, a title) goes to the add-on once the typing pauses this long.
const LAYOUT_PAUSE = 200;
// The app answers a layout in a fraction of a second, a few seconds when it is busy; past this it will not.
const LAYOUT_WAIT = 20000;
// The preview behind the editor is handed only what is new, and somebody is looking at the place it goes: next to at once.
const MANUAL_PAUSE = 25;

const layout = () => props.layout === undefined ? doc.document : props.layout;
// The states again every ten seconds after the last time (a fallback for the live stream), soon after the stream says
// something changed, and once typing pauses; every wait goes with the preview.
// The preview behind the editor holds every card it shows, the library's too, and in a home some sensor always changes:
// it takes new values at most this often, so an editor left open is no work for the add-on on a small computer.
const MANUAL_PACE = 5000;
let receivedAt = -Infinity;
// A hidden tab asks nothing, and lets go of its stream (stores/inventory.ts says why): its values are asked for once the
// tab is shown again.
const seen = useDocumentVisibility();
const awake = computed(() => seen.value !== "hidden" && !props.quiet);
let due = false;
// A layout on its way brings the values of its moment along: asking for values meanwhile would throw its answer away
// and start over, and in a home where some sensor always changes a slow add-on would never get a layout through.
const whenInSight = () => { if (receiving) return; if (!awake.value) due = true; else receive(); };
watch(awake, (now) => {
  listen();
  if (!now) due = true;
  else if (due) { due = false; receive(); }
});
const refreshLater = useTimeoutFn(whenInSight, 10000, { immediate: false });
const refreshSoon = useTimeoutFn(whenInSight, () => Math.max(100, (props.manual ? MANUAL_PACE : 0) - (performance.now() - receivedAt)), { immediate: false });
const layoutPause = useTimeoutFn(() => receive(), () => (props.manual ? MANUAL_PAUSE : LAYOUT_PAUSE), { immediate: false });
// Which items stand by their example is known once the plugins are in, and changes with them: the bars anew.
watch(() => (props.barExamples ?? []).join(), () => { if (synced) layoutPause.start(); });
// One frame each time the browser draws. Its owner takes it away once it is out of sight (ScreenPicture.vue).
const frames = useRafFn(draw, { immediate: false });
const calm = useMediaQuery("(prefers-reduced-motion: reduce)");
// The screens' language, in which ESP Screens builds them and writes the words it sends (Settings -> Language & region).
const language = () => inv.inventory.language?.effective || "en";

// The language and the look of the screen, as its own firmware draws them (a build from before has neither export).
// Each only when it changes: a new language draws every card again.
function speak() {
  if (module && !disposed && "_preview_language" in module) module.ccall("preview_language", "number", ["string"], [language()]);
}
function shade() {
  if (module && !disposed) module._preview_dark?.(props.glass.dark ? 1 : 0);
}

// The settings the glass is drawn with; a screen that is walked through has its own settings page (useWalk).
function settings() {
  if (props.walk) { walking.settings(); return; }
  if (!module?._preview_settings || disposed) return;
  module.ccall("preview_settings", null, ["string"], [JSON.stringify({ name: layout()?.title || "", firmware: "", online: true, values: settingsOf(props.glass.values) })]);
}

// How far the firmware's clock is before the page's (capture): never back, so nothing it counts with goes backwards.
let ahead = 0;
function time() {
  const now = new Date();
  module?._preview_time(Math.floor(performance.now() + ahead), Math.floor(now.getTime() / 1000), -now.getTimezoneOffset() * 60);
}

function fail(message: string, last = false) {
  error.value = message;
  emit("failed", message, last);
}

const shapeOf = () => ({ width: props.glass.width, height: props.glass.height, columns: props.glass.columns, rows: props.glass.rows, ...(props.glass.board ? { board: props.glass.board } : {}) });

async function receive() {
  const document = layout();
  if (!module || disposed || !document) return;
  const revision = ++generation;
  refreshLater.stop();
  // New values alone are no reason to hold the picture back: the firmware shows what it has until they are in.
  const fresh = document !== handed;
  receiving += fresh ? 1 : 0; receivedAt = performance.now();
  // An app that went away under the page (a restart) may never answer: the layout is given up and asked for again,
  // or nothing would be drawn, nor asked, for as long as the page stands (model/within.ts).
  const wait = within(LAYOUT_WAIT, downloads.signal);
  try {
    const result = await send<{ refused?: Record<number, string>; revision: string; follows?: string[]; configuration: Record<string, unknown>[]; values: Record<string, unknown>[] }>("firmware-preview", "POST", {
      shape: shapeOf(),
      layout: document,
      ...(props.manual ? { cards: true } : {}),
      ...(props.examples?.length ? { examples: props.examples } : {}),
      ...(props.barExamples?.length ? { bar_examples: props.barExamples } : {}),
      // The plugins whose own code runs here: their entities hold what the screen's hold (docs/EMULATOR_ARCHITECTURE.md,
      // "What a plugin is wired to").
      ...(module.plugins?.length ? { plugins: { screen: props.glass.pluginsOf.id, abi: PREVIEW_NUMBER, ids: module.plugins.map((plugin) => plugin.id) } } : {}),
    }, { signal: wait.signal });
    if (disposed || revision !== generation) return;
    handed = document;
    if (result.refused) { behind = true; emit("refused", result.refused); return; }
    time();
    const whole = result.revision !== lastLayout || !session, changed: number[] = [];
    let told = false;
    if (whole) {
      session = openSession(module);
      // Its owner turns from page to page all the time: a page out of sight keeps its cards, their pictures and where a
      // rolling name is, as on a board with PSRAM. Only from the layout on, which else is built under its own screen.
      if (props.manual) module._preview_keep_pages?.(0);
      for (const packet of result.configuration) session.deliver(packet, result.revision);
      lastLayout = result.revision; lastMessages.clear(); owed = SETTLE;
      if (!props.manual) { visits = visitsOf(document); if (!visits.length) start(document); }
    }
    for (const packet of result.values) {
      const text = JSON.stringify(packet), key = `${packet.op}:${packet.i ?? packet.p ?? ''}:${(packet.m as { at?: number } | undefined)?.at ?? ''}`;
      if (lastMessages.get(key) === text) continue;
      session!.deliver(packet, result.revision);
      lastMessages.set(key, text);
      if (typeof packet.i === 'number') changed.push(packet.i);
      // What a plugin's own entities hold is read by its cards wherever they stand: every page is looked at again.
      if (packet.op === 'plugin') told = true;
    }
    follow(result.follows ?? []);
    session!.deliver({ op: 'ping' }, result.revision);
    if (whole && props.manual) module._preview_keep_pages?.(KEPT_PAGES);
    // The firmware has this layout now; one it did not take (refused, or the add-on away) leaves it behind.
    if (document === layout()) behind = false;
    error.value = "";
    synced = true;
    emit("synced", whole || told ? null : changed, document);
  } catch (e) {
    if (!disposed && revision === generation) fail(e instanceof Error ? e.message : String(e));
  } finally {
    wait.done();
    receiving -= fresh ? 1 : 0;
    if (!disposed && revision === generation) refreshLater.start();
  }
}

// One step of the firmware: its clock, its frame, and what it asked for meanwhile on its way. Whether anything on the
// glass was drawn anew.
function step(): boolean {
  if (!module) return false;
  time();
  const drew = module._preview_render();
  answerActions();
  if (props.walk) void walking.change();
  void fetchImages();
  return drew !== 0;
}
// The glass as the firmware has it now: its pixels where it keeps them, so taking a card costs no copy of the rest.
function frameNow(): ImageData {
  const { width, height } = props.glass;
  return new ImageData(new Uint8ClampedArray(module!.HEAPU8.buffer as ArrayBuffer, module!._preview_frame(), width * height * 4), width, height);
}
function paint() {
  if (!module) return;
  if (step() || !drawn.value) { cut(frameNow(), { x: 0, y: 0, w: props.glass.width, h: props.glass.height }, picture); drawn.value += 1; }
  if (synced && !ready) { ready = true; emit("ready", picture); }
}

// A plugin's item in the top bar may say what its tile on another page read: the screen had that page on its glass once. A
// preview that stands on the home page goes by such a page first, for as long as the plugin waits for its answer, and
// shows nothing of it.
const VISIT_MOST = 5000;
let visits: number[] = [], visitSince = 0;
const homeOf = (document: PageLayout) => Math.max(0, document.pages.findIndex((page) => page.id === document.homePageId));
// The page it opens on: the home page, as a screen does, or the one somebody starts walking from.
const firstOf = (document: PageLayout) => { const at = document.pages.findIndex((page) => page.id === props.walk?.page); return at < 0 ? homeOf(document) : at; };
function start(document: PageLayout) { if (props.walk && module?._preview_show && module._preview_page() !== firstOf(document)) module._preview_show(firstOf(document)); }
function visitsOf(document: PageLayout): number[] {
  const home = homeOf(document), holds = (page: PageLayout["pages"][number] | undefined, plugin: string) =>
    Boolean(page) && allTiles(page!).some((tile) => tile.content.kind === "plugin" && tile.content.plugin === plugin);
  const plugins = new Set((document.pages[home]?.topbar.trailing ?? []).flatMap((item) => (item.type === "plugin" && /^plugin:(\w+)\./.exec(item.item ?? "")?.[1]) || []));
  return [...new Set([...plugins].filter((plugin) => !holds(document.pages[home], plugin))
    .map((plugin) => document.pages.findIndex((page) => holds(page, plugin))).filter((at) => at >= 0))];
}
/** Whether a page is being gone by: nothing is shown meanwhile. */
function visiting(): boolean {
  if (!visits.length || !module?._preview_show) return false;
  const at = visits[0]!;
  if (module._preview_page() !== at) { module._preview_show(at); visitSince = performance.now(); step(); }
  step();
  if (questions && performance.now() - visitSince < VISIT_MOST) return true;
  visits.shift();
  if (!visits.length) module._preview_show(firstOf(layout()!));
  return visits.length > 0;
}

function draw() {
  if (!module || disposed) return;
  try {
    const now = performance.now();
    // Under a finger as often as the browser draws, else no oftener than its cards ask for.
    if (props.walk ? now - lastDraw < spent : now - lastDraw < paced(spent, frame)) return;
    lastDraw = now;
    if (visiting()) return;
    paint();
    spent = performance.now() - now;
    if (now - askedMoves >= ASK_MOVES) {
      askedMoves = now;
      const cards = JSON.parse(module.ccall("preview_cards", "string", [], [])) as GlassCard[];
      frame = !calm.value && cards.some((card) => card.moves) ? MOVING_FRAME : CALM_FRAME;
      // The page stands as it will: no card waits for a picture any more, and no plugin for an answer (its item in the
      // top bar may be all it shows here). An owner that wants one picture takes it now.
      if (ready && !questions && !cards.some((card) => card.wait)) emit("rested");
    }
  } catch (e) {
    frames.pause();
    fail(t("editor.preview.stopped", { message: e instanceof Error ? e.message : String(e) }), true);
  }
}

// A step of the firmware with `page` on its glass, and that page's cards as it draws them now (preview_cards: each
// card's slot in the layout, its box, its corners, whether a plugin's own code drew it, and a count that moved when its
// pixels changed), and its glass to cut what changed from. Null until the layout is in, or when the firmware has no such page.
// `glass()`: the page around its cards as one number (preview_glass), another when it looks different. `alive`: its names
// roll by, as on the glass; else they stand at their beginning, so a picture never begins in the middle of one.
const SETTLE = 1200, SETTLE_STEP = 100;
let owed = SETTLE;
/** Whether the firmware waits for an answer: a picture's place, a picture, a plugin's question. */
const out = () => pictures > 0 || questions > 0 || fetchingImage;
function capture(page: number, alive = false): Shot | null {
  if (!module || disposed || !synced || behind || receiving || !module._preview_show || error.value) return null;
  try {
    const turned = module._preview_page() !== page;
    if (turned) {
      // Nobody watches the page turn here: it comes standing, also one that lives, or its picture would be taken with
      // the Dock still on its way from the page before.
      module._preview_still?.(1);
      if (!module._preview_show(page)) return null;
      // It is made in this pass, and drawn as its cards asked in the next.
      step();
    }
    module._preview_still?.(alive ? 0 : 1);
    step();
    let cards = JSON.parse(module.ccall("preview_cards", "string", [], [])) as GlassCard[];
    // A card that waits for its picture: the firmware asks for one only once its page stood still for most of a second
    // (camera_view.h SETTLE_MS), since on a screen a page may be on its way past. Here nobody turns it, so it is handed
    // that second instead of being waited for, until it asks: each time it comes to stand, and again for every answer that
    // came in (`owed`). Never while something is out, which comes in the house's own time.
    if (turned) owed = SETTLE;
    else if (!alive && owed > 0 && !out() && cards.some((card) => card.wait)) {
      for (; owed > 0 && !out(); owed -= SETTLE_STEP) { ahead += SETTLE_STEP; step(); }
      cards = JSON.parse(module.ccall("preview_cards", "string", [], [])) as GlassCard[];
    }
    if (questions) for (const card of cards) card.wait ||= card.plugin;
    return { cards, glass: () => module?._preview_glass?.() ?? 0, frame: frameNow };
  } catch (e) {
    fail(t("editor.preview.stopped", { message: e instanceof Error ? e.message : String(e) }), true);
    return null;
  }
}
defineExpose({ capture });

// The finger on the glass and what its taps ask for (useWalk).
const walking = useWalk({
  walk: () => props.walk, screen: () => props.glass.pluginsOf, module: () => (disposed ? null : module), size: () => props.glass, awake: () => awake.value,
  title: () => layout()?.title || "", time, question: () => ({ shape: shapeOf(), revision: lastLayout }),
  tell: (message, revision) => { if (session && revision === lastLayout) session.deliver(message, revision); },
  again: (all) => { if (all) lastMessages.clear(); void receive(); },
  held: () => emit("held"), failed: (message) => emit("refusal", message),
});

// What the firmware asks of Home Assistant: its pictures are fetched, what a tap asks for is the walk's, and anything else
// (nothing can be pressed on a glass that is only looked at) is said not to have happened.
function answerActions() {
  while (module && !disposed) {
    const encoded = module.ccall("preview_next_action", "string", [], []);
    if (!encoded) return;
    const request = JSON.parse(encoded);
    if (request.event && request.service === "esphome.screen_camera") void requestImage(request);
    else if (request.event && request.service === "esphome.screen_plugin") void answerPlugin(request.data ?? {});
    else if (props.walk) walking.tapped(request);
    else module.ccall("preview_action_response", null, ["number", "number", "string"], [request.call_id, 0, ""]);
  }
}

// A plugin's code asks the app something (tessera::send: a fetch of its own, a calendar's events), as it does on the screen,
// and gets the same answer, as long as the question only reads. An answer for a firmware that went, or that the app does
// not give, is simply not there: the plugin asks again as it does on a screen that lost its app.
// While a question is out, the plugins' cards wait for their own (capture), as one that waits for its picture does: what
// is kept of a card is its answer, not the moment before it.
let questions = 0;
async function answerPlugin(data: Record<string, string>) {
  questions += 1;
  const wait = within(LAYOUT_WAIT, downloads.signal);
  try {
    const answer = await send<Record<string, unknown>>("firmware-preview/ask", "POST",
      { screen: props.glass.pluginsOf.id, plugin: data.plugin, body: JSON.parse(data.body ?? "{}"),
        ...(props.examples?.length ? { example: true } : {}) }, { signal: wait.signal });
    if (disposed || !module || !session || !handed) return;
    time();
    session.deliver(answer, lastLayout);
    owed = SETTLE;
    emit("synced", null, handed);
  } catch { /* not answered */ } finally { wait.done(); questions -= 1; }
}

// A picture the add-on does not answer for, or whose pixels do not come, is given up after this long: the firmware asks
// again by itself. Without it one answer that never comes kept its turn in the line, or the one download at a time,
// for good, and no card after it ever got its picture.
const PICTURE_WAIT = 12000;
const inTime = () => within(PICTURE_WAIT, downloads.signal);
// The pictures the firmware asked for that the add-on has not answered yet.
let pictures = 0;
async function requestImage(request: Record<string, unknown>) {
  pictures += 1;
  try { await askImage(request); } finally { pictures -= 1; }
}
async function askImage(request: Record<string, unknown>) {
  // In line with the other pictures (pictureLine). A layout that moved on meanwhile asks for its own: the picture of
  // the one before is not fetched for nothing.
  const asked = lastLayout, give = await turnOf(pictureLine), wait = inTime();
  try {
    if (disposed || asked !== lastLayout) return;
    const packet = await send<Record<string, unknown>>('firmware-preview/image', 'POST', {
      request, shape: { width: props.glass.width, height: props.glass.height, dpi: props.glass.dpi, ...(props.glass.inks ? { inks: props.glass.inks } : {}) },
    }, { signal: wait.signal });
    // The real decoder also guards the image view counter. Keep an old
    // layout/session response out of the current protocol sequence.
    if (!disposed && module && session && packet.session === session.id && packet.rev === lastLayout) {
      time();
      session.deliver(packet, lastLayout);
      owed = SETTLE;
    }
  } catch { /* Firmware image timeouts keep the placeholder and retry. */ } finally { wait.done(); give(); }
}

async function fetchImages() {
  if (fetchingImage || !module || disposed) return;
  fetchingImage = true;
  try {
    while (!disposed && module) {
      const encoded = module.ccall('preview_next_image', 'string', [], []);
      if (!encoded) break;
      const request = JSON.parse(encoded);
      const wait = inTime();
      try {
        const path = /^http:\/\/firmware-preview\.invalid\/([A-Za-z0-9_-]{16,64}\.bmp)$/.exec(request.url);
        if (!path) throw new Error('Invalid preview image link');
        const response = await api(`firmware-preview/images/${path[1]}`, { signal: wait.signal });
        const bytes = new Uint8Array(await response.arrayBuffer());
        if (disposed || !module) break;
        const buffer = module._preview_image_buffer(request.id, bytes.length);
        if (buffer) {
          module.HEAPU8.set(bytes, buffer);
          time(); module._preview_image_ready(request.id, 1); owed = SETTLE;
        } else module._preview_image_ready(request.id, 0);
      } catch {
        if (!disposed && module) { time(); module._preview_image_ready(request.id, 0); }
      } finally { wait.done(); }
    }
  } finally { fetchingImage = false; }
}

function refreshLiveState() {
  // Counted from the last values, not from the last change: changes one after another must not put it off for ever.
  if (!refreshSoon.isPending.value) refreshSoon.start();
}

function entityQuery() {
  const entities = new Set<string>();
  for (const page of layout()?.pages ?? []) {
    for (const tile of allTiles(page)) {
      if (tile.content.kind === 'entity') entities.add(tile.content.entityId);
      // A plugin's tile of an entity follows that entity too.
      else if (tile.content.kind === 'plugin' && tile.content.entityId) entities.add(tile.content.entityId);
    }
    for (const section of page.sections ?? []) if (section.summary) entities.add(section.summary);
    for (const item of page.topbar.trailing) if (item.entity) entities.add(item.entity);
  }
  for (const entity of followed) entities.add(entity);
  return [...entities].sort().map(entity => `entity=${encodeURIComponent(entity)}`).join('&');
}

// What the plugins' own entities come from, as the app names them: a change of one of them is new values too.
let followed: string[] = [];
function follow(entities: string[]) {
  if (entities.join() === followed.join()) return;
  followed = entities;
  listen();
}

function listen() {
  events?.close(); events = null;
  const query = entityQuery();
  // The overview's thumbnails take the ten-second refresh instead of a stream of their own: a browser keeps six
  // connections to one host over plain http, and an overview of six screens would hold them all. The one preview behind
  // the editor (`manual`) is a single connection, and follows its entities as they change, and so is the one somebody
  // walks through, which the one behind it makes way for (`quiet`).
  if (!module || disposed || !query || !(props.manual || props.walk) || !awake.value || typeof EventSource === 'undefined') return;
  const stream = new EventSource(`api/firmware-preview/events?${query}`);
  events = stream;
  stream.onmessage = () => { if (events === stream) refreshLiveState(); };
  // EventSource reconnects itself. The normal ten-second refresh remains a fallback.
}

onMounted(async () => {
  try {
    // The plugins' code is waited for (stores/plugin-code.ts). A preview that left meanwhile makes no firmware: the
    // overview's previews do when the page opens on a screen, and each firmware is the whole binary made anew.
    const plugins = await code.codeFor(props.glass.pluginsOf);
    if (disposed) return;
    const loaded = await loadFirmware(props.glass, plugins);
    if (disposed) return;
    module = loaded;
    // A glass of ink before anything is drawn, as a paper screen knows its inks at its start.
    module._preview_inks?.(props.glass.inks);
    if (!module._preview_init(props.glass.width, props.glass.height, props.glass.dpi, props.glass.columns, props.glass.rows)) {
      throw new Error(t("editor.preview.invalid_shape"));
    }
    // The plugins' own setup(), before the first frame (wasm/load.ts).
    startPlugins(module, language());
    // A board that draws no pictures (the CYD) has no square for an album cover, as on its glass (firmware 0.46.0).
    module._preview_pictures?.(props.glass.pictures ? 1 : 0);
    speak(); shade();
    if (props.walk) walking.start(); else settings();
    await receive();
    listen();
    // The first frame at once, then one each time the browser draws (a failing frame stops them).
    if (props.manual) return;
    // A page that is only looked at is a picture, its names at their beginning; one that is walked through is the screen.
    module._preview_still?.(props.walk ? 0 : 1);
    frames.resume();
    draw();
  } catch (e) { if (!disposed) fail(e instanceof Error ? e.message : String(e), true); }
});
watch(layout, () => { behind = true; layoutPause.start(); }, { deep: true });
watch(language, speak);
watch(() => props.glass.dark, shade);
watch(entityQuery, listen);
watch(() => props.glass.values, settings, { deep: true });
onBeforeUnmount(() => {
  disposed = true; generation++;
  events?.close(); events = null;
  downloads.abort();
  frames.pause();
  module = null;
  letGo(picture);
});
</script>

<template>
  <div v-if="!manual" class="firmware-preview" :class="{ walk }" @pointerdown="walking.contact" @pointermove="walking.contact" @pointerup="walking.contact" @pointercancel="walking.cancel" @lostpointercapture="walking.cancel"
    @contextmenu="(event) => { if (walk) event.preventDefault(); }">
    <CanvasPicture :source="picture" :stamp="drawn" :width="glass.width" :height="glass.height" :aria-label="t('editor.preview.canvas')" role="img" />
  </div>
</template>

<style scoped>
/* A finger that walks through it scrolls no page and selects nothing. */
.firmware-preview.walk { pointer-events: auto; touch-action: none; user-select: none; -webkit-user-select: none; -webkit-touch-callout: none; cursor: pointer; }
</style>
