<script setup lang="ts">
// A screen's Wi-Fi beside its name: the bars its own top bar would draw (model/screen-link.ts).
import { computed } from "vue";
import { t } from "../i18n";
import { linkMark } from "../model/screen-link";
import type { Screen } from "../types";
const props = defineProps<{ screen: Screen }>();
const mark = computed(() => linkMark(props.screen));
const words = computed(() => `${t("editor.link.label")}: ${mark.value?.text}`);
</script>

<template><span v-if="mark" class="mdi link-mark" :class="{ warn: mark.warn }" role="img" :aria-label="words" :title="words">{{ mark.glyph }}</span></template>
