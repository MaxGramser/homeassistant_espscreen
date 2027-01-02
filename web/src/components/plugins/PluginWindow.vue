<script setup lang="ts">
// A plugin's details (PluginDetail) in the store's window (StoreWindow.vue).
// Setting the plugin aside (or taking it off) closes it: the tray with what is ready to install opens in the corner.
import { computed, watch } from "vue";
import { text, type Plugin } from "../../model/plugins";
import type { Screen } from "../../types";
import { usePluginsStore } from "../../stores/plugins";
import PluginDetail from "../PluginDetail.vue";
import StoreWindow from "./StoreWindow.vue";

const plugins = usePluginsStore();
const props = defineProps<{ plugin: Plugin; screen?: Screen | null; row?: readonly Plugin[] }>();
const emit = defineEmits<{ close: []; open: [plugin: Plugin] }>();

const changes = computed(() => plugins.realScreens()
  .filter((screen) => plugins.isSetAside(screen, props.plugin.id) || plugins.isTakingOff(screen, props.plugin.id)).length);
watch(() => [props.plugin.id, changes.value] as const, ([id, now], [was, then]) => { if (id === was && now > then) emit("close"); });
</script>

<template>
  <StoreWindow kind="plugin" :item="plugin" :row="row" :name="(one) => text(one.name)" @open="(one) => emit('open', one)" @close="emit('close')">
    <PluginDetail :plugin="plugin" :screen="screen" @close="emit('close')" />
  </StoreWindow>
</template>
