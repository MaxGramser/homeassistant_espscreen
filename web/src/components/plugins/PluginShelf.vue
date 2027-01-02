<script setup lang="ts">
// A shelf of the store: a title, and its cards in one row that slides, with the next one peeking in so it is plain that
// there are more. Keys on a wide window, a finger or a trackpad anywhere.
import { useResizeObserver, useScroll } from "@vueuse/core";
import { computed, onUpdated, ref } from "vue";
import { t } from "../../i18n";
import Icon from "../ui/Icon.vue";

defineProps<{ title: string; note?: string }>();
const row = ref<HTMLElement | null>(null);
const { x, arrivedState, measure } = useScroll(row, { behavior: "smooth" });
// The keys are there while the row is longer than its place.
useResizeObserver(row, () => measure());
onUpdated(() => measure());
const slides = computed(() => !(arrivedState.left && arrivedState.right));
function slide(way: 1 | -1) { if (row.value) x.value = Math.max(0, x.value + way * Math.max(280, row.value.clientWidth * 0.85)); }
</script>

<template>
  <section class="store-shelf">
    <header class="shelf-head">
      <h3>{{ title }}</h3>
      <small v-if="note">{{ note }}</small>
      <span v-if="slides" class="shelf-keys">
        <button type="button" class="icon-btn" :disabled="arrivedState.left" :aria-label="`${title}: ${t('editor.plugins.store.back')}`" @click="slide(-1)"><Icon name="chevron-left" /></button>
        <button type="button" class="icon-btn" :disabled="arrivedState.right" :aria-label="`${title}: ${t('editor.plugins.store.more')}`" @click="slide(1)"><Icon name="chevron-right" /></button>
      </span>
    </header>
    <div ref="row" class="shelf-row" role="list"><slot /></div>
  </section>
</template>
