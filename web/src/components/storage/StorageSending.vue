<script setup lang="ts">
// The files on their way to the card: one line each with how far it is and a cross, over them how many are there already.
// It stands at the foot of every part of the tab, so one can look around meanwhile, and folds to its head.
import { computed, ref } from "vue";
import { t } from "../../i18n";
import { ended, progressOf, progressOfAll, type Send } from "../../model/storage";
import { useStorageStore } from "../../stores/storage";
import Icon from "../ui/Icon.vue";
import ProgressRing from "../ui/ProgressRing.vue";
import StoragePicture from "./StoragePicture.vue";

const storage = useStorageStore();
const open = ref(true);
const done = computed(() => storage.here.filter((one) => one.state === "done").length);
const failed = computed(() => storage.here.filter((one) => one.state === "failed").length);
const busy = computed(() => storage.here.some((one) => !ended(one)));
const all = computed(() => storage.here.length);
const title = computed(() => (busy.value || !failed.value ? t("editor.storage.send.title", { done: done.value, all: all.value }) : t("editor.storage.send.failed", { n: failed.value }, failed.value)));
const line = computed(() => (busy.value ? t("editor.storage.send.keep_open") : ""));
function word(one: Send) {
  if (one.error) return one.error;
  if (one.state === "receiving") return t(one.album ? "editor.storage.send.making" : "editor.storage.send.receiving");
  if (one.state === "sending") return t("editor.storage.send.sending", { percent: one.percent });
  return t(`editor.storage.send.${one.state}`);
}
// What turns has no number of its own: a photo that is made ready, a file that is read back.
const ringOf = (one: Send) => (one.state === "making" || one.state === "checking" ? null : one.state === "queued" ? 0 : Math.max(4, progressOf(one)));
</script>

<template>
  <section v-if="all" id="storage-sending" class="send" :aria-label="t('editor.storage.send.label')">
    <div class="send-bar" aria-hidden="true"><i :style="{ width: `${progressOfAll(storage.here)}%` }"></i></div>
    <div class="send-head">
      <div class="send-tx" role="status"><b>{{ title }}</b><small v-if="line">{{ line }}</small></div>
      <button type="button" class="icon-btn" :aria-expanded="open" :aria-label="t(open ? 'editor.common.collapse' : 'editor.common.expand')" @click="open = !open"><Icon :name="open ? 'chevron-down' : 'chevron-up'" /></button>
      <button v-if="busy" id="storage-stop" type="button" class="btn quiet" @click="storage.stop()">{{ t("editor.storage.send.stop") }}</button>
      <button v-else type="button" class="icon-btn" :aria-label="t('editor.common.close')" @click="storage.stop()"><Icon name="close" /></button>
    </div>
    <div v-if="open" class="send-list" role="list">
      <div v-for="one in storage.here" :key="one.id" class="send-row" role="listitem" :data-state="one.state">
        <StoragePicture :src="one.picture" :icon="one.album ? 'image-multiple-outline' : 'file-outline'" />
        <div class="send-name"><b>{{ one.name }}</b><small :class="{ bad: one.state === 'failed', warn: one.error && one.state !== 'failed' }">{{ word(one) }}</small></div>
        <Icon v-if="one.state === 'done'" name="check-circle" class="ok" />
        <Icon v-else-if="one.state === 'failed'" name="alert-circle-outline" class="no" />
        <ProgressRing v-else :percent="ringOf(one)" :size="18" :label="word(one)" />
        <button type="button" class="icon-btn" :class="{ off: one.state === 'done' }" :disabled="one.state === 'done'" :aria-label="t('editor.storage.send.cancel', { name: one.name })" @click="storage.cancel(one)"><Icon name="close" /></button>
      </div>
    </div>
  </section>
</template>

<style scoped>
.send { position: sticky; bottom: 0; z-index: 5; width: 100%; max-width: 600px; margin-inline: auto; overflow: hidden; background: var(--surface); border: 1px solid var(--line-strong); border-radius: 14px; box-shadow: var(--pop-shadow); }
.send-bar { height: 3px; background: var(--seg); }
.send-bar i { display: block; height: 100%; background: var(--accent); transition: width 0.3s; }
.send-head { display: flex; align-items: center; gap: 10px; padding: 10px 10px 10px 14px; }
.send-tx { flex: 1; min-width: 0; }
.send-tx b { display: block; font-size: 13.5px; font-weight: 600; }
.send-tx small { font-size: 12.5px; }
.send-head .btn { padding: 8px 14px; font-size: 13px; }
.send-list { max-height: 206px; overflow: auto; padding: 4px 0 6px; border-top: 1px solid var(--line); }
.send-row { display: grid; grid-template-columns: 34px minmax(0, 1fr) auto 32px; align-items: center; gap: 10px; padding: 5px 8px 5px 14px; }
.send-row :deep(.storage-picture) { width: 34px; height: 34px; border-radius: 6px; font-size: 18px; }
.send-name b { display: block; font-size: 13px; font-weight: 500; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.send-name small { font-size: 12px; }
.send-name small.bad { color: var(--danger); }
.send-name small.warn { color: var(--warn); }
.ok { color: var(--good); font-size: 19px; }
.no { color: var(--danger); font-size: 19px; }
.icon-btn.off { visibility: hidden; }
.app.phone .send { position: fixed; left: 8px; right: 8px; bottom: calc(8px + var(--safe-bottom)); width: auto; }
.app.phone .send .icon-btn { width: 44px; height: 44px; }
.app.phone .send-row { grid-template-columns: 34px minmax(0, 1fr) auto 44px; }
.app.phone .send-head .btn { min-height: 44px; }
@media (prefers-reduced-motion: reduce) { .send-bar i { transition: none; } }
</style>
