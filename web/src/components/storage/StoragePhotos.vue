<script setup lang="ts">
// The photos on the card as pictures: a tap opens one, Select chooses several to delete, and the whole part takes a drop.
// `bare`: the card is empty, so only the invitation stands, without a head.
import { useDropZone } from "@vueuse/core";
import { computed, ref, watch } from "vue";
import { t } from "../../i18n";
import { sizeText } from "../../model/storage";
import { useStorageStore } from "../../stores/storage";
import { useUiStore } from "../../stores/ui";
import PartHead from "../parts/PartHead.vue";
import Icon from "../ui/Icon.vue";
import StorageAdd from "./StorageAdd.vue";
import StorageLook from "./StorageLook.vue";
import StoragePicture from "./StoragePicture.vue";

defineProps<{ bare?: boolean }>();
const emit = defineEmits<{ back: [] }>();
const storage = useStorageStore();
const ui = useUiStore();

const photos = computed(() => storage.photos ?? []);
const none = computed(() => (storage.photos ? !photos.value.length : storage.overview?.photos.count === 0));
const summary = computed(() => (photos.value.length
  ? t("editor.storage.photos.summary", { n: photos.value.length, size: sizeText(photos.value.reduce((sum, one) => sum + one.size, 0)) }, photos.value.length) : ""));

// Several at once.
const chosen = ref<Set<string> | null>(null);
function pick(key: string) {
  const next = new Set(chosen.value);
  if (!next.delete(key)) next.add(key);
  chosen.value = next;
}
watch(photos, (now) => { if (chosen.value) chosen.value = new Set([...chosen.value].filter((key) => now.some((one) => one.key === key))); });
const question = (n: number) => t("editor.storage.delete.photos", { n }, n);
const detail = (n: number) => t("editor.storage.delete.photos_detail", { n }, n);
async function removeChosen() {
  const keys = [...(chosen.value ?? [])];
  if (await storage.remove(keys, question(keys.length), detail(keys.length), true)) chosen.value = null;
}

// One, large.
const looking = ref<string | null>(null);
const shown = computed(() => photos.value.find((one) => one.key === looking.value) ?? null);
function step(by: number) {
  const at = photos.value.findIndex((one) => one.key === looking.value);
  if (at >= 0) looking.value = photos.value[(at + by + photos.value.length) % photos.value.length].key;
}
async function removeShown() {
  if (looking.value && await storage.remove([looking.value], question(1), detail(1), true)) looking.value = null;
}

const zone = ref<HTMLElement | null>(null);
const { isOverDropZone } = useDropZone(zone, { onDrop: (files) => {
  if (!files?.length || !storage.reachable) return;
  storage.add(files);
  void ui.openStorage("photos");
}, multiple: true });
</script>

<template>
  <div ref="zone" class="storage-photos" :class="{ over: isOverDropZone }">
    <div v-if="!bare" class="part-top">
      <PartHead :back="t('editor.screen_view.tabs.storage')" :title="t('editor.storage.photos.title')" :text="summary" @back="emit('back')" />
      <div v-if="photos.length" class="part-keys">
        <button id="storage-select" type="button" class="btn quiet" :disabled="!storage.reachable" @click="chosen = chosen ? null : new Set()">{{ chosen ? t("editor.common.cancel") : t("editor.storage.photos.select") }}</button>
        <StorageAdd v-if="!chosen" id="storage-add" :label="t('editor.storage.add')" />
      </div>
    </div>

    <p v-if="!storage.online" class="storage-away">{{ t("editor.storage.offline.photos") }}</p>
    <section v-else-if="none" id="storage-no-photos" class="drop">
      <span class="round"><Icon name="image-multiple-outline" /></span>
      <h2>{{ t("editor.storage.photos.empty_title") }}</h2>
      <p>{{ t(ui.phone ? "editor.storage.photos.empty_phone" : "editor.storage.photos.empty_text") }}</p>
      <StorageAdd id="storage-add" :label="t('editor.storage.photos.add')" />
    </section>
    <p v-else-if="!storage.photos" class="storage-away" role="status"><span class="spin"></span>{{ t("editor.storage.reading") }}</p>
    <div v-else id="storage-photos" class="photo-grid">
      <button v-for="one in photos" :key="one.key" type="button" class="photo" :class="{ on: chosen?.has(one.key) }" :aria-label="one.name"
        :aria-pressed="chosen ? chosen.has(one.key) : undefined" @click="chosen ? pick(one.key) : (looking = one.key)">
        <StoragePicture :src="storage.smallUrl(one.key)" />
        <span v-if="chosen" class="tick" aria-hidden="true"><Icon v-if="chosen.has(one.key)" name="check" /></span>
      </button>
    </div>

    <div v-if="chosen" id="storage-chosen" class="chosen-bar">
      <span>{{ t("editor.storage.photos.chosen", { n: chosen.size }, chosen.size) }}</span>
      <button type="button" class="btn danger" :disabled="!chosen.size || storage.deleting" @click="removeChosen"><Icon name="delete-outline" />{{ t("editor.storage.delete.yes") }}</button>
    </div>
    <StorageLook v-if="shown" :entry="shown" :src="storage.largeUrl(shown.key)" :small="storage.smallUrl(shown.key)" :steps="photos.length > 1"
      @close="looking = null" @step="step" @remove="removeShown" />
  </div>
</template>

<style scoped>
.storage-photos { display: grid; gap: 18px; border-radius: 12px; }
.storage-photos.over { outline: 2px dashed var(--accent); outline-offset: 8px; }
.part-top { display: flex; align-items: end; gap: 12px; flex-wrap: wrap; }
.part-top :deep(.set-head) { flex: 1; min-width: 200px; }
.part-keys { display: flex; gap: 8px; }
.part-keys :deep(.btn) { padding: 8px 14px; font-size: 13px; }
.photo-grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(150px, 1fr)); gap: 8px; }
.photo { position: relative; display: block; padding: 0; aspect-ratio: 1; border-radius: 9px; overflow: hidden; background: var(--seg); cursor: pointer; }
.photo:focus-visible { outline: none; box-shadow: var(--focus); }
.photo :deep(.storage-picture) { width: 100%; height: 100%; transition: transform 0.15s; }
.photo.on :deep(.storage-picture) { transform: scale(0.88); border-radius: 9px; }
.tick { position: absolute; top: 8px; right: 8px; width: 24px; height: 24px; border-radius: 50%; border: 2px solid #fff; background: rgba(0, 0, 0, 0.28); color: #fff; display: grid; place-items: center; font-size: 15px; }
.photo.on .tick { background: var(--accent); color: var(--accent-ink); }
.chosen-bar { position: sticky; bottom: 0; z-index: 4; display: flex; align-items: center; gap: 8px; padding: 8px 8px 8px 16px; background: var(--surface); border: 1px solid var(--line-strong); border-radius: 12px; box-shadow: var(--pop-shadow); font-size: 13.5px; }
.chosen-bar span { flex: 1; }
.chosen-bar .btn { padding: 9px 14px; font-size: 13px; }
.storage-away { display: flex; align-items: center; justify-content: center; gap: 10px; padding: 28px 20px; text-align: center; color: var(--muted); font-size: 13.5px; }
.drop { display: grid; justify-items: center; gap: 10px; padding: 34px 22px 36px; text-align: center; border: 1.5px dashed var(--line-strong); border-radius: 14px; }
.drop h2 { margin-top: 8px; font-size: 20px; }
.drop p { max-width: 46ch; font-size: 14px; line-height: 1.5; color: var(--ink-2); }
.drop :deep(.btn) { margin-top: 8px; padding: 9px 16px; font-size: 13.5px; }
.round { width: 56px; height: 56px; border-radius: 50%; display: grid; place-items: center; background: var(--tone-violet); color: #fff; font-size: 30px; }
.app.phone .photo-grid { grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 4px; }
.app.phone .photo { border-radius: 6px; }
.app.phone .storage-photos :deep(.btn) { min-height: 44px; }
.app.phone .chosen-bar { position: fixed; left: 8px; right: 8px; bottom: calc(8px + var(--safe-bottom)); }
@media (prefers-reduced-motion: reduce) { .photo :deep(.storage-picture) { transition: none; } }
</style>
