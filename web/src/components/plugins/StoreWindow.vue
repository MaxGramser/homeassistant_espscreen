<script setup lang="ts" generic="Item extends { id: string }">
// The window over the store in which the details of one thing stand, a plugin (PluginWindow.vue) or a community board:
// wide enough for its pictures and words, with what to do about it beside them, and on a phone the whole glass. The keys
// at its top go to the next one of the row it was opened from, so somebody can walk through a shelf without closing it.
// Closed, the store is where it was.
import { DialogClose, DialogContent, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from "reka-ui";
import { computed } from "vue";
import { t } from "../../i18n";
import Icon from "../ui/Icon.vue";

// `kind` begins the ids of the window and its keys; `name` says what something of the row is called.
const props = defineProps<{ kind: "plugin" | "board"; item: Item; row?: readonly Item[]; name: (item: Item) => string }>();
const emit = defineEmits<{ close: []; open: [item: Item] }>();

const at = computed(() => (props.row || []).findIndex((item) => item.id === props.item.id));
const beside = (way: 1 | -1) => (at.value < 0 ? undefined : props.row![at.value + way]);
const before = computed(() => beside(-1)), after = computed(() => beside(1));
</script>

<template>
  <DialogRoot :open="true" @update:open="(open: boolean) => { if (!open) emit('close'); }">
    <DialogPortal>
      <DialogOverlay class="pw-shade" />
      <!-- The window itself takes the focus: a ring on its first key would be the first thing somebody sees. -->
      <DialogContent class="store-window" :id="`${kind}-detail`" :aria-describedby="undefined"
        @open-auto-focus.prevent="(event: Event) => (event.currentTarget as HTMLElement | null)?.focus()">
        <DialogTitle class="sr-only">{{ name(item) }}</DialogTitle>
        <div class="pw-bar">
          <template v-if="before || after">
            <button type="button" class="icon-btn" :id="`${kind}-before`" :disabled="!before" :aria-label="t('editor.plugins.store.back')" :title="before && name(before)" @click="before && emit('open', before)"><Icon name="chevron-left" /></button>
            <button type="button" class="icon-btn" :id="`${kind}-after`" :disabled="!after" :aria-label="t('editor.plugins.store.more')" :title="after && name(after)" @click="after && emit('open', after)"><Icon name="chevron-right" /></button>
          </template>
          <DialogClose class="icon-btn pw-close" :id="`${kind}-close`" :aria-label="t('editor.common.close')"><Icon name="close" /></DialogClose>
        </div>
        <div :key="item.id" class="pw-body"><div class="pw-page"><slot /></div></div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>

<style scoped>
.pw-shade { position: fixed; inset: 0; z-index: 70; background: rgba(10, 11, 14, 0.46); animation: pw-in 0.16s ease-out; }
/* One size for every plugin, so nothing jumps on the way to the next one. */
.store-window { position: fixed; inset: 0; z-index: 71; margin: auto; width: min(1080px, calc(100vw - 48px)); height: min(880px, calc(100dvh - 48px));
  display: grid; grid-template-rows: auto minmax(0, 1fr); overflow: hidden; border-radius: 20px; background: var(--surface); box-shadow: 0 0 0 1px var(--line), var(--shadow); outline: none; animation: pw-up 0.22s cubic-bezier(0.2, 0.8, 0.2, 1); }
.pw-bar { display: flex; align-items: center; gap: 2px; padding: 10px 14px 4px; }
.pw-close { margin-left: auto; }
.pw-body { container: store-window / size; overflow-y: auto; overscroll-behavior: contain; }
.pw-page { padding: 4px 32px 40px; }
@keyframes pw-in { from { opacity: 0; } }
@keyframes pw-up { from { opacity: 0; transform: translateY(14px) scale(0.985); } }
@media (max-width: 720px) {
  .store-window { width: 100%; height: 100dvh; border-radius: 0; }
  .pw-page { padding: 2px 18px calc(32px + env(safe-area-inset-bottom, 0px)); }
}
@media (prefers-reduced-motion: reduce) { .pw-shade, .store-window { animation: none; } }
</style>
