<script setup lang="ts">
// A cover's tile as the screen draws it (docs/COVERS.md): the card the firmware drew, cut from the editor's firmware
// preview (stores/faces.ts useFace, GlassFaces.vue), as a plugin's tile and the clock's faces are. A curtain of two
// halves, a blind with its slats, the light outside: the editor draws none of it itself. Until that card is there, and
// in a browser that cannot run the preview, the plain drawing in the slot stands in.
import { computed, ref, watchEffect } from "vue";
import renderer from "../../wasm/renderer.json";
import type { TileCardView } from "../../composables/useTileCard";
import { useFace } from "../../stores/faces";

const props = defineProps<{ card: TileCardView }>();
// The same card for as long as this face stands (useTileCard): read without going through the props each time.
const card = props.card;
// A tile that shows its position: the strip under the name, or a control on it. One with its icon and name alone is the
// same drawing on every screen, and so is a Big number.
const shows = computed(() => {
  const options = card.tile.options ?? {};
  if (options.display && options.display !== "standard") return false;
  return options.inline === "slider" || Boolean(options.controls && options.controls !== "none") || card.shape.columns > 1 || card.shape.rows > 1;
});
const drawn = useFace(() => (card.placeholder || !shows.value ? null
  : { tile: card.tile, columns: card.shape.columns, rows: card.shape.rows, example: false, by: `cover@${(renderer as { firmware?: string }).firmware || ""}` }));
const face = computed(() => {
  const found = shows.value ? drawn.value : undefined;
  return found && found.columns === card.shape.columns && found.rows === card.shape.rows ? found : undefined;
});
const glass = ref<HTMLCanvasElement | null>(null);
watchEffect(() => {
  const found = face.value, canvas = glass.value;
  if (!found || !canvas) return;
  // Read the count so a card drawn again is copied again.
  void found.stamp;
  if (canvas.width !== found.width) canvas.width = found.width;
  if (canvas.height !== found.height) canvas.height = found.height;
  const paint = canvas.getContext("2d");
  paint?.clearRect(0, 0, found.width, found.height);
  paint?.drawImage(found.canvas, 0, 0);
});
</script>

<template>
  <canvas v-if="face" ref="glass" class="plugin-glass" :class="{ kept: face.kept }" :aria-label="card.texts.name" role="img"></canvas>
  <slot v-else />
</template>
