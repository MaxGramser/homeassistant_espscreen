// A tip that stands beside a tile on the page (GrowTip, LookTip): it comes once the hand has rested, follows the tile as
// the page scrolls, the window resizes or the tile is drawn anew, and goes when its tile or its screen does. What the tip
// says and when a press or a key puts it aside are its own.
import { useElementBounding, useTimeoutFn } from "@vueuse/core";
import { computed, nextTick, ref, shallowRef, watch } from "vue";
import { useDocumentStore } from "../stores/document";
import { useScreenStore } from "../stores/screen";

export type TileTipOptions = {
  /** What the tip is about, none when there is none (stores/ui.ts growTip, lookTip). */
  about: () => { tileId: string } | null;
  /** Whether these tips are on at all: the person may have put them off. */
  wanted: () => boolean;
  /** How long the hand rests before it comes, in ms; what it is about changing starts the wait again. */
  wait: number;
  /** Puts it aside. */
  close: () => void;
};

export function useTileTip({ about, wanted, wait, close }: TileTipOptions) {
  const doc = useDocumentStore(), scr = useScreenStore();
  const tile = computed(() => { const tip = about(); return tip ? doc.layout?.tiles.find((item) => item.id === tip.tileId) : undefined; });
  const due = ref(false), rest = useTimeoutFn(() => { due.value = true; }, wait, { immediate: false });
  watch(about, (tip) => { due.value = false; rest.stop(); if (tip && wanted()) rest.start(); });
  const open = computed(() => Boolean(due.value && wanted() && tile.value));

  const target = shallowRef<HTMLElement | null>(null);
  watch([open, () => doc.layout], async () => {
    await nextTick();
    target.value = open.value && tile.value?.id ? document.querySelector<HTMLElement>(`.pages [data-tile-id="${tile.value.id}"]`) : null;
  }, { immediate: true });
  const bounds = useElementBounding(target);
  // A new anchor each time the tile moves, so the tip moves along with it.
  const reference = computed(() => {
    const rect = new DOMRect(bounds.left.value, bounds.top.value, bounds.width.value, bounds.height.value);
    return { getBoundingClientRect: () => rect, contextElement: target.value ?? undefined };
  });

  watch(() => scr.selected, close);
  watch(tile, (found) => { if (about() && !found) close(); });
  return { tile, due, open, target, bounds, reference };
}
