<script setup lang="ts">
// A folder of the card as a list: the person's own files from the card's root, or what a plugin keeps. A folder opens, a
// photo is shown large, and every row can be deleted, each after a question that says what goes. Nothing here is moved
// or renamed. `canAdd`: files go into the folder that is open, as they are.
import { useDropZone } from "@vueuse/core";
import { computed, ref } from "vue";
import { t } from "../../i18n";
import { dayText, iconOf, sizeText, type Entry } from "../../model/storage";
import { useStorageStore } from "../../stores/storage";
import { useUiStore } from "../../stores/ui";
import PartHead from "../parts/PartHead.vue";
import Icon from "../ui/Icon.vue";
import StorageAdd from "./StorageAdd.vue";
import StorageLook from "./StorageLook.vue";
import StoragePicture from "./StoragePicture.vue";

const props = defineProps<{ title: string; intro: string; plugin?: string; canAdd?: boolean }>();
const emit = defineEmits<{ back: [] }>();
const storage = useStorageStore();
const ui = useUiStore();

const entries = computed(() => storage.folder?.entries ?? []);
const into = computed(() => storage.trail.at(-1)?.key ?? "");
// What stands on the right of a row: a file's size and day; a folder's size once it is counted, and how many are in it.
const sizeOf = (one: Entry) => (one.folder ? (storage.counts[one.key] ? sizeText(storage.counts[one.key].bytes) : "") : sizeText(one.size));
const noteOf = (one: Entry) => (one.folder ? (storage.counts[one.key] ? t("editor.storage.files.count", { n: storage.counts[one.key].files }, storage.counts[one.key].files) : "") : dayText(one.at));

function remove(one: Entry) {
  const count = storage.counts[one.key];
  const question = one.folder && count ? t("editor.storage.delete.folder", { name: one.name, n: count.files }, count.files) : t("editor.storage.delete.file", { name: one.name });
  return storage.remove([one.key], question, t(props.plugin ? "editor.storage.delete.plugin_detail" : one.folder ? "editor.storage.delete.folder_detail" : "editor.storage.delete.file_detail"));
}
const looking = ref<Entry | null>(null);
async function removeLooking() { if (looking.value && await remove(looking.value)) looking.value = null; }

const zone = ref<HTMLElement | null>(null);
const { isOverDropZone } = useDropZone(zone, { onDrop: (files) => {
  if (props.canAdd && files?.length && storage.reachable) storage.add(files, { album: false, into: into.value });
}, multiple: true });
</script>

<template>
  <div ref="zone" class="storage-files" :class="{ over: canAdd && isOverDropZone }">
    <div class="part-top">
      <PartHead :back="t('editor.screen_view.tabs.storage')" :title="title" :text="intro" @back="emit('back')" />
      <StorageAdd v-if="canAdd" id="storage-add-file" quiet :album="false" :into="into" :label="t('editor.storage.files.add')" />
    </div>
    <nav v-if="storage.trail.length" class="trail" :aria-label="t('editor.storage.files.where')">
      <button type="button" class="btn link" @click="storage.backTo(-1)">{{ plugin ? title : t("editor.storage.files.root") }}</button>
      <template v-for="(one, i) in storage.trail" :key="one.key">
        <Icon name="chevron-right" />
        <button type="button" class="btn link" :disabled="i === storage.trail.length - 1" @click="storage.backTo(i)">{{ one.name }}</button>
      </template>
    </nav>

    <p v-if="!storage.online" class="storage-away">{{ t("editor.storage.offline.files") }}</p>
    <p v-else-if="!storage.folder && !storage.error" class="storage-away" role="status"><span class="spin"></span>{{ t("editor.storage.reading") }}</p>
    <p v-else-if="storage.folder && !entries.length" class="storage-away" id="storage-no-files">{{ t("editor.storage.files.empty") }}</p>
    <div v-else-if="entries.length" id="storage-files" class="file-list" role="list">
      <div v-for="one in entries" :key="one.key" class="file" role="listitem" :data-name="one.name">
        <component :is="one.folder || one.picture ? 'button' : 'div'" :type="one.folder || one.picture ? 'button' : undefined" class="file-main" :class="{ folder: one.folder }"
          @click="one.folder ? storage.openFolder(one) : one.picture && (looking = one)">
          <StoragePicture v-if="one.picture" :src="storage.smallUrl(one.key)" /><Icon v-else :name="iconOf(one)" />
          <span class="file-name">{{ one.name }}<small v-if="ui.phone && (sizeOf(one) || noteOf(one))">{{ [sizeOf(one), noteOf(one)].filter(Boolean).join(" · ") }}</small></span>
        </component>
        <template v-if="!ui.phone"><small>{{ sizeOf(one) }}</small><small>{{ noteOf(one) }}</small></template>
        <button type="button" class="icon-btn" :disabled="!storage.reachable || storage.deleting" :aria-label="t('editor.storage.files.delete', { name: one.name })" :title="t('editor.storage.delete.yes')" @click="remove(one)"><Icon name="delete-outline" /></button>
      </div>
    </div>
    <p v-if="storage.folder?.more" class="hint">{{ t("editor.storage.files.more", { n: entries.length }) }}</p>
    <StorageLook v-if="looking" :entry="looking" :src="storage.largeUrl(looking.key)" :small="storage.smallUrl(looking.key)" :steps="false" @close="looking = null" @remove="removeLooking" />
  </div>
</template>

<style scoped>
.storage-files { display: grid; gap: 14px; border-radius: 12px; }
.storage-files.over { outline: 2px dashed var(--accent); outline-offset: 8px; }
.part-top { display: flex; align-items: end; gap: 12px; flex-wrap: wrap; }
.part-top :deep(.set-head) { flex: 1; min-width: 200px; }
.part-top :deep(.btn) { padding: 8px 14px; font-size: 13px; }
.trail { display: flex; align-items: center; flex-wrap: wrap; gap: 2px 6px; font-size: 13px; }
.trail .btn { font-size: 13px; min-height: 28px; }
.trail .btn:disabled { color: var(--ink); opacity: 1; cursor: default; }
.trail .ui-icon { color: var(--muted); }
.file-list { background: var(--surface); border: 1px solid var(--line); border-radius: 12px; overflow: hidden; }
.file { display: grid; grid-template-columns: minmax(0, 1fr) 84px 104px 36px; align-items: center; gap: 10px; min-height: 50px; padding-right: 8px; }
.file:hover { background: var(--surface-2); }
.file > small { font-size: 12.5px; text-align: right; white-space: nowrap; }
.file-main { display: flex; align-items: center; gap: 12px; min-width: 0; align-self: stretch; padding: 8px 0 8px 14px; text-align: left; color: var(--ink); border-radius: 0; }
button.file-main { cursor: pointer; }
button.file-main:focus-visible { outline: none; box-shadow: inset var(--focus); }
.file-main > .ui-icon { width: 34px; text-align: center; font-size: 22px; color: var(--muted); flex: none; }
.file-main.folder > .ui-icon { color: var(--tone-cyan); }
.file-main :deep(.storage-picture) { width: 34px; height: 34px; border-radius: 6px; flex: none; font-size: 18px; }
.file-name { min-width: 0; font-size: 13.5px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.file-name small { font-size: 12.5px; }
.file .icon-btn { color: var(--muted); }
.file .icon-btn:hover:not(:disabled) { color: var(--danger); background: var(--danger-soft); }
.storage-away { display: flex; align-items: center; justify-content: center; gap: 10px; padding: 28px 20px; text-align: center; color: var(--muted); font-size: 13.5px; }
.app.phone .file { grid-template-columns: minmax(0, 1fr) 48px; min-height: 60px; gap: 4px; padding-right: 4px; }
.app.phone .file .icon-btn { width: 48px; height: 48px; }
.app.phone .part-top :deep(.btn) { min-height: 44px; }
.app.phone .trail .btn { min-height: 40px; }
</style>
