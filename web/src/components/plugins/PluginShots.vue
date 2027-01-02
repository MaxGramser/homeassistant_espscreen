<script setup lang="ts">
// The screens that run a plugin, in its details: a row that slides, each on a frame of its own, and large over the page
// at a tap. What stands in its slot shows when there are none, or none could be fetched. The plugins repository makes them from the real firmware with the plugin in it (plugins/shots.py).
import { onKeyStroke } from "@vueuse/core";
import { DialogClose, DialogContent, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from "reka-ui";
import { computed, ref } from "vue";
import { t } from "../../i18n";
import { text, type Plugin } from "../../model/plugins";
import type { PluginShot } from "../../model/plugin-store";
import Icon from "../ui/Icon.vue";

const props = defineProps<{ plugin: Plugin }>();
const failed = ref<string[]>([]);
const shots = computed(() => (props.plugin.shots || []).filter((shot) => !failed.value.includes(shot.url)));
const at = ref<number | null>(null);
const large = computed(() => (at.value === null ? null : shots.value[at.value] || null));
const about = (shot: PluginShot) => t(`editor.plugins.shots.${shot.kind}`);
const go = (way: number) => { if (at.value !== null) at.value = (at.value + way + shots.value.length) % shots.value.length; };
onKeyStroke("ArrowRight", () => go(1));
onKeyStroke("ArrowLeft", () => go(-1));
</script>

<template>
  <div v-if="shots.length" class="shots" id="plugin-shots" role="list" :aria-label="t('editor.plugins.shots.label', { name: text(plugin.name) })">
    <figure v-for="(shot, i) in shots" :key="shot.url" role="listitem">
      <button type="button" class="shot" :aria-label="`${about(shot)}: ${t('editor.plugins.shots.large')}`" @click="at = i">
        <img :src="shot.url" :width="shot.width" :height="shot.height" alt="" loading="lazy" decoding="async" @error="failed.push(shot.url)" />
      </button>
      <figcaption>{{ about(shot) }}</figcaption>
    </figure>
    <DialogRoot :open="Boolean(large)" @update:open="(open: boolean) => { if (!open) at = null; }">
      <DialogPortal>
        <DialogOverlay class="shots-shade" />
        <DialogContent v-if="large" class="shots-large" :aria-describedby="undefined" @click.self="at = null">
          <DialogTitle class="sr-only">{{ text(plugin.name) }}: {{ about(large) }}</DialogTitle>
          <button v-if="shots.length > 1" type="button" class="icon-btn" :aria-label="t('editor.plugins.store.back')" @click="go(-1)"><Icon name="chevron-left" /></button>
          <span v-else></span>
          <span class="shot"><img :key="large.url" :src="large.url" :width="large.width" :height="large.height" :alt="about(large)" /></span>
          <button v-if="shots.length > 1" type="button" class="icon-btn" :aria-label="t('editor.plugins.store.more')" @click="go(1)"><Icon name="chevron-right" /></button>
          <DialogClose class="icon-btn shots-close" :aria-label="t('editor.common.close')"><Icon name="close" /></DialogClose>
        </DialogContent>
      </DialogPortal>
    </DialogRoot>
  </div>
  <slot v-else />
</template>

<style scoped>
.shots { display: flex; align-items: flex-start; gap: 14px; padding: 2px 1px 4px; overflow-x: auto; scroll-snap-type: x proximity; scrollbar-width: none; }
.shots::-webkit-scrollbar { display: none; }
.shots figure { flex: none; display: grid; justify-items: start; gap: 6px; margin: 0; scroll-snap-align: start; }
.shots figcaption { font-size: 11.5px; color: var(--muted); }
/* The screen's own dark edge, as the covers draw it. */
.shot { display: block; padding: 6px; border-radius: 14px; background: #17181a; box-shadow: 0 1px 2px rgba(20, 24, 40, 0.2), 0 0 0 1px var(--line); line-height: 0; }
.shots .shot { cursor: zoom-in; transition: transform 0.15s; }
.shots .shot:hover { transform: translateY(-1px); }
.shot img { display: block; border-radius: 9px; object-fit: contain; }
.shots .shot img { height: 300px; width: auto; max-width: 520px; }
@container plugin-window (max-width: 760px) { .shots .shot img { height: 210px; max-width: 290px; } }
.shots-shade { position: fixed; inset: 0; z-index: 90; background: rgba(10, 11, 14, 0.72); }
.shots-large { position: fixed; inset: 0; z-index: 91; display: grid; grid-template-columns: 44px minmax(0, auto) 44px; align-items: center; justify-content: center; gap: 12px; padding: 24px; outline: none; }
.shots-large .shot img { width: auto; height: auto; max-width: 100%; max-height: calc(100dvh - 96px); }
.shots-large .icon-btn { width: 44px; height: 44px; border-radius: 50%; color: #fff; background: rgba(255, 255, 255, 0.14); }
.shots-large .icon-btn:hover { background: rgba(255, 255, 255, 0.26); color: #fff; }
.shots-large .shots-close { position: absolute; top: 18px; right: 18px; }
@media (max-width: 640px) {
  .shots-large { grid-template-columns: minmax(0, auto); padding: 12px; }
  .shots-large > .icon-btn:not(.shots-close), .shots-large > span:empty { display: none; }
}
@media (prefers-reduced-motion: reduce) { .shots .shot { transition: none; } }
</style>
