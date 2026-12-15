// Cards as the firmware drew them (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"). The editor draws its
// own mockup of every card, from the firmware's numbers; a card it cannot draw well enough that way is shown as the
// editor's firmware preview drew it, cut from the firmware's frame. This store is the one road for that: a card is asked
// for by what is drawn (a tile, its cells, the glass), the firmware behind the editor draws what is asked for
// (components/GlassFaces.vue), and whoever asked shows the picture on its own card, which stays the editor's to choose,
// drag, resize and remove.
//
// A face has one key, made from the tile itself and never from where it stands: a tile moved to another cell, a copy of
// it, and the same tile shown in the library ask the same question and share one picture, here and in the browser's
// keeping between visits (model/face-cache.ts). This store knows a tile, a size and a glass. Which tiles take a
// firmware-drawn face is decided in one place, faceOf() in model/faces.ts: every card of a page, the library and the
// inspector is the firmware's own drawing.
import { hold, letGo } from "../model/canvas-room";
import { cut, unfold, without } from "../model/pixels";
import { defineStore } from "pinia";
import { computed, onScopeDispose, ref, shallowReactive, watch, type ComputedRef, type Ref } from "vue";
import { faceOfCanvas, forgetOldFaces, keptFaces, keptKeys, storeFaces, type KeptFace } from "../model/face-cache";
import { faceName, shareable, shareFace, sharedFaces, sharedNames } from "../model/shared-faces";
import type { SectionBlock, Tile } from "../types";

// A card on the firmware's glass (web/wasm/firmware_preview.cpp preview_cards): the tile's index and slot in the layout
// the firmware runs, its box in the frame, its corner radius, whether a plugin's own code drew it, and a count that
// goes up each time its pixels changed.
// `icon` and `name`: the boxes of its icon's circle and its name in the frame, where the card shows them; `parent` and
// `key`: a key of a bedside clock, the index of its clock and its place under the time (docs/EMULATOR_ARCHITECTURE.md,
// "Parts of a card"). `wait`: it stands without its picture, which is on its way; `moves`: something in it is in motion.
type Area = [number, number, number, number];
export type GlassCard = { i: number; slot: number; x: number; y: number; w: number; h: number; r: number; plugin: boolean; n: number;
  icon?: Area; name?: Area; parent?: number; key?: number; wait?: boolean; moves?: boolean };
// A part of a card in the card's own pixels.
export type Box = { x: number; y: number; w: number; h: number };
// The parts of a card the editor answers on: its icon (the way to the icons), its name (the way to the Name field), and a
// bedside clock's keys, each at the place the firmware gave it (a key to open, a place to drop another tile on).
export type FaceParts = { icon?: Box; name?: Box; keys?: { place: number; box: Box }[] };
// One step of a preview with a page on its glass (components/FirmwarePreview.vue capture): its cards, the number the page
// around them looks like, and the glass's pixels (model/pixels.ts), read where the firmware keeps them: good until its
// next step.
export type Shot = { cards: GlassCard[]; glass: () => number; frame: () => ImageData };
// The picture of one card, in the firmware's own pixels, the cells it was drawn for, its parts, and a count that
// goes up each time it was drawn again. `kept`: it is the card of an earlier visit, shown until the firmware has drawn
// it again.
export type Face = { canvas: HTMLCanvasElement; width: number; height: number; columns: number; rows: number; stamp: number; kept: boolean; parts: FaceParts };
// What is asked for: the tile as the screen would get it, the cells it covers, whether it shows its type's own example
// instead of what it reads now (a tile that is on no page yet has nothing of its own to show), and what draws it: a
// word that is another one when the code that draws this kind of card is another (a plugin's version). `keys`: a
// bedside clock's keys, drawn on it.
// `within`: a card of a page with sections (docs/PAGES.md "Sections"), whose cells are lower and narrower than a plain
// page's: the page, the card's place on it and the page's sections, so it is drawn as high as it stands on the glass.
export type Within = { page: string; at: number; sections: SectionBlock[] };
export type FaceAsk = { tile: Tile; columns: number; rows: number; example: boolean; by: string; keys?: Tile[]; within?: Within };
// `count`: how many show it; `ahead`: how many of those only may (a choice in sight, a size a tile can be pulled to),
// drawn when nothing that is shown waits and never followed after.
export type Asked = FaceAsk & { key: string; count: number; ahead: number };
export const isAhead = (ask: Asked) => ask.ahead === ask.count;
// A page as the firmware drew it, around its cards: the top bar, the sections and the page bar, with the places of its
// cards filled in their ground so a card laid over it, or moved, leaves nothing behind. `blocks`: the sections it was
// drawn with, so the editor sees when a section being moved has left its place in the picture.
export type PageGlass = { canvas: HTMLCanvasElement; width: number; height: number; stamp: number; blocks: string };
/** A page with its cards on it. */
export type WholePage = { canvas: HTMLCanvasElement; width: number; height: number; stamp: number };
export const blocksOf = (sections: readonly Pick<SectionBlock, "row" | "column" | "columns" | "rows">[]) =>
  sections.map(({ row, column, columns, rows }) => [row, column, columns, rows].join()).sort().join(";");

// What a page's glass is kept under, where a face has what draws it.
const PAGE = "page";
// Keys in the order they are written, so two tiles with the same options give the same text.
const ordered = (value: unknown): unknown => Array.isArray(value) ? value.map(ordered)
  : value && typeof value === "object" ? Object.fromEntries(Object.keys(value as object).sort().map((key) => [key, ordered((value as Record<string, unknown>)[key])]))
    : value;

/** A face's key: everything the picture depends on, as text, and nothing else. `glass`: what the firmware draws for
 * (GlassFaces.vue). Never the tile's id or its place: those do not change what is drawn, but on a page with sections,
 * where the place and the sections say how high a card is. The key is its own full text,
 * not a short hash of it: it names a picture kept for weeks, and two keys must never meet. */
export function faceKey(glass: string, ask: FaceAsk): string {
  const keys = (ask.keys ?? []).map((key) => [key.key ?? 0, key.entity, key.name || "", ordered(key.options ?? {})]);
  const within = ask.within && { at: ask.within.at, sections: ask.within.sections.map(({ row, column, columns, rows, contrast, contrastTiles }) => [row, column, columns, rows, contrast ? 1 : 0, contrastTiles ? 1 : 0]) };
  return JSON.stringify([glass, ask.by, ask.tile.entity, ask.columns, ask.rows, ask.example, ask.tile.name || "", ordered(ask.tile.options ?? {}),
    ...(keys.length ? [keys] : []), ...(within ? [within] : [])]);
}

/** What a face looks like at rest, as text: its key but for whether its words roll by. The library holds them still, so
 * the tile put on a page from it has another key and the same card. */
function restKey(glass: string, ask: FaceAsk): string {
  const { name_scroll: _name, sub_scroll: _sub, ...options } = ask.tile.options ?? {};
  return faceKey(glass, { ...ask, tile: { ...ask.tile, options } });
}

/** A card's parts in its own pixels, from the boxes the firmware gave in its frame. */
export function partsOf(card: GlassCard, all: GlassCard[]): FaceParts {
  const box = (area: Area | undefined): Box | undefined => {
    if (!area) return undefined;
    const x = Math.max(0, area[0] - card.x), y = Math.max(0, area[1] - card.y);
    const w = Math.min(card.w, area[0] + area[2] - card.x) - x, h = Math.min(card.h, area[1] + area[3] - card.y) - y;
    return w > 0 && h > 0 ? { x, y, w, h } : undefined;
  };
  const keys = all.filter((other) => other.parent === card.i && other.key !== undefined)
    .map((other) => ({ place: other.key!, box: box([other.x, other.y, other.w, other.h]) }))
    .filter((key): key is { place: number; box: Box } => Boolean(key.box)).sort((a, b) => a.place - b.place);
  const parts: FaceParts = {};
  const icon = box(card.icon), name = box(card.name);
  if (icon) parts.icon = icon;
  if (name) parts.name = name;
  if (keys.length) parts.keys = keys;
  return parts;
}

const whole = (frame: ImageData) => ({ x: 0, y: 0, w: frame.width, h: frame.height });

export const useFacesStore = defineStore("faces", () => {
  // What the firmware behind the editor draws for now: "" while there is none (a glass the preview cannot draw).
  const glass = ref("");
  // The firmware ended, or never came, and is started again after a while (GlassFaces.vue): nothing is drawn meanwhile.
  const stopped = ref(false);
  const faces = shallowReactive(new Map<string, Face>());
  // What is asked for now, each with how many ask for it.
  const asks = shallowReactive(new Map<string, Asked>());
  // The faces the firmware drew since they were last put in the browser's keeping.
  const drawn = new Set<string>();
  // The draft's pages as the firmware drew them, by the page's id.
  const pages = shallowReactive(new Map<string, PageGlass>());
  // The faces in sight (a card scrolled out of it need not move) and those near it, which a scroll reaches next (they are
  // drawn first): how many cards show each.
  // The asked cards whose own picture did not come (a camera that is away): they stand with their name and wait for
  // nothing any more, on the next visit to their screen as well, until this long has passed and they are tried again.
  const LACKS = 300000;
  const lacking = shallowReactive(new Map<string, number>());
  // `looks` counts every change of them, for whoever draws by them.
  // The page of the draft that is pointed at (DevicePage.vue): the one page whose names roll by.
  const pointed = ref("");
  const sight = new Map<string, number>(), near = new Map<string, number>(), looks = ref(0);
  function stands(place: "sight" | "near", key: string, on: boolean) {
    const where = place === "sight" ? sight : near, now = (where.get(key) ?? 0) + (on ? 1 : -1);
    if (now > 0) where.set(key, now); else where.delete(key);
    looks.value += 1;
  }

  // The face drawn last of each card at rest (restKey): what a card just put down shows until its own is drawn.
  const rests = new Map<string, string>();
  const kin = (ask: FaceAsk) => (glass.value ? faces.get(rests.get(restKey(glass.value, ask)) ?? "") : undefined);
  const keyOf = (ask: FaceAsk) => (glass.value ? faceKey(glass.value, ask) : "");
  const of = (key: string) => (key ? faces.get(key) : undefined);

  /** Ask for a face for as long as something shows it; the answer gives the asking back. Nothing is asked while there
   * is no glass to draw for. `ahead`: nothing shows it yet, but it may be next. */
  function ask(wanted: FaceAsk, ahead = false): { key: string; release: () => void } {
    const key = keyOf(wanted);
    if (!key) return { key, release: () => {} };
    const before = asks.get(key);
    const step = ahead ? 1 : 0;
    if (!wanted.tile.id) offered.add(key);
    // The app is asked what it keeps once something is asked for: a screen that shows no card asks the app nothing.
    if (localRead.value && !appAsked) askApp(glass.value);
    if (!before) { if (keeping.has(key) || faces.has(key)) readKept(key); else fromApp(key); }
    asks.set(key, { ...(before ?? wanted), key, count: (before?.count ?? 0) + 1, ahead: (before?.ahead ?? 0) + step });
    let held = true;
    return { key, release: () => {
      if (!held) return;
      held = false;
      const now = asks.get(key);
      if (!now) return;
      if (now.count <= 1) { asks.delete(key); trim(); } else asks.set(key, { ...now, count: now.count - 1, ahead: now.ahead - step });
    } };
  }

  /** The card of an asked face, cut from the firmware's frame as it stands there, its round corners on the ground of its
   * page, so on the page it is the glass pixel for pixel, with its parts. `all`: the cards on the glass, among them a bedside clock's keys. */
  function take(key: string, frame: ImageData, card: GlassCard, all: GlassCard[] = []) {
    const asked = asks.get(key);
    if (!asked) return;
    const before = faces.get(key), canvas = cut(frame, card, before?.canvas ?? document.createElement("canvas"));
    faces.set(key, { canvas, width: card.w, height: card.h, columns: asked.columns, rows: asked.rows, stamp: (before?.stamp ?? 0) + 1, kept: false,
      parts: partsOf(card, all) });
    rests.set(restKey(glass.value, asked), key);
    drawn.add(key);
  }

  const pageKey = (id: string) => JSON.stringify([glass.value, PAGE, id]);
  /** A page's glass from the firmware's frame, the places of its cards filled with the colour beside each. */
  function takePage(id: string, frame: ImageData, cards: GlassCard[], blocks: string) {
    const before = pages.get(id), canvas = cut(without(frame, cards.filter((card) => card.parent === undefined)), whole(frame), before?.canvas ?? document.createElement("canvas"));
    pages.set(id, { canvas, width: frame.width, height: frame.height, stamp: (before?.stamp ?? 0) + 1, blocks });
    drawn.add(pageKey(id));
  }

  // The pages that are wanted with their cards on them, as the glass shows them (a page in small), and their pictures.
  const wholeAsks = shallowReactive(new Map<string, number>());
  const wholes = shallowReactive(new Map<string, WholePage>());
  /** One of these pictures goes, or all of them: its canvas is let go of with it. */
  function drop(pictures: Map<string, { canvas: HTMLCanvasElement }>, key: string) { letGo(pictures.get(key)?.canvas); pictures.delete(key); }
  function dropAll(pictures: Map<string, { canvas: HTMLCanvasElement }>) { for (const { canvas } of pictures.values()) letGo(canvas); pictures.clear(); }
  /** Ask for a page with its cards for as long as something shows it; the answer gives the asking back. */
  function askWhole(id: string): () => void {
    wholeAsks.set(id, (wholeAsks.get(id) ?? 0) + 1);
    return () => { const left = (wholeAsks.get(id) ?? 1) - 1; if (left > 0) wholeAsks.set(id, left); else { wholeAsks.delete(id); drop(wholes, id); } };
  }
  /** A page as it stands on the firmware's glass now. */
  function takeWhole(id: string, frame: ImageData) {
    const before = wholes.get(id), canvas = cut(frame, whole(frame), before?.canvas ?? document.createElement("canvas"));
    wholes.set(id, { canvas, width: frame.width, height: frame.height, stamp: (before?.stamp ?? 0) + 1 });
  }

  // What the firmware drew goes into the browser's keeping, for the next visit: what is new every while, and what was
  // drawn again since (a clock, a name that rolls by) when the page or the glass is left (`all`), so an editor left open
  // writes nothing that nobody will read. A few at a time: a picture is made of each first.
  const stored = new Set<string>(), AT_ONCE = 24;
  async function remember(all = false) {
    const of = glass.value, keep: { key: string; canvas: HTMLCanvasElement; face?: Face; blocks?: string; share: boolean; done: () => void }[] = [];
    for (const key of drawn) {
      if (!of || (!all && stored.has(key))) continue;
      const [, kind, id] = JSON.parse(key) as [string, string, string];
      const page = kind === PAGE ? pages.get(id) : undefined, face = faces.get(key);
      if (page) keep.push({ key, canvas: page.canvas, blocks: page.blocks, share: false, done: hold(page.canvas) });
      // What the library offers is the same picture in every browser: the app keeps it for the next one.
      else if (face && !face.kept) keep.push({ key, canvas: face.canvas, face, share: offered.has(key), done: hold(face.canvas) });
      stored.add(key); drawn.delete(key);
    }
    for (let from = 0; from < keep.length; from += AT_ONCE) {
      const made = await Promise.all(keep.slice(from, from + AT_ONCE).map(async (one) => ({ ...one,
        kept: await faceOfCanvas(of, one.key, one.canvas, one.face?.columns ?? 0, one.face?.rows ?? 0, one.face?.parts, one.blocks) })));
      for (const one of made) one.done();
      await storeFaces(made.flatMap(({ kept }) => kept ?? []));
      for (const { kept, share } of made) if (kept && share) void shareFace(kept);
    }
  }

  // The pictures of cards nobody shows any more stay for a scroll back, up to this much of them (bytes of pixels): a home
  // has a thousand entities, and Safari gives a page's canvases a few hundred MB in all and then draws in none of them.
  const SPARE = 48e6;
  function trim() {
    const idle: [string, number][] = [];
    let spare = 0;
    for (const [key, face] of faces) if (!asks.has(key)) { const size = face.width * face.height * 4; spare += size; idle.push([key, size]); }
    if (spare <= SPARE) return;
    void remember();
    for (const [key, size] of idle) {
      if (spare <= SPARE / 2) break;
      drop(faces, key); spare -= size;
      if (stored.has(key)) keeping.add(key);
    }
  }

  /** The glass the firmware draws for from now on. Faces are keyed by their glass, so those of another one are other
   * faces: they go, whoever shows one asks again under the new glass, and the cards kept at the last visit to this one
   * stand at once, until drawn again. */
  async function drawFor(next: string) {
    if (next === glass.value) return;
    void remember(true);
    glass.value = next;
    dropAll(faces); dropAll(pages); dropAll(wholes); rests.clear();
    for (const [key, at] of lacking) if (Date.now() - at > LACKS) lacking.delete(key);
    appHas = new Set(); appKnown.value = false; appAsked = false; localRead.value = false;
    looking.clear(); offered.clear(); toShare.clear(); queued.length = 0;
    keeping.clear(); reading.clear(); stored.clear(); drawn.clear();
    if (!next) return;
    const keys = await keptKeys(next);
    if (glass.value !== next) return;
    const own: string[] = [];
    for (const key of keys) { if ((JSON.parse(key) as [string, string])[1] === PAGE) own.push(key); else keeping.add(key); }
    // What was asked for while the keys were read; what this browser has no picture of, the app is asked for.
    for (const key of asks.keys()) readKept(key);
    localRead.value = true;
    if (asks.size) askApp(next);
    for (const kept of await keptFaces(own)) {
      const id = (JSON.parse(kept.key) as [string, string, string])[2], canvas = await unfold(kept);
      if (glass.value !== next || pages.has(id)) letGo(canvas);
      else if (canvas) pages.set(id, { canvas, width: kept.width, height: kept.height, stamp: 1, blocks: kept.blocks ?? "" });
    }
    void forgetOldFaces();
  }

  // The keys of the cards this browser has a picture of: each is read and becomes a picture when its card is asked for, the
  // ones of one moment together.
  const keeping = new Set<string>(), reading = new Set<string>(), toRead = new Set<string>();
  function readKept(key: string) {
    if (!keeping.has(key) || faces.has(key)) return;
    keeping.delete(key); reading.add(key);
    if (!toRead.size) queueMicrotask(() => void readQueued());
    toRead.add(key);
  }
  async function readQueued() {
    const keys = [...toRead], of = glass.value;
    toRead.clear();
    const found = await keptFaces(keys);
    await Promise.all(found.map((kept) => showKept(kept, of)));
    if (glass.value !== of) return;
    // One that was not there, or that did not come in time: the app may have it, and else it is drawn.
    for (const key of keys) { reading.delete(key); if (!faces.has(key) && asks.has(key)) fromApp(key); }
    looks.value += 1;
  }
  async function showKept(kept: KeptFace, of: string) {
    const canvas = await unfold(kept), { key } = kept;
    if (!canvas || glass.value !== of) { letGo(canvas); return; }
    if (faces.has(key)) letGo(canvas);
    else faces.set(key, { canvas, width: kept.width, height: kept.height, columns: kept.columns, rows: kept.rows, stamp: 1, kept: true, parts: kept.parts ?? {} });
    stored.add(key);
    // A card of the library this browser kept from before the app kept any: the app gets it, for the next browser.
    if (offered.has(key)) { if (appKnown.value) void shareFace(kept); else toShare.set(key, kept); }
  }

  // ---- The app's keeping (model/shared-faces.ts): what any browser drew, for the one that has not ----
  // The names the app has for this glass. `appKnown`: its list is in, or it did not answer in time: until then no card
  // of the library is drawn, since the app may have it. `looking`: the keys being fetched from it now.
  let appHas = new Set<string>(), appAsked = false;
  // Whether it is known which pictures of this glass the browser keeps.
  const localRead = ref(false);
  const appKnown = ref(false), looking = new Set<string>();
  // What is asked for without a tile's id: the cards the library offers, which are the same in every browser.
  const offered = new Set<string>();
  const toShare = new Map<string, KeptFace>(), queued: string[] = [];
  // An app that is slow to say what it has does not keep the library waiting longer than this.
  const APP_WAIT = 1500, APP_PAUSE = 40;
  let fetching: ReturnType<typeof setTimeout> | undefined;
  function askApp(of: string) {
    appAsked = true;
    const known = (names: Set<string>) => {
      if (glass.value !== of || appKnown.value) return;
      appHas = names; appKnown.value = true;
      for (const key of asks.keys()) fromApp(key);
      for (const kept of toShare.values()) void shareFace(kept);
      toShare.clear();
      looks.value += 1;
    };
    void sharedNames(of).then(known);
    setTimeout(() => known(new Set()), APP_WAIT);
  }
  // A card nobody here has a picture of, which the app keeps: asked for with the others of this moment.
  function fromApp(key: string) {
    if (!appKnown.value || faces.has(key) || keeping.has(key) || reading.has(key) || looking.has(key)) return;
    if (!shareable(key) || !appHas.has(faceName(key))) return;
    looking.add(key); queued.push(key);
    fetching ??= setTimeout(() => void fetchQueued(), APP_PAUSE);
  }
  async function fetchQueued() {
    fetching = undefined;
    const keys = queued.splice(0), of = glass.value;
    const found = await sharedFaces(of, keys);
    void storeFaces(found);
    await Promise.all(found.map((kept) => showKept(kept, of)));
    if (glass.value === of) for (const key of keys) looking.delete(key);
    looks.value += 1;
  }

  // The firmware could not draw: nobody is shown a card of an earlier visit as if it were today's.
  function forget() {
    dropAll(faces); dropAll(pages); drawn.clear();
  }

  return { glass, stopped, faces, asks, pages, pointed, sight, stands, near, looks, lacking, looking, reading, localRead, appKnown, keyOf, kin, of, ask, take, takePage, wholes, wholeAsks, askWhole, takeWhole, remember, drawFor, forget };
});

/** The screen a glass is of: what it is named by begins with it (GlassFaces.vue `made`). */
const screenOf = (glass: string) => glass.split(":", 1)[0];

/** The face of a tile, for as long as the calling component stands: asked for while it is wanted (`wanted` gives what,
 * or null for nothing), given back when it no longer is. While a new question has no picture yet (an option being
 * typed, a card made larger), the last picture stays, marked `stale` when it was drawn for other cells, so the card
 * keeps the firmware's drawing between two answers instead of going blank; `smaller` when those were more cells than the
 * card has now, where the picture is cut to its new place instead of pressed into it. Only of the same tile: a cell
 * that gets another tile (one dropped where a tile stood while it was dragged) never shows the one before as if it
 * were this, and no card shows what it was on another screen: the library of the screen chosen next has the same tiles,
 * and stood for seconds in the look of the one before, pressed into its cells (2026-12-14). On the same screen in another
 * look or language the picture stands until its own is there. */
export function useFace(wanted: () => FaceAsk | null): { face: ComputedRef<(Face & { stale: boolean; smaller: boolean }) | undefined>; key: Readonly<Ref<string>> } {
  const faces = useFacesStore();
  const key = ref("");
  let held: { key: string; release: () => void } | null = null, last: Face | undefined, lastOf = "";
  watch(() => { const now = wanted(); return now ? { key: faces.keyOf(now), now } : null; }, (next) => {
    if (next?.key === held?.key) return;
    const before = held;
    held = next?.key ? faces.ask(next.now) : null;
    before?.release();
    key.value = held?.key ?? "";
  }, { immediate: true });
  onScopeDispose(() => { held?.release(); held = null; });
  const face = computed(() => {
    const now = wanted(), found = faces.of(key.value);
    if (!now || !key.value) return (last = undefined);
    const tile = `${screenOf(faces.glass)}\n${now.tile.id ?? ""}\n${now.tile.entity}`;
    if (tile !== lastOf) { last = undefined; lastOf = tile; }
    if (found) return { ...(last = found), stale: false, smaller: false };
    last ??= faces.kin(now);
    return last ? { ...last, stale: last.columns !== now.columns || last.rows !== now.rows, smaller: now.columns * now.rows < last.columns * last.rows } : undefined;
  });
  return { face, key };
}
