<script setup lang="ts">
// A plugin's details (PluginDetail) in a window of their own over the store: wide enough for its screens and its README,
// with what to do about it beside them, and on a phone the whole glass. The keys at its top go to the next plugin of the
// row it was opened from, so somebody can walk through a shelf without closing it. Closed, the store is where it was.
// Setting the plugin aside (or taking it off) closes it: the tray with what is ready to install opens in the corner.
import { DialogClose, DialogContent, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from "reka-ui";
import { computed, watch } from "vue";
import { t } from "../../i18n";
import { text, type Plugin } from "../../model/plugins";
import type { Screen } from "../../types";
import { usePluginsStore } from "../../stores/plugins";
import PluginDetail from "../PluginDetail.vue";
import Icon from "../ui/Icon.vue";

const plugins = usePluginsStore();
const props = defineProps<{ plugin: Plugin; screen?: Screen | null; row?: readonly Plugin[] }>();
const emit = defineEmits<{ close: []; open: [plugin: Plugin] }>();

const at = computed(() => (props.row || []).findIndex((plugin) => plugin.id === props.plugin.id));
const beside = (way: 1 | -1) => (at.value < 0 ? undefined : props.row![at.value + way]);
const before = computed(() => beside(-1)), after = computed(() => beside(1));

const changes = computed(() => plugins.realScreens()
  .filter((screen) => plugins.isSetAside(screen, props.plugin.id) || plugins.isTakingOff(screen, props.plugin.id)).length);
watch(() => [props.plugin.id, changes.value] as const, ([id, now], [was, then]) => { if (id === was && now > then) emit("close"); });
</script>

<template>
  <DialogRoot :open="true" @update:open="(open: boolean) => { if (!open) emit('close'); }">
    <DialogPortal>
      <DialogOverlay class="pw-shade" />
      <!-- The window itself takes the focus: a ring on its first key would be the first thing somebody sees. -->
      <DialogContent class="plugin-window" id="plugin-detail" :aria-describedby="undefined"
        @open-auto-focus.prevent="(event: Event) => (event.currentTarget as HTMLElement | null)?.focus()">
        <DialogTitle class="sr-only">{{ text(plugin.name) }}</DialogTitle>
        <div class="pw-bar">
          <template v-if="before || after">
            <button type="button" class="icon-btn" id="plugin-before" :disabled="!before" :aria-label="t('editor.plugins.store.back')" :title="before && text(before.name)" @click="before && emit('open', before)"><Icon name="chevron-left" /></button>
            <button type="button" class="icon-btn" id="plugin-after" :disabled="!after" :aria-label="t('editor.plugins.store.more')" :title="after && text(after.name)" @click="after && emit('open', after)"><Icon name="chevron-right" /></button>
          </template>
          <DialogClose class="icon-btn pw-close" id="plugin-close" :aria-label="t('editor.common.close')"><Icon name="close" /></DialogClose>
        </div>
        <div :key="plugin.id" class="pw-body"><div class="pw-page"><PluginDetail :plugin="plugin" :screen="screen" @close="emit('close')" /></div></div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>

<style scoped>
.pw-shade { position: fixed; inset: 0; z-index: 70; background: rgba(10, 11, 14, 0.46); animation: pw-in 0.16s ease-out; }
/* One size for every plugin, so nothing jumps on the way to the next one. */
.plugin-window { position: fixed; inset: 0; z-index: 71; margin: auto; width: min(1080px, calc(100vw - 48px)); height: min(880px, calc(100dvh - 48px));
  display: grid; grid-template-rows: auto minmax(0, 1fr); overflow: hidden; border-radius: 20px; background: var(--surface); box-shadow: 0 0 0 1px var(--line), var(--shadow); outline: none; animation: pw-up 0.22s cubic-bezier(0.2, 0.8, 0.2, 1); }
.pw-bar { display: flex; align-items: center; gap: 2px; padding: 10px 14px 4px; }
.pw-close { margin-left: auto; }
.pw-body { container: plugin-window / size; overflow-y: auto; overscroll-behavior: contain; }
.pw-page { padding: 4px 32px 40px; }
@keyframes pw-in { from { opacity: 0; } }
@keyframes pw-up { from { opacity: 0; transform: translateY(14px) scale(0.985); } }
@media (max-width: 720px) {
  .plugin-window { width: 100%; height: 100dvh; border-radius: 0; }
  .pw-page { padding: 2px 18px calc(32px + env(safe-area-inset-bottom, 0px)); }
}
@media (prefers-reduced-motion: reduce) { .pw-shade, .plugin-window { animation: none; } }
</style>
