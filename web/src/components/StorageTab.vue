<script setup lang="ts">
// A screen's Storage tab (docs/STORAGE.md): what is on the SD card in it, arranged by what it is for. A page of parts like
// Screen settings (docs/PAGES.md, "Pages of parts"): the room on the card, then a row for the photos, one per plugin that
// keeps something, and one for everything the person put there; a row opens its part (`?storage=<part>`). Without a card
// that can be read there are no parts, only what to do about it (StorageInvite).
import { computed, onBeforeUnmount, onMounted } from "vue";
import { t } from "../i18n";
import { useVisibleInterval } from "../composables/useVisibleInterval";
import { sizeText } from "../model/storage";
import { text } from "../model/plugins";
import { usePluginsStore } from "../stores/plugins";
import { useStorageStore } from "../stores/storage";
import { useUiStore } from "../stores/ui";
import PartLink from "./parts/PartLink.vue";
import StorageFiles from "./storage/StorageFiles.vue";
import StorageInvite from "./storage/StorageInvite.vue";
import StoragePhotos from "./storage/StoragePhotos.vue";
import StoragePicture from "./storage/StoragePicture.vue";
import StorageRoom from "./storage/StorageRoom.vue";
import StorageSending from "./storage/StorageSending.vue";
import Icon from "./ui/Icon.vue";

const ui = useUiStore();
const storage = useStorageStore();
const plugins = usePluginsStore();
plugins.loadPlugins();

onMounted(() => { storage.opened = true; void storage.refresh(); void storage.look(); });
onBeforeUnmount(() => { storage.opened = false; });
useVisibleInterval(() => void storage.look(), 60000);

// A plugin by its name; its id is what is left when it is in no index any more.
const pluginName = (id: string) => { const found = plugins.index.find((one) => one.id === id); return found ? text(found.name) : id.replaceAll("_", " "); };
const onScreen = (id: string) => Boolean(storage.screen && plugins.installedOn(storage.screen, id));
const part = computed(() => (storage.card?.state === "ready" ? ui.storagePart : null));
const openPlugin = computed(() => (part.value?.startsWith("plugin-") ? part.value.slice("plugin-".length) : ""));
const photosLine = computed(() => {
  const photos = storage.overview?.photos;
  return photos?.count ? t("editor.storage.photos.summary", { n: photos.count, size: sizeText(photos.bytes) }, photos.count) : t("editor.storage.photos.none");
});
const nothing = computed(() => Boolean(storage.overview && !storage.overview.photos.count && !storage.overview.plugins.length && !storage.overview.others_there));
</script>

<template>
  <div class="settings storage" id="screen-storage" :class="{ offline: !storage.online, sending: storage.here.length }">
    <StorageInvite v-if="storage.slot && (!storage.slot.ready || !storage.card || storage.card.state !== 'ready')" />

    <template v-else-if="storage.card">
      <div class="set-column" :class="{ wide: part }">
        <div v-if="!storage.online" class="notice" id="storage-offline" role="status">
          <Icon name="wifi-off" />
          <span class="notice-text"><strong>{{ t("editor.storage.offline.title", { screen: storage.screen?.name }) }}</strong>{{ t("editor.storage.offline.text") }}</span>
        </div>
        <div v-else-if="storage.error" class="notice warn" id="storage-error" role="status">
          <Icon name="alert-circle-outline" /><span class="notice-text">{{ storage.error }}</span>
          <button type="button" class="btn quiet mini" @click="storage.refresh()">{{ t("editor.storage.again") }}</button>
        </div>

        <StoragePhotos v-if="part === 'photos'" @back="ui.openStorage(null)" />
        <StorageFiles v-else-if="part === 'files'" :title="t('editor.storage.files.title')" :intro="t('editor.storage.files.intro')" can-add @back="ui.openStorage(null)" />
        <StorageFiles v-else-if="openPlugin" :title="pluginName(openPlugin)"
          :intro="t(onScreen(openPlugin) ? 'editor.storage.plugin.intro' : 'editor.storage.plugin.intro_gone')" :plugin="openPlugin" @back="ui.openStorage(null)" />

        <template v-else>
          <StorageRoom />
          <p v-if="!storage.overview && storage.reachable && !storage.error" class="storage-reading" role="status"><span class="spin"></span>{{ t("editor.storage.reading") }}</p>
          <StoragePhotos v-else-if="nothing" bare />
          <div v-else-if="storage.overview" class="set-cards">
            <div class="set-list">
              <div class="storage-photos-row">
                <PartLink id="storage-part-photos" icon="image-multiple-outline" tone="violet" :title="t('editor.storage.photos.title')" :summary="photosLine" @open="ui.openStorage('photos')" />
                <div v-if="storage.overview.photos.first.length && storage.online" class="storage-strip" aria-hidden="true" @click="ui.openStorage('photos')">
                  <StoragePicture v-for="key in storage.overview.photos.first" :key="key" :src="storage.smallUrl(key)" />
                </div>
              </div>
              <PartLink v-for="one in storage.overview.plugins" :id="`storage-part-plugin-${one.id}`" :key="one.id" icon="puzzle-outline" tone="yellow" :title="pluginName(one.id)"
                :summary="t(onScreen(one.id) ? 'editor.storage.plugin.summary' : 'editor.storage.plugin.summary_gone', { size: sizeText(one.bytes) })" @open="ui.openStorage(`plugin-${one.id}`)" />
            </div>
            <div class="set-list">
              <PartLink id="storage-part-files" icon="folder" tone="cyan" :title="t('editor.storage.files.title')"
                :summary="storage.overview.others_there ? t('editor.storage.files.summary', { size: sizeText(storage.overview.others) }) : t('editor.storage.files.none')" @open="ui.openStorage('files')" />
            </div>
          </div>
        </template>
      </div>
    </template>
    <!-- Also under the invitation: files that wait for a card that was taken out say so there. -->
    <StorageSending />
  </div>
</template>

<style scoped>
.storage { display: flex; flex-direction: column; gap: 24px; }
.storage > * { flex: none; }
.set-column.wide { max-width: 960px; }
.storage-reading { display: flex; align-items: center; justify-content: center; gap: 10px; padding: 24px; color: var(--muted); font-size: 13px; }
.storage-photos-row:hover { background: var(--surface-2); }
.storage-photos-row :deep(.set-link:hover) { background: none; }
.storage-strip { display: grid; grid-template-columns: repeat(6, minmax(0, 1fr)); gap: 6px; padding: 0 16px 16px 72px; cursor: pointer; }
.storage-strip :deep(.storage-picture) { aspect-ratio: 4 / 3; border-radius: 6px; }
/* On a phone the files on their way lie over the foot of the page: room under it, so its last row can be reached. */
.app.phone .storage.sending { padding-bottom: calc(320px + var(--safe-bottom)); }
.app.phone .storage-strip { grid-template-columns: repeat(4, minmax(0, 1fr)); padding-left: 16px; }
.app.phone .storage-strip > :nth-child(n + 5) { display: none; }
</style>
