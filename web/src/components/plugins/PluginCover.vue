<script setup lang="ts">
// The picture a plugin has in the store: its cover (screens that run it, on the store's own ground, in no language), else
// the picture its maker drew (store.png), else its icon on that ground. One the add-on cannot serve gives way to the next.
import { computed, ref } from "vue";
import type { Plugin } from "../../model/plugins";
import { glyph } from "../../model/topbar";

const props = defineProps<{ plugin: Plugin }>();
const failed = ref<string[]>([]);
const picture = computed(() => [props.plugin.cover?.url, props.plugin.image].find((url) => url && !failed.value.includes(url)) || null);
const made = computed(() => Boolean(picture.value) && picture.value === props.plugin.cover?.url);
</script>

<template>
  <span class="plugin-cover" :class="{ drawn: !made && picture, bare: !picture, tessera: plugin.tessera }" aria-hidden="true">
    <img v-if="picture" :key="picture" class="plugin-picture" :src="picture" alt="" loading="lazy" decoding="async" @error="failed.push(picture)" />
    <span v-else class="mdi">{{ glyph(plugin.icon) }}</span>
  </span>
</template>

<style scoped>
/* The ground of the covers, a step off the card so the screens on it stand free, in light and in dark. */
.plugin-cover { position: relative; display: grid; place-items: center; aspect-ratio: 16 / 9; overflow: hidden; background: linear-gradient(160deg, var(--cover-1), var(--cover-2)); }
.plugin-cover img { display: block; width: 100%; height: 100%; object-fit: cover; }
.plugin-cover .mdi { font-size: 56px; color: var(--muted); opacity: 0.75; }
.plugin-cover.tessera .mdi { color: var(--accent); opacity: 1; }
</style>
