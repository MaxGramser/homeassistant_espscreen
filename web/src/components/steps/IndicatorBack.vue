<script setup lang="ts">
// The back of a SenseCAP Indicator with its stand, as someone sees it who plugs something in: the two white ports behind
// the stand and the USB-C port between them, and which of the two is meant (docs/SENSECAP_INDICATOR.md, "The sensors").
defineProps<{ alt: string; here: string; state: "waiting" | "wrong" | "found" }>();
</script>

<template>
  <svg class="back" :class="state" viewBox="0 0 360 300" role="img" :aria-label="alt">
    <rect class="case" x="60" y="10" width="240" height="252" rx="22" />
    <!-- The hole it hangs from, and the vents. -->
    <path class="line" d="M180 52a9 9 0 0 1 9 9v10a14 14 0 1 1-18 0V61a9 9 0 0 1 9-9Z" />
    <g class="dot"><circle v-for="n in 9" :key="n" :cx="256 + ((n - 1) % 3) * 10" :cy="58 + Math.floor((n - 1) / 3) * 10" r="1.8" /></g>
    <!-- The stand, with the opening the ports are in. -->
    <path class="stand" d="M56 146h248a8 8 0 0 1 8 8v114a22 22 0 0 1-22 22H70a22 22 0 0 1-22-22V154a8 8 0 0 1 8-8Zm42 16v66a14 14 0 0 0 14 14h136a14 14 0 0 0 14-14v-66Z" fill-rule="evenodd" />
    <g class="port left">
      <rect x="112" y="186" width="42" height="24" rx="4" /><path d="M120 192v10M129 192v10M137 192v10M146 192v10" />
    </g>
    <g class="usb"><rect x="166" y="192" width="28" height="12" rx="6" /><path d="M180 204v92" /></g>
    <g class="port right">
      <rect class="spot" x="198" y="178" width="58" height="40" rx="11" />
      <rect x="206" y="186" width="42" height="24" rx="4" /><path d="M214 192v10M223 192v10M231 192v10M240 192v10" />
    </g>
    <g v-if="state !== 'found'" class="here">
      <path d="M227 168v-26m-9 17 9 9 9-9" />
      <text x="227" y="132" text-anchor="middle">{{ here }}</text>
    </g>
  </svg>
</template>

<style scoped>
.back { width: min(330px, 100%); height: auto; }
.case { fill: var(--surface-2); stroke: color-mix(in srgb, var(--muted) 45%, transparent); stroke-width: 2; }
.stand { fill: var(--surface); stroke: color-mix(in srgb, var(--muted) 45%, transparent); stroke-width: 2; }
.line { fill: none; stroke: color-mix(in srgb, var(--muted) 45%, transparent); stroke-width: 2; }
.dot { fill: var(--muted); opacity: 0.5; }
.port rect { fill: #fff; stroke: var(--muted); stroke-width: 2; }
.port path { stroke: #8a8f98; stroke-width: 2.4; stroke-linecap: round; }
.usb rect { fill: var(--ink-2); }
.usb path { stroke: var(--ink-2); stroke-width: 9; stroke-linecap: round; opacity: 0.85; }
.port .spot { fill: var(--accent-soft); stroke: var(--accent); stroke-width: 3; }
.here path { fill: none; stroke: var(--accent); stroke-width: 4; stroke-linecap: round; stroke-linejoin: round; }
.here text { fill: var(--accent); font-size: 17px; font-weight: 600; }
.wrong .left rect { stroke: var(--warn); stroke-width: 3; }
.found .port .spot { fill: var(--good-soft); stroke: var(--good); }
@media (prefers-reduced-motion: no-preference) {
  .waiting .here path, .wrong .here path { animation: back-here 1.6s ease-in-out infinite; }
}
@keyframes back-here { 50% { transform: translateY(5px); } }
</style>
