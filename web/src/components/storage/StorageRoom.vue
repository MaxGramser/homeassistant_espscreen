<script setup lang="ts">
// The room on the card: what is free in one line, a bar with what each kind takes in the colour of its row, and the key
// that adds photos.
import { computed } from "vue";
import { t } from "../../i18n";
import { barOf, levelOf, sizeText } from "../../model/storage";
import { useStorageStore } from "../../stores/storage";
import StorageAdd from "./StorageAdd.vue";

const storage = useStorageStore();
const TONES = { photos: "violet", plugins: "yellow", others: "cyan" } as const;
const level = computed(() => levelOf(storage.card));
const free = computed(() => sizeText((storage.card?.free_mb ?? 0) * 1048576));
const all = computed(() => sizeText((storage.card?.mb ?? 0) * 1048576));
// An empty card has one key to add photos, in the middle of the page.
const empty = computed(() => Boolean(storage.overview && !storage.overview.photos.count && !storage.overview.plugins.length && !storage.overview.others_there));
</script>

<template>
  <section id="storage-room" class="room" :class="level" :aria-label="t('editor.storage.room.label')">
    <div class="room-top">
      <div class="room-tx"><b>{{ t("editor.storage.room.free", { size: free }) }}</b><small>{{ t("editor.storage.room.of", { size: all }) }}</small></div>
      <StorageAdd v-if="!empty" id="storage-add" :label="t('editor.storage.photos.add')" />
    </div>
    <div class="room-bar" role="img" :aria-label="t('editor.storage.room.bar', { free, all })">
      <i v-for="one in barOf(storage.card, storage.overview)" :key="one.kind" :style="{ width: `${one.share}%`, background: `var(--tone-${TONES[one.kind]})` }"></i>
    </div>
    <small v-if="level === 'full'" class="room-full" role="status">{{ t("editor.storage.room.full") }}</small>
  </section>
</template>

<style scoped>
.room { background: var(--surface); border: 1px solid var(--line); border-radius: 12px; padding: 18px; display: grid; gap: 14px; }
.room-top { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; }
.room-tx { flex: 1; min-width: 150px; display: grid; gap: 2px; }
.room-tx b { font-size: 24px; font-weight: 600; letter-spacing: -0.02em; line-height: 1.15; color: var(--ink); font-variant-numeric: tabular-nums; }
.room-tx small { font-size: 13px; }
.room :deep(.btn) { padding: 8px 14px; font-size: 13px; }
.room-bar { height: 10px; border-radius: 5px; background: var(--seg); display: flex; gap: 2px; overflow: hidden; }
.room-bar i { display: block; min-width: 4px; border-radius: 2px; transition: width 0.4s; }
.room.warn .room-tx b { color: var(--warn); }
.room.full .room-tx b, .room-full { color: var(--danger); }
.room-full { font-size: 13px; }
.app.phone .room-top :deep(.btn) { width: 100%; min-height: 44px; }
@media (prefers-reduced-motion: reduce) { .room-bar i { transition: none; } }
</style>
