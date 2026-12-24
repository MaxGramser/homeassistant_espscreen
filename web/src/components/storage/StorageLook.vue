<script setup lang="ts">
// One photo of the card, large (Reka UI's Dialog): its small picture at once and the photo over it when the screen has
// sent it, the keys to the one before and after, and Delete.
import { DialogContent, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from "reka-ui";
import { computed, ref, watch } from "vue";
import { t } from "../../i18n";
import { dayText, sizeText, type Entry } from "../../model/storage";
import Icon from "../ui/Icon.vue";

const props = defineProps<{ entry: Entry; src: string; small: string; steps: boolean; still?: boolean }>();
const emit = defineEmits<{ close: []; step: [by: number]; remove: [] }>();
const state = ref<"loading" | "there" | "none">("loading");
watch(() => props.src, () => { state.value = "loading"; });
const line = computed(() => [sizeText(props.entry.size), dayText(props.entry.at)].filter(Boolean).join(" · "));
function key(event: KeyboardEvent) {
  if (!props.steps || (event.key !== "ArrowLeft" && event.key !== "ArrowRight")) return;
  event.preventDefault();
  emit("step", event.key === "ArrowLeft" ? -1 : 1);
}
</script>

<template>
  <DialogRoot :open="true" @update:open="(open: boolean) => { if (!open) emit('close'); }">
    <DialogPortal>
      <DialogOverlay class="look-dim" />
      <DialogContent class="look" :aria-describedby="undefined" @keydown="key">
        <header>
          <div><DialogTitle as="b">{{ entry.name }}</DialogTitle><small>{{ line }}</small></div>
          <button type="button" class="icon-btn" :aria-label="t('editor.common.close')" @click="emit('close')"><Icon name="close" /></button>
        </header>
        <div class="stage" @click.self="emit('close')">
          <img v-if="state !== 'there'" :key="small" class="small" :src="small" alt="" />
          <img v-if="state !== 'none'" :key="src" :class="{ waits: state !== 'there' }" :src="src" :alt="entry.name" @load="state = 'there'" @error="state = 'none'" />
          <span v-if="state === 'loading'" class="spin" role="status" :aria-label="t('editor.common.loading')"></span>
          <p v-if="state === 'none'" role="status">{{ t("editor.storage.photos.no_picture") }}</p>
        </div>
        <footer>
          <button v-if="steps" type="button" class="icon-btn" :aria-label="t('editor.storage.photos.before')" @click="emit('step', -1)"><Icon name="chevron-left" /></button>
          <button type="button" class="btn" id="storage-look-delete" @click="emit('remove')"><Icon name="delete-outline" />{{ t("editor.storage.delete.yes") }}</button>
          <button v-if="steps" type="button" class="icon-btn" :aria-label="t('editor.storage.photos.after')" @click="emit('step', 1)"><Icon name="chevron-right" /></button>
        </footer>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>

<style scoped>
.look-dim { position: fixed; inset: 0; z-index: 70; background: rgba(0, 0, 0, 0.88); }
.look { position: fixed; inset: 0; z-index: 71; display: grid; grid-template-rows: auto minmax(0, 1fr) auto; color: #fff; padding-bottom: var(--safe-bottom); }
.look:focus { outline: none; }
header, footer { display: flex; align-items: center; gap: 10px; padding: 12px 16px; }
header div { flex: 1; min-width: 0; }
header b { display: block; font-size: 14px; font-weight: 600; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
header small { color: #bbb; font-size: 12.5px; }
footer { justify-content: center; }
.icon-btn, .btn { color: #fff; background: rgba(255, 255, 255, 0.13); border: 0; }
.icon-btn { width: 44px; height: 44px; border-radius: 50%; font-size: 20px; }
.btn { min-height: 44px; padding: 9px 16px; font-size: 13px; }
.icon-btn:hover, .btn:hover { background: rgba(255, 255, 255, 0.24); color: #fff; }
.stage { display: grid; place-items: center; min-height: 0; padding: 0 16px; }
.stage > * { grid-area: 1 / 1; }
.stage img { max-width: 100%; max-height: 100%; min-height: 0; border-radius: 8px; object-fit: contain; }
.stage .small { width: min(100%, 720px); height: 100%; filter: blur(6px); opacity: 0.7; }
.stage .waits { opacity: 0; }
.stage p { background: rgba(0, 0, 0, 0.6); padding: 8px 14px; border-radius: 8px; font-size: 13.5px; }
</style>
