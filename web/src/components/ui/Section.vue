<script setup lang="ts">
// A group of settings in the inspector: a title over a card of rows, so the drawer reads as a few questions instead of
// one long list. The `foot` slot takes what is said of the whole group, under the card. A group that is rarely needed can fold away, and then remembers nothing: it opens folded each time,
// unless `open` says it has something to show; when that comes later (a value filled in from elsewhere) it opens then.
import { ref, watch } from "vue";
import Icon from "./Icon.vue";
import HelpTip from "../HelpTip.vue";
const props = defineProps<{ title?: string; aside?: string; hint?: string; foldable?: boolean; open?: boolean }>();
const shown = ref(!props.foldable || props.open);
watch(() => props.open, (open) => { if (open) shown.value = true; });
</script>

<template>
  <section class="insp-sec" :class="{ folded: !shown }">
    <component v-if="title" :is="foldable ? 'button' : 'div'" class="insp-sec-head" v-bind="foldable ? { type: 'button', 'aria-expanded': shown ? 'true' : 'false' } : {}" @click="foldable && (shown = !shown)">
      <h3>{{ title }}</h3>
      <HelpTip v-if="hint" :text="hint" />
      <small v-if="aside">{{ aside }}</small>
      <Icon v-if="foldable" name="chevron-down" class="insp-sec-chevron" />
    </component>
    <div v-if="shown && $slots.default" class="insp-sec-body"><slot /></div>
    <div v-if="shown && $slots.foot" class="insp-sec-foot"><slot name="foot" /></div>
  </section>
</template>
