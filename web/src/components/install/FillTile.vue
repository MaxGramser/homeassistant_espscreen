<script setup lang="ts">
// One large tile that fills as far as the work is, as a screen shows its own update:
// what happens now in large words, how far it is, and the tile itself as the bar. While nothing can be counted the
// tile breathes, so it is never mistaken for one that hangs; it stands still when it waits for a person.
defineProps<{ label?: string; percent: number; counted: boolean; state: "busy" | "still" | "failed" | "done" }>();
</script>

<template>
  <div class="fill-tile" :class="[state, { breathing: state === 'busy' && !counted }]">
    <div class="fill-tile-bar" role="progressbar" :aria-valuenow="percent" aria-valuemin="0" aria-valuemax="100" aria-labelledby="progress-title">
      <i :style="{ transform: `scaleX(${state === 'done' ? 1 : percent / 100})` }"></i>
    </div>
    <span class="fill-tile-label">{{ label }}</span>
    <svg v-if="state === 'done'" class="fill-tile-check" viewBox="0 0 24 24" aria-hidden="true"><path d="M5 12.5l4.6 4.6L19.5 7" /></svg>
    <span v-else-if="percent" class="fill-tile-percent">{{ percent }} %</span>
    <slot />
  </div>
</template>
