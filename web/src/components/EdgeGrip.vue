<script setup lang="ts">
// A grip on the right or bottom edge of a tile (TileResize) or a section (SectionBand): its look, and what a pointer or an
// arrow key asks of it. When it shows is said where it stands, over its card or panel. Its dots are MDI's drag-horizontal
// from the bundled font, centred on its ink bounds: an SVG, since a font's baseline shifts the dots inside the grip.
import { arrowStep, type Axis } from "../composables/useEdgeGrip";

const props = defineProps<{ axis: Axis; label: string }>();
const emit = defineEmits<{ take: [event: PointerEvent]; step: [by: number] }>();
function onKey(event: KeyboardEvent) {
  const by = arrowStep(event, props.axis);
  if (!by) return;
  event.preventDefault();
  emit("step", by);
}
</script>

<template>
  <button type="button" class="resize-handle" :class="axis" :aria-label="label" :title="label"
    @pointerdown.stop="emit('take', $event)" @click.stop @keydown.stop="onKey">
    <span aria-hidden="true"><svg viewBox="0 -64 512 512" focusable="false"><path d="M64 128V171H107V128ZM64 213V256H107V213ZM149 128V171H192V128ZM149 213V256H192V213ZM235 128V171H277V128ZM235 213V256H277V213ZM320 128V171H363V128ZM320 213V256H363V213ZM405 128V171H448V128ZM405 213V256H448V213Z" /></svg></span>
  </button>
</template>

<style>
.resize-handle { position: absolute; z-index: 3; display: grid; place-items: center; padding: 0; border: 0; background: transparent; opacity: 0; pointer-events: none; touch-action: none; }
.resize-handle.columns { right: 0; top: 50%; width: 24px; height: 40px; transform: translate(50%, -50%); cursor: ew-resize; }
.resize-handle.rows { bottom: 0; left: 50%; width: 40px; height: 24px; transform: translate(-50%, 50%); cursor: ns-resize; }
.resize-handle span { position: absolute; top: 50%; left: 50%; transform: translate(-50%, -50%); display: grid; place-items: center; width: 12px; height: 30px; border: 1px solid var(--line); border-radius: 8px; background: var(--surface); color: var(--muted); box-shadow: 0 1px 3px rgb(0 0 0 / .12); font-size: 14px; }
.resize-handle.rows span { width: 30px; height: 12px; }
.resize-handle svg { position: absolute; top: 50%; left: 50%; width: 18px; height: 18px; fill: currentColor; transform: translate(-50%, -50%); }
.resize-handle.columns svg { transform: translate(-50%, -50%) rotate(90deg); }
.resize-handle:focus-visible { opacity: 1; pointer-events: auto; outline: 2px solid var(--accent); outline-offset: -2px; }
</style>
