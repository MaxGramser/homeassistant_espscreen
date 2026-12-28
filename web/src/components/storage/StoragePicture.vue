<script setup lang="ts">
// A small picture of a file on the card. The add-on asks the screen for it (docs/STORAGE.md, "Editor"), so it comes a
// moment after the page, and a file that carries none shows its icon.
import { ref, watch } from "vue";
import Icon from "../ui/Icon.vue";
import type { IconName } from "../../model/ui-icons";

const props = withDefaults(defineProps<{ src: string; icon?: IconName }>(), { icon: "image-multiple-outline" });
const state = ref<"loading" | "there" | "none">("loading");
watch(() => props.src, () => { state.value = "loading"; });
</script>

<template>
  <span class="storage-picture" :class="state">
    <img v-if="src && state !== 'none'" :src="src" alt="" loading="lazy" decoding="async" draggable="false" @load="state = 'there'" @error="state = 'none'" />
    <Icon v-else :name="icon" />
  </span>
</template>

<style scoped>
.storage-picture { display: grid; place-items: center; overflow: hidden; background: var(--seg); color: var(--muted); font-size: 22px; }
.storage-picture img { width: 100%; height: 100%; object-fit: cover; display: block; opacity: 0; transition: opacity 0.15s; }
.storage-picture.there img { opacity: 1; }
@media (prefers-reduced-motion: reduce) { .storage-picture img { transition: none; } }
</style>
