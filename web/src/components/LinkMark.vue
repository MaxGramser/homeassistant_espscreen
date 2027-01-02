<script setup lang="ts">
// A screen's connection beside its name: the bars or the plug its own top bar would draw (model/screen-link.ts).
import { computed } from "vue";
import { linkMark } from "../model/screen-link";
import type { Screen } from "../types";
const props = defineProps<{ screen: Screen }>();
const mark = computed(() => linkMark(props.screen));
const words = computed(() => `${mark.value?.label}: ${mark.value?.text}`);
</script>

<template><span v-if="mark" class="mdi link-mark" :class="{ warn: mark.warn }" role="img" :aria-label="words" :title="words">{{ mark.glyph }}</span></template>
