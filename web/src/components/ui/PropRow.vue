<script setup lang="ts">
// One setting of the inspector (app 0.4.32): its name on the left, the value on the right. `stack` puts a wide value (swatches, a list of icons) under the name instead, and
// a value too long to stand beside its name goes there by itself. A `hint` is the same (i) as on every other row.
import HelpTip from "../HelpTip.vue";
defineProps<{ label: string; hint?: string; stack?: boolean; for?: string }>();
</script>

<template>
  <div class="prop" :class="{ stack }">
    <span class="prop-label">
      <label v-if="$props.for" :for="$props.for">{{ label }}</label><span v-else>{{ label }}</span>
      <HelpTip v-if="hint" :text="hint" />
      <span v-if="$slots.aside" class="prop-aside"><slot name="aside" /></span>
    </span>
    <div class="prop-value"><slot /></div>
    <div v-if="$slots.note" class="prop-note"><slot name="note" /></div>
  </div>
</template>
