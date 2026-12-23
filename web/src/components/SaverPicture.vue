<script setup lang="ts">
// The screensaver on the open screen's glass, drawn by its own firmware (wasm/saver.ts) from the message a screen gets:
// the clock as it is set up, or one of the faces it may have. It follows its minute, and its second where something on it
// has a hand for that (`live`). Until it is drawn, and where a browser cannot, the glass is dark with the slot over it.
import { useElementVisibility, useIntervalFn } from "@vueuse/core";
import { computed, onBeforeUnmount, ref, shallowRef, watch } from "vue";
import { useScreenGlass } from "../composables/useScreenGlass";
import { letGo } from "../model/canvas-room";
import { useInventoryStore } from "../stores/inventory";
import { usePluginCodeStore } from "../stores/plugin-code";
import { useUiStore } from "../stores/ui";
import { drawSaver, type SaverPacket } from "../wasm/saver";
import CanvasPicture from "./CanvasPicture.vue";

const props = defineProps<{ packet: SaverPacket | null; live?: boolean }>();
const glass = useScreenGlass();
const code = usePluginCodeStore(), inv = useInventoryStore(), ui = useUiStore();
const shown = ref<HTMLElement | null>(null);
const visible = useElementVisibility(shown);
const source = shallowRef(document.createElement("canvas"));
const stamp = ref(0);
const minute = computed(() => Math.floor(ui.now / 60000));
let asked = 0;
async function draw() {
  const now = glass.value, packet = props.packet, mine = ++asked;
  if (!now || !packet || !visible.value) return;
  const room = { glass: now, plugins: await code.codeFor(now.pluginsOf), language: inv.inventory.language?.effective || "en" };
  // A canvas of its own for each drawing: a later question may be answered first, and only the last one shows.
  const into = document.createElement("canvas");
  if (await drawSaver(room, packet, new Date(), into) && mine === asked) { letGo(source.value); source.value = into; stamp.value += 1; }
  else letGo(into);
}
onBeforeUnmount(() => { asked += 1; letGo(source.value); });
watch([glass, () => JSON.stringify(props.packet), minute, visible], draw, { immediate: true });
const seconds = useIntervalFn(draw, 1000, { immediate: false });
watch(() => props.live && visible.value, (on) => (on ? seconds.resume() : seconds.pause()), { immediate: true });
</script>

<template>
  <span ref="shown" class="saver-picture" :style="glass ? { aspectRatio: `${glass.width} / ${glass.height}` } : undefined" aria-hidden="true">
    <CanvasPicture v-if="stamp && glass" :source="source" :stamp="stamp" :width="glass.width" :height="glass.height" />
    <slot v-else />
  </span>
</template>

<style scoped>
.saver-picture { display: grid; place-items: center; width: 100%; background: #000; color: #fff; overflow: hidden; }
.saver-picture canvas { display: block; width: 100%; }
</style>
