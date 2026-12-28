<script setup lang="ts">
// The grips at a tile's right and bottom edge. While one is held the tile is shown as it would be at each size it passes,
// drawn by the firmware (TileFace), with the controls its room brings (editor/tiles.ts sizedTile); its sizes are drawn
// ahead as soon as the pointer comes near a grip, so nothing is waited for.
import { computed, ref, watch } from "vue";
import { AXES, useEdgeGrip, type Axis } from "../composables/useEdgeGrip";
import { useTilePreview } from "../composables/useTilePreview";
import { resizeChoices, resizeTile, sizedTile } from "../editor/tiles";
import { t } from "../i18n";
import { dimensions, sizeOf, type Size } from "../model/layout";
import { frameOf } from "../model/ui-scale";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useScreenStore } from "../stores/screen";
import type { Tile } from "../types";
import EdgeGrip from "./EdgeGrip.vue";
import TileFace from "./TileFace.vue";

const props = defineProps<{ tile: Tile }>();
const scr = useScreenStore(), doc = useDocumentStore(), canvas = useCanvasStore(), entities = useEntitiesStore();
const { grid } = doc.editorLayout;
const length = (size: Size, axis: Axis) => dimensions(size, grid)[axis];

const available = computed(() => AXES.filter((axis) => resizeChoices(props.tile, axis).some((size) => size !== sizeOf(props.tile))));
// The tile while an edge is held: where it stands on the window, a cell's pitch and gap there, and the size it is at.
const held = ref<{ axis: Axis; pitch: number; gap: number; rect: DOMRect; size: Size; choices: Size[] } | null>(null);
const nearest = (cells: number, { axis, choices }: { axis: Axis; choices: Size[] }) => choices.reduce((best, size) =>
  (Math.abs(length(size, axis) - cells) < Math.abs(length(best, axis) - cells) ? size : best), sizeOf(props.tile));
const grip = useEdgeGrip({
  endOnScroll: true,
  onMove(cells) { if (held.value) held.value.size = nearest(cells, held.value); },
  onEnd() { held.value = null; },
  onDrop(cells, axis) { resizeTile(props.tile, nearest(cells, { axis, choices: resizeChoices(props.tile, axis) }), axis); },
});
function take(event: PointerEvent, axis: Axis) {
  const element = (event.currentTarget as HTMLElement).closest<HTMLElement>(".tile"), choices = resizeChoices(props.tile, axis);
  if (event.button !== 0 || held.value || !element?.parentElement || choices.length < 2) return;
  // Bounding rectangles include the advanced map's zoom. CSS gaps do not.
  const rect = element.getBoundingClientRect(), scale = element.offsetWidth ? rect.width / element.offsetWidth : 1;
  const gap = (parseFloat(getComputedStyle(element.parentElement)[axis === "columns" ? "columnGap" : "rowGap"]) || 0) * scale;
  const cells = length(sizeOf(props.tile), axis), pitch = ((axis === "columns" ? rect.width : rect.height) + gap) / cells;
  held.value = { axis, pitch, gap, rect, size: sizeOf(props.tile), choices };
  grip.take(event, axis, { cells, pitch });
}
function step(by: number, axis: Axis) {
  const choices = resizeChoices(props.tile, axis).sort((a, b) => length(a, axis) - length(b, axis));
  const target = choices[choices.indexOf(sizeOf(props.tile)) + by];
  if (target) resizeTile(props.tile, target, axis);
}
watch(() => scr.selected, grip.letGo);

const near = ref<Axis | null>(null);
useTilePreview(() => props.tile).offer(() => {
  const axis = held.value?.axis ?? near.value;
  return axis ? (held.value?.choices ?? resizeChoices(props.tile, axis)).map((size) => sizedTile(props.tile, size).tile) : [];
});
const shown = computed(() => (held.value ? sizedTile(props.tile, held.value.size).tile : null));
const name = computed(() => props.tile.name || entities.entityName(props.tile.entity));
const outline = computed(() => {
  if (!held.value) return {};
  const { axis, pitch, gap, rect, size } = held.value, long = length(size, axis) * pitch - gap;
  return { left: `${rect.left}px`, top: `${rect.top}px`, width: `${axis === "columns" ? long : rect.width}px`, height: `${axis === "rows" ? long : rect.height}px`,
    // At the size the page is shown at, its card too: its corner is the card's own.
    "--card-corner": `${frameOf(doc.screenShape).radius * canvas.pageWidth / doc.screenShape.width}px` };
});
</script>

<template>
  <EdgeGrip v-for="axis in available" :key="axis" :axis="axis" :label="t(`editor.tile.resize.${axis}`)"
    @pointerenter="near = axis" @pointerleave="near = null" @take="take($event, axis)" @step="step($event, axis)" />
  <Teleport to="body">
    <div v-if="held && shown" class="tile-resize-preview" :style="outline" aria-hidden="true">
      <TileFace :tile="shown" :name="name" :editable="false" placed />
      <span class="resize-size">{{ dimensions(held.size, grid).columns }} × {{ dimensions(held.size, grid).rows }}</span>
    </div>
  </Teleport>
</template>

<style>
.tile:has(> .resize-handle) { overflow: visible; }
/* Absolute offsets start inside the card's 1px border. Centre the grip on its stroke. */
.tile > .resize-handle.columns { right: -.5px; }
.tile > .resize-handle.rows { bottom: -.5px; }
.tile:has(> .resize-handle):is(:hover, :focus-within) { z-index: 4; }
.tile:hover > .resize-handle, .tile:focus-within > .resize-handle { opacity: 1; pointer-events: auto; }
.tile-resize-preview { position: fixed; z-index: 10000; box-sizing: border-box; pointer-events: none; border: 2px solid var(--accent); border-radius: var(--card-corner); background: var(--glass-page, var(--accent-soft)); overflow: hidden; box-shadow: 0 8px 24px rgb(0 0 0 / .18);
  transition: width .12s ease-out, height .12s ease-out; }
.resize-size { position: absolute; right: 6px; bottom: 6px; padding: 3px 6px; border-radius: 5px; background: var(--surface); color: var(--ink); font-size: 12px; }
@media (prefers-reduced-motion: reduce) { .tile-resize-preview { transition: none; } }
@media (hover: none) { .tile.chosen > .resize-handle { opacity: 1; pointer-events: auto; } }
</style>
