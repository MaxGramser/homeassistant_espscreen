<script setup lang="ts">
// The Preview: the screen itself, to walk through. Its own firmware with the layout as it is being edited, on the glass at
// its own size where the window has room, and every tap, hold and swipe does what it does on the screen, the windows of
// the tiles included (FirmwarePreview `walk`, composables/useWalk.ts). Nothing at home switches until the person says so
// here, and that is asked anew each time the Preview opens.
import { useTimeoutFn } from "@vueuse/core";
import { DialogContent, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from "reka-ui";
import { computed, ref } from "vue";
import { useScreenGlass } from "../composables/useScreenGlass";
import { t } from "../i18n";
import { useDocumentStore } from "../stores/document";
import { useScreenStore } from "../stores/screen";
import { useUiStore } from "../stores/ui";
import FirmwarePreview from "./FirmwarePreview.vue";
import Icon from "./ui/Icon.vue";
import SwitchRow from "./ui/SwitchRow.vue";

const ui = useUiStore(), scr = useScreenStore(), doc = useDocumentStore();
const glass = useScreenGlass();
const control = ref(false), ready = ref(false), failed = ref("");
// The page somebody is at in the editor is the one they want to try.
const page = doc.document?.pages[doc.barPage]?.id;
const walk = computed(() => ({ control: control.value, page }));
// Its own pixels where there is room for them, whole where there is not.
const width = computed(() => (glass.value ? `min(${glass.value.width}px, calc(100vw - 64px), calc((100dvh - 232px) * ${glass.value.width / glass.value.height}))` : ""));
// What is said of the last tap, for as long as it takes to read.
const note = ref(""), quiet = useTimeoutFn(() => { note.value = ""; }, 5000, { immediate: false });
function say(text: string) { note.value = text; quiet.start(); }
const close = () => { ui.previewOpen = false; };
</script>

<template>
  <DialogRoot :open="true" @update:open="close">
    <DialogPortal>
      <DialogOverlay class="preview-dim" />
      <!-- A tap in the preview is the screen's: the first thing that takes the focus is the glass's frame, not a button. -->
      <DialogContent class="preview-dialog" :aria-describedby="undefined" @open-auto-focus.prevent>
        <header class="preview-head">
          <DialogTitle class="preview-title"><Icon name="play" />{{ t("editor.preview.title") }}<small>{{ scr.currentScreen?.name }}</small></DialogTitle>
          <button type="button" class="icon-btn" id="preview-close" :aria-label="t('editor.common.close')" @click="close"><Icon name="close" /></button>
        </header>
        <div v-if="glass && !failed" class="preview-stage">
          <div class="preview-glass" :class="{ round: glass.form === 'round' }" :style="{ width, aspectRatio: `${glass.width} / ${glass.height}` }">
            <FirmwarePreview :key="`${scr.selected}:${glass.width}x${glass.height}:${glass.inks}:${glass.form ?? ''}`" :glass="glass" :layout="doc.document" :walk="walk"
              @ready="ready = true" @held="say(t('editor.preview.held'))" @refusal="(message) => say(t('editor.preview.action_error', { message }))"
              @failed="(message, final) => { if (final) failed = message; }" />
            <span v-if="!ready" class="preview-wait" role="status"><span class="spin" aria-hidden="true"></span>{{ t("editor.preview.drawing") }}</span>
          </div>
        </div>
        <p v-else class="preview-failed" role="alert"><b>{{ t("editor.preview.loading.failed") }}</b>{{ failed }}</p>
        <footer class="preview-foot">
          <!-- Both in one place, so the window keeps its height when something is said. -->
          <div class="preview-words">
            <p :class="{ away: note }">{{ t("editor.preview.hint") }}</p>
            <p class="preview-note" role="status">{{ note }}</p>
          </div>
          <SwitchRow v-model="control" class="preview-control" :label="t('editor.preview.control')" :description="t('editor.preview.control_hint')" />
        </footer>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>

<style scoped>
.preview-dim { position: fixed; inset: 0; z-index: 74; background: var(--dim); }
.preview-dialog { position: fixed; z-index: 75; left: 50%; top: 50%; translate: -50% -50%; display: grid; gap: 14px; max-width: calc(100vw - 24px); max-height: calc(100dvh - 24px); overflow: auto;
  padding: 14px 20px 16px; border: 1px solid var(--line); border-radius: 18px; background: var(--surface); color: var(--ink); box-shadow: var(--shadow); }
.preview-dialog:focus { outline: none; }
.preview-head { display: flex; align-items: center; justify-content: space-between; gap: 12px; }
.preview-title { display: flex; align-items: center; gap: 8px; margin: 0; font-size: 15px; font-weight: 600; min-width: 0; }
.preview-title .ui-icon { color: var(--accent); font-size: 18px; }
.preview-title small { font-size: 13px; font-weight: 400; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
/* The glass in the frame a screen has. */
.preview-stage { display: grid; place-items: center; }
.preview-glass { position: relative; box-sizing: content-box; padding: 8px; border-radius: 14px; background: #16181d; overflow: hidden; }
.preview-glass > .firmware-preview { border-radius: 7px; overflow: hidden; line-height: 0; }
.preview-glass.round, .preview-glass.round > .firmware-preview { border-radius: 50%; }
.preview-glass :deep(canvas) { display: block; width: 100%; height: auto; }
.preview-wait { position: absolute; inset: 0; display: flex; align-items: center; justify-content: center; gap: 10px; color: #e8eaee; background: #16181d; font-size: 14px; }
/* The words under it take the width of the glass, never the other way round. */
.preview-foot { display: grid; gap: 6px; width: 0; min-width: 100%; }
.preview-words { display: grid; }
.preview-words > p { grid-area: 1 / 1; margin: 0; font-size: 13px; line-height: 1.45; color: var(--muted); }
.preview-words > .away { visibility: hidden; }
.preview-words > .preview-note { color: var(--ink); }
.preview-failed { display: grid; gap: 6px; max-width: 420px; margin: 24px 0; font-size: 13.5px; color: var(--ink-2); }
@media (max-width: 720px) { .preview-dialog { padding: 12px 12px 14px; } }
</style>
