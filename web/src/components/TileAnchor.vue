<script setup lang="ts">
// A tile in small: the card as its page draws it, at the size of its cells on the page (stores/canvas.ts deviceStyle) and
// scaled down to the place it has. Each look of the tip beside a new meter is one (LookTip.vue). The inspector has none: the
// tile it is about stands on its page, with every choice on it at once.
import { useResizeObserver } from "@vueuse/core";
import { computed, ref } from "vue";
import { dimensions, sizeOf } from "../model/layout";
import type { Tile } from "../types";
import TileCard from "./TileCard.vue";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";

const canvas = useCanvasStore();
const doc = useDocumentStore();

// `fit`: the most height it takes.
const props = defineProps<{ tile: Tile; fit: number }>();
const shape = computed(() => dimensions(sizeOf(props.tile), doc.editorLayout.grid));
// One cell of the page in editor pixels: the glass less its frame, its page bar and the gaps, as DevicePage lays it out.
const size = computed(() => {
  const style = canvas.deviceStyle as Record<string, string>, px = (name: string) => parseFloat(style[name]) || 0;
  const glass = doc.screenShape, grid = doc.editorLayout.grid;
  const width = px("--mockup-width"), height = (width * glass.height) / glass.width;
  const across = width - 2 * px("--frame-side"), down = height - px("--frame-top") - px("--frame-bottom") - (canvas.pageBarShown ? px("--frame-bar") : 0);
  const gapX = px("--frame-gap-x"), gapY = px("--frame-gap-y");
  const cell = { width: (across - (grid.columns - 1) * gapX) / grid.columns, height: (down - (grid.rows - 1) * gapY) / grid.rows };
  const { columns, rows } = shape.value;
  return { width: columns * cell.width + (columns - 1) * gapX, height: rows * cell.height + (rows - 1) * gapY, cell, columns, rows };
});
// Scaled to the column, and kept low enough that the settings under it have room.
const box = ref<HTMLElement | null>(null);
const room = ref(0);
useResizeObserver(box, (entries) => { room.value = entries[0]?.contentRect.width || 0; });
const zoom = computed(() => Math.min(1, (room.value || size.value.width) / size.value.width, props.fit / size.value.height));
const grid = computed(() => ({ gridTemplateColumns: `repeat(${size.value.columns}, ${size.value.cell.width}px)`, gridTemplateRows: `repeat(${size.value.rows}, ${size.value.cell.height}px)` }));
</script>

<template>
  <div ref="box" class="tile-anchor">
    <div class="tile-anchor-glass" :style="[canvas.deviceStyle, { zoom }]">
      <div class="device tile-anchor-device">
        <div class="tiles" :style="grid">
          <TileCard :tile="tile" :at="0" preview />
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.tile-anchor { display: grid; justify-items: center; min-width: 0; }
.tile-anchor-glass { max-width: 100%; }
.tile-anchor-device { display: block; aspect-ratio: auto; padding: 6px; border-radius: 14px; }
/* The card is shown, not chosen or worked: no ring of the chosen tile, no hand of a drag, no slider or key that takes a finger. */
.tile-anchor :deep(.tile), .tile-anchor :deep(.tile *) { pointer-events: none; cursor: default; }
.tile-anchor :deep(.tile.chosen)::after { content: none; }
</style>
