<script setup lang="ts">
// The screensaver's clock as it is set up now, on the screen's own glass: the firmware draws it (SaverPicture.vue) from
// the message the add-on would send the screen for this choice, so its face, its row of entities with their values and a
// plugin's face are the screen's own. The plain clock stands there until the add-on has answered. `face` is a plugin's
// face to look at before it is chosen. A plugin without code for the preview (it brings hardware, or makes entities of its
// own) shows by its icon, as its tile does.
import { computed, ref, watch } from "vue";
import { send } from "../api";
import { answered } from "../model/within";
import { glyph } from "../model/topbar";
import { saverChoice, useScreenStore } from "../stores/screen";
import { useScreensaverStore } from "../stores/screensaver";
import { usePluginCodeStore } from "../stores/plugin-code";
import { usePluginsStore } from "../stores/plugins";
import { useUiStore } from "../stores/ui";
import type { PluginSaverKey } from "../types";
import type { SaverPacket } from "../wasm/saver";
import SaverPicture from "./SaverPicture.vue";

const props = defineProps<{ height?: number; face?: PluginSaverKey }>();
const scr = useScreenStore(), screensaver = useScreensaverStore(), ui = useUiStore(), plugins = usePluginsStore(), code = usePluginCodeStore();
const pluginFace = computed(() => props.face ?? screensaver.clockPluginFace);
const drawable = computed(() => !pluginFace.value || code.drawnBy(scr.currentScreen, pluginFace.value) !== null);
const icon = computed(() => { const known = pluginFace.value ? plugins.saverOf(pluginFace.value) : undefined; return known?.saver.icon || known?.plugin.icon || "F0150"; });
// This choice with the clock as its only step: what plays now is another step's, and no part of this picture.
const asked = computed(() => (drawable.value && screensaver.saver && scr.currentScreen && !scr.currentScreen.virtual
  ? { screen: scr.currentScreen.id, screensaver: { ...saverChoice(screensaver.saver), ...(props.face ? { face: props.face } : {}), show: true, off: screensaver.savedOrder.filter((step) => step !== "clock") } } : null));
const told = ref<{ for: string; packet: SaverPacket } | null>(null);
const minute = computed(() => Math.floor(ui.now / 60000));
const question = computed(() => JSON.stringify(asked.value));
watch([question, minute], async ([body]) => {
  if (!asked.value) return;
  const packet = await answered(15000, (signal) => send<SaverPacket>("firmware-preview/saver", "POST", asked.value, { signal })).catch(() => null);
  if (packet && question.value === body) told.value = { for: body, packet };
}, { immediate: true });
const packet = computed(() => (told.value?.for === question.value ? told.value.packet : pluginFace.value ? null : screensaver.facePacket(screensaver.face)));
const live = computed(() => !props.face && (Boolean(pluginFace.value) || (packet.value?.cf as { s?: number } | undefined)?.s === 1));
</script>

<template>
  <div class="saver-glass" aria-hidden="true" :style="{ aspectRatio: screensaver.glassRatio, ...(height ? { height: `${height}px` } : { width: '100%' }) }">
    <SaverPicture :packet="packet" :live="live"><span class="mdi">{{ glyph(icon) }}</span></SaverPicture>
  </div>
</template>

<style scoped>
.saver-glass { justify-self: center; width: auto; max-width: 100%; overflow: hidden; border-radius: 10px; background: #000; }
.saver-glass .mdi { font-size: 28px; opacity: 0.6; }
</style>
