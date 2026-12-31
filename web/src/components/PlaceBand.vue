<script setup lang="ts">
// The page's console or widget column on the mockup (model/places.ts): the block behind its tiles, chosen by a click. The
// firmware draws it with the page (PageGlass); while it is not drawn there yet the console's own ground stands here. It
// has no title and no grips: where it stands and how large it is follows from the glass.
import { computed } from "vue";
import theme from "virtual:esp-screens-theme";
import { t } from "../i18n";
import { blocksOf, useFacesStore } from "../stores/faces";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";
import type { SectionBlock } from "../types";

const props = defineProps<{ block: SectionBlock; pageId?: string; blocks: readonly SectionBlock[] }>();
const faces = useFacesStore(), insp = useInspectorStore(), scr = useScreenStore();
const drawn = computed(() => Boolean(props.pageId && faces.pages.get(props.pageId)?.blocks === blocksOf(props.blocks)));
const chosen = computed(() => insp.inspector?.kind === "section" && insp.inspector.id === props.block.id);
const dark = computed(() => scr.currentScreen?.settings?.values?.dark_mode === true);
const ground = computed(() => {
  if (drawn.value || props.block.place !== "console") return "transparent";
  const role = theme.roles[props.block.light ? "CARD" : "INSTRUMENT"] ?? theme.roles.CARD;
  return `#${role[dark.value ? "dark" : "light"].toString(16).padStart(6, "0")}`;
});
const name = computed(() => t(`editor.places.${props.block.place}`));
</script>

<template>
  <div class="place-band" :class="[block.place, { chosen }]" :data-section-id="block.id" role="button" tabindex="0" :aria-label="name" :title="name"
    :style="{ gridColumn: `${block.column + 1} / span ${block.columns}`, gridRow: `${block.row + 1} / span ${block.rows}`, background: ground }"
    @click.stop="insp.openSection(block.id)" @keydown.enter.prevent="insp.openSection(block.id)"></div>
</template>

<style scoped>
.place-band { position: relative; min-width: 0; min-height: 0; border-radius: 12px; cursor: pointer; }
/* Its outline lies over its tiles, whose pictures reach to its edge. */
.place-band::after { content: ""; position: absolute; inset: 0; z-index: 1; border-radius: inherit; pointer-events: none; transition: box-shadow 0.12s ease; }
.place-band.console { margin: 0 calc(var(--frame-gap-x, 8px) * -0.5); }
.place-band.chosen::after { box-shadow: 0 0 0 2px var(--accent); }
.place-band:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
@media (hover: hover) { .place-band:not(.chosen):hover::after { box-shadow: 0 0 0 1px var(--accent); } }
</style>
