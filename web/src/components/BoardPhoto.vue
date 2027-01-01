<script setup lang="ts">
// The photo of a community board, through the add-on; until it is there, or without one, the board drawn by its glass.
import { ref, watch } from "vue";
import type { CommunityBoard } from "../model/community-boards";
import DeviceArt from "./DeviceArt.vue";

const props = defineProps<{ board: Pick<CommunityBoard, "image" | "glass"> }>();
const failed = ref(false);
watch(() => props.board.image, () => { failed.value = false; });
</script>

<template>
  <span class="board-photo" aria-hidden="true">
    <img v-if="!failed" :src="board.image" alt="" loading="lazy" decoding="async" @error="failed = true" />
    <DeviceArt v-else :width="board.glass.width" :height="board.glass.height" :columns="board.glass.columns" :rows="board.glass.rows" />
  </span>
</template>

<style scoped>
.board-photo { display: grid; place-items: center; overflow: hidden; aspect-ratio: 16 / 9; background: var(--surface-2); }
.board-photo img { display: block; width: 100%; height: 100%; object-fit: cover; }
.board-photo .device-art { width: auto; height: auto; max-width: 62%; max-height: 66%; }
</style>
