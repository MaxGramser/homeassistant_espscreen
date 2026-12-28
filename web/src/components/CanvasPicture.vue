<script setup lang="ts">
// A picture the firmware drew, shown where it is wanted: a copy of a canvas that others hold too (a card, a page), copied
// again when its count moves. `crop`: the top of it alone, so many of its pixels high.
//
// The glass has more pixels than the place it is shown at (a 10-inch page stands at half its size), and a browser that
// shows a canvas smaller skips pixels: thin letters lose their strokes. So the copy is made at the pixels this place
// really has (the size it is seen at, on this monitor), scaled down with care, and only shown as it is. A picture that
// is shown at its own size or larger keeps every pixel of the glass. All pictures of a frame are measured and painted
// together (model/paint-queue.ts). It holds the canvas it shows for as long as it does, and empties its own when it leaves
// the page (model/canvas-room.ts).
import { useResizeObserver } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, watch } from "vue";
import { useMonitor } from "../composables/useMonitor";
import { hold, letGo } from "../model/canvas-room";
import { dropPaint, queuePaint } from "../model/paint-queue";
import { useCanvasStore } from "../stores/canvas";

const props = defineProps<{ source: HTMLCanvasElement; stamp: number; width: number; height: number; crop?: number }>();
const canvas = ref<HTMLCanvasElement | null>(null);
const high = computed(() => Math.min(props.height, Math.round(props.crop ?? props.height)));
const { pixelRatio } = useMonitor();
const page = useCanvasStore();

const painter = {
  measure() {
    const element = canvas.value;
    if (!element || !props.source.width) return null;
    // The size it is seen at, with the page's own scale in it, which the element's size does not say.
    const seen = Math.round(element.getBoundingClientRect().width * pixelRatio.value);
    const scale = seen > 0 && seen < props.width * 0.97 ? seen / props.width : 1;
    const width = Math.max(1, Math.round(props.width * scale)), height = Math.max(1, Math.round(high.value * scale));
    return () => {
      // A canvas given a size is made anew, also the same one; one that keeps its size is only drawn over.
      if (element.width !== width) element.width = width;
      if (element.height !== height) element.height = height;
      const to = element.getContext("2d");
      if (!to) return;
      to.imageSmoothingEnabled = scale !== 1;
      to.imageSmoothingQuality = "high";
      to.clearRect(0, 0, width, height);
      to.drawImage(props.source, 0, 0, props.width, high.value, 0, 0, width, height);
    };
  },
};
const paint = () => queuePaint(painter);
// The observer tells its first size by itself.
useResizeObserver(canvas, paint);
watch([canvas, () => props.source, () => props.stamp, () => props.width, high, pixelRatio, () => page.pageScale], paint, { flush: "post" });
watch(() => props.source, (source, _, left) => left(hold(source)), { immediate: true, flush: "sync" });
onBeforeUnmount(() => { dropPaint(painter); letGo(canvas.value); });
</script>

<template><canvas ref="canvas" :style="{ aspectRatio: `${width} / ${high}` }"></canvas></template>
