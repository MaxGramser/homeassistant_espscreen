// What the editor shows of a screen, told to the app, which draws it while nobody is there (docs/EMULATOR_ARCHITECTURE.md,
// "Drawn ahead"; screen_manager/app/faces_ahead.py). Only the editor knows what its library shows of an entity: the size that
// suits it, the controls it is offered with, by what Home Assistant says it can do. So while it stands open and nobody
// touches it, it walks its whole library once a day, as a person who scrolls through all of it would, and hands in the very
// layouts it would have its firmware draw, each card with the key its picture is kept under. The screen's own pages go first.
//
// It draws nothing for it, and asks the app what it must know (what an entity can do, what it reads) a few entities at a
// time. The moment somebody moves, it stops, and begins again the next time the editor rests; what was asked is known by then.
import { useDocumentVisibility, useIdle } from "@vueuse/core";
import { onScopeDispose, watch } from "vue";
import { send } from "../api";
import { shelfCard, shelfSample, samplesOf } from "../editor/library-tiles";
import { startTile } from "../editor/tiles";
import { questionOf } from "../model/app-question";
import { draftLayout, faceLayout, placeFaces, type FaceRoom, type Placed } from "../model/face-layout";
import type { Entry, ShelfView } from "../model/library";
import { faceName, shareable } from "../model/shared-faces";
import type { Size } from "../model/sizes";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useFacesStore, type Asked } from "../stores/faces";
import { useInventoryStore } from "../stores/inventory";
import { usePluginCodeStore } from "../stores/plugin-code";
import type { PageLayout } from "../types";
import renderer from "../wasm/renderer.json";
import { usePreference } from "./usePreference";
import { useScreenGlass } from "./useScreenGlass";
import { useOwnCards, useTileAsk } from "./useTileAsk";

// Nobody touched the editor for this long; how many entities are asked about at once, and the pause after it; how many
// cards go in one layout; and how long what was handed in stays good.
const REST = 20000, SOME = 40, PAUSE = 1000, BATCH = 24, GOOD = 20 * 3600000;
// What the app takes at once (faces_ahead.py MOST_REQUEST), with room to spare.
const MOST = 2.5e6;
// `library`: a layout of the library's cards, not the screen's own pages.
type Batch = { layout: PageLayout; examples: number[]; faces: [slot: number, key: string][]; library?: true };

/** `library`: what the library lists, unfiltered; nothing where it shows no tiles. `view`: the size it shows them at. */
export function useLibraryAhead(library: () => readonly Entry[], view: () => ShelfView) {
  const faces = useFacesStore(), doc = useDocumentStore(), entities = useEntitiesStore(), inv = useInventoryStore(), code = usePluginCodeStore();
  const askOf = useTileAsk(), ownCards = useOwnCards(), glass = useScreenGlass();
  const { idle } = useIdle(REST), seen = useDocumentVisibility();
  // When each glass was handed in last, by its name, in this browser.
  const handed = usePreference<Record<string, number>>("esp-screens.ahead", {});
  let walk = 0;

  // The card the shelf shows of an entity. One whose tile cannot be made out (an answer of the app this editor does not know)
  // is the shelf's own trouble, and no reason to leave the others undrawn.
  function cardOf(id: string) {
    try {
      const sample = shelfSample(samplesOf(id), view(), id, startTile(id).options?.size as Size | undefined);
      return sample ? askOf(shelfCard(sample), false, sample.block) : null;
    } catch { return null; }
  }

  async function tell(of: string) {
    const mine = ++walk, still = () => mine === walk && idle.value && seen.value !== "hidden" && faces.glass === of && !doc.dirty;
    const pause = (ms: number) => new Promise((go) => setTimeout(go, ms));
    const ids = library().map((entry) => entry.id);
    for (let from = 0; from < ids.length; from += SOME) {
      const some = ids.slice(from, from + SOME).filter((id) => !entities.isLearned(id));
      if (!some.length) continue;
      await entities.learn(some);
      await pause(PAUSE);
      if (!still()) return;
    }
    const now = glass.value, draft = doc.document;
    if (!now || !draft) return;
    const { grid } = doc.editorLayout, room: FaceRoom = { columns: grid.columns, rows: grid.rows, ...renderer.most };
    const batches: Batch[] = [];
    let size = 0;
    const put = (layout: PageLayout, placed: Placed[], shelf = false) => {
      const kept = placed.filter((item) => shareable(item.key));
      if (!kept.length) return;
      const batch: Batch = { layout, examples: placed.filter((item) => item.example).map((item) => item.slot), faces: kept.map((item) => [item.slot, item.key]), ...(shelf ? { library: true } : {}) };
      size += JSON.stringify(batch).length;
      if (size <= MOST) batches.push(batch);
    };
    // The screen's own pages, as they are saved.
    const pages = draftLayout(draft, ownCards(), [], room);
    put(pages.layout, pages.placed);
    // Then the library, each entity as its shelf shows it.
    let asks: Asked[] = [];
    const known = new Set<string>();
    for (let from = 0; from < ids.length; from += SOME) {
      for (const id of ids.slice(from, from + SOME)) {
        const ask = cardOf(id), key = ask ? faces.keyOf(ask) : "";
        if (ask && key && shareable(key) && !known.has(key)) { known.add(key); asks.push({ ...ask, key, count: 1, ahead: 0 }); }
      }
      // The page goes before all of this: no more than a piece between two frames.
      await pause(0);
      if (!still()) return;
    }
    while (asks.length && size <= MOST) {
      const next = faceLayout(placeFaces(asks.slice(0, BATCH), room, () => false), draft, room);
      const gone = new Set([...next.placed.map((item) => item.key), ...next.refused.keys()]);
      put(next.layout, next.placed, true);
      // One that finds no place beside these (a second clock with keys) waits for a layout of its own, or is in none.
      asks = gone.size ? asks.filter((ask) => !gone.has(ask.key)) : asks.slice(BATCH);
      await pause(0);
      if (!still()) return;
    }
    const plugins = (await code.codeFor(now.pluginsOf)).map((plugin) => plugin.id);
    if (!still()) return;
    await send("faces/ahead", "POST", { glass: of, question: questionOf(now, { plugins, language: inv.inventory.language?.effective || "en", name: draft.title || "" }), batches,
      // Where the library is a list (a phone), only the pages are told, and the app keeps what it knows of the library.
      library: ids.length > 0 });
    const since = Date.now();
    handed.value = { ...Object.fromEntries(Object.entries(handed.value).filter(([, at]) => since - at < GOOD)), [faceName(of)]: since };
  }

  // Once the app said what it keeps of this glass: what it has is no reason to begin.
  watch(() => (idle.value && seen.value !== "hidden" && faces.appKnown && !doc.dirty ? faces.glass : ""), (of) => {
    walk += 1;
    if (of && Date.now() - (handed.value[faceName(of)] ?? 0) > GOOD) void tell(of).catch(() => { /* An app that does not take it: asked again another day. */ });
  });
  onScopeDispose(() => { walk += 1; });
}
