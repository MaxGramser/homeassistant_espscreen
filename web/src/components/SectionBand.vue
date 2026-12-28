<script setup lang="ts">
// A section on its page (docs/PAGES.md "Sections"): where it is taken, named and sized. The firmware draws it with the page
// (PageGlass); this draws it only while it stands where the firmware has not drawn it yet (a section being carried or
// pulled), from the glass's own numbers (module_sections.h): the soft panel behind exactly its cells, its corner the card's plus the padding, and in its top the icon, the title and the summary,
// their capitals as far from the panel's top as from its side (in contrast: the page's opposite). The title row is
// what a section is taken by: a click opens its drawer, a click on its title names it there and then, a drag carries
// it whole, and the grips at its right and bottom edges make it wider, narrower, taller or lower.
import { useElementSize } from "@vueuse/core";
import { computed, nextTick, ref } from "vue";
import { vDrag } from "../drag";
import { t } from "../i18n";
import { AXES, useEdgeGrip, type Axis } from "../composables/useEdgeGrip";
import { dotted, glyph, inkOf } from "../model/topbar";
import { showEdit } from "../editor/arrange";
import { resizeSection, setSectionFields } from "../editor/sections";
import * as model from "../model/sections";
import type { SectionMetrics } from "../model/sections";
import theme from "virtual:esp-screens-theme";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { useDragStore } from "../stores/drag";
import EdgeGrip from "./EdgeGrip.vue";
import { useEntitiesStore } from "../stores/entities";
import { blocksOf, useFacesStore } from "../stores/faces";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";
import type { SectionBlock } from "../types";

const props = defineProps<{ block: SectionBlock; metrics: SectionMetrics; pageId?: string; blocks: readonly SectionBlock[]; carried?: boolean }>();
const canvas = useCanvasStore();
const doc = useDocumentStore();
const insp = useInspectorStore();
const entities = useEntitiesStore();
const scr = useScreenStore();
const dragging = useDragStore();
const faces = useFacesStore();

// Whether the page the firmware drew has its sections where they stand now.
const drawn = computed(() => Boolean(props.pageId && faces.pages.get(props.pageId)?.blocks === blocksOf(props.blocks)));
const glass = computed(() => Number(canvas.deviceStyle["--glass"]) || 1);
const shape = computed(() => doc.screenShape as typeof doc.screenShape & import("../model/ui-scale").Shape);
const gap = computed(() => shape.value.spacing?.gap_y ?? shape.value.spacing?.gap ?? 12);
const radius = computed(() => (shape.value.spacing?.radius ?? 22) + gap.value);
const role = (name: string, dark = false) => `#${theme.roles[name][dark ? "dark" : "light"].toString(16).padStart(6, "0")}`;
// The panel covers exactly the section's cells (the block model); the header stands in its top, as high as the room
// the section's first row of tiles gives it (module_sections.h header).
const area = computed(() => ({ gridColumn: `${props.block.column + 1} / span ${props.block.columns}`, gridRow: `${props.block.row + 1} / span ${props.block.rows}` }));
// A section in contrast takes the page's opposite and its words that panel's ink (SECTION_CONTRAST, _INK).
// Its tiles following the contrast, the whole section is the other look: its own panel, ink and muted words there. The
// page's own look is the screen's (its Dark mode), as the firmware draws it.
const follow = computed(() => Boolean(props.block.contrast && props.block.contrastTiles));
const dark = computed(() => scr.currentScreen?.settings?.values?.dark_mode === true);
const ink = computed(() => (follow.value ? role("INK", !dark.value) : role(props.block.contrast ? "SECTION_CONTRAST_INK" : "INK", dark.value)));
const muted = computed(() => (follow.value ? role("MUTED", !dark.value) : role(props.block.contrast ? "SECTION_CONTRAST_INK" : "MUTED", dark.value)));
const panelStyle = computed(() => ({ ...area.value, borderRadius: `calc(var(--glass) * ${radius.value}px)`,
  background: drawn.value ? "transparent" : follow.value ? role("SECTION", !dark.value) : role(props.block.contrast ? "SECTION_CONTRAST" : "SECTION", dark.value) }));
const headStyle = computed(() => ({ ...area.value, height: `calc(var(--glass) * ${props.metrics.header - props.metrics.pad}px)` }));
const chosen = computed(() => insp.inspector?.kind === "section" && insp.inspector.id === props.block.id);

// ---- The header's words, in the glass's pixels times the mockup's zoom ----
const px = (n: number) => n * glass.value;
const fonts = computed(() => {
  const f = shape.value.fonts ?? {};
  return { title: `700 ${px(f.label ?? 18)}px "Bar Roboto"`, summary: `400 ${px(f.sublabel ?? 16)}px "Bar Roboto"`, icon: `${px(f.icon_mini ?? 26)}px "Tile Icons"` };
});
const cap = computed(() => inkOf("H", fonts.value.title));
// The capitals' top on the inset, so the title's baseline is that less their height (module_sections.h title_top).
const baseline = computed(() => px(props.metrics.inset) - cap.value.top);
const iconGlyph = computed(() => {
  const cp = props.block.icon ? entities.iconNamed(props.block.icon)?.cp : undefined;
  return cp ? glyph(cp) : "";
});
const iconInk = computed(() => (iconGlyph.value ? inkOf(iconGlyph.value, fonts.value.icon) : null));
const iconX = computed(() => px(props.metrics.inset) - (iconInk.value?.left ?? 0));
const iconY = computed(() => baseline.value + cap.value.top / 2 - ((iconInk.value?.top ?? 0) + (iconInk.value?.bottom ?? 0)) / 2);
const titleX = computed(() => px(props.metrics.inset) + (iconInk.value ? iconInk.value.right - iconInk.value.left + px(7 * (shape.value.dpi ?? 170) / 170) : 0));
const summaryText = computed(() => {
  const entity = props.block.summary;
  if (!entity) return "";
  const live = entities.liveOf(entity);
  if (!live) return "";
  // The state as the top bar words it (header_bar, the add-on's section_sums): its own word, else the state and its unit.
  const unit = live.a?.unit_of_measurement;
  return live.word || (unit ? `${live.state} ${unit}` : live.state);
});

// The title cut with LVGL's dots where it does not fit beside the summary (module_sections.h fit_title).
const head = ref<HTMLElement | null>(null);
const { width: headWidth } = useElementSize(head);
const titleShown = computed(() => {
  const summary = summaryText.value ? inkOf(summaryText.value, fonts.value.summary).advance + px(gap.value) : 0;
  const room = headWidth.value - titleX.value - px(props.metrics.inset) - summary;
  return headWidth.value ? dotted(props.block.title, fonts.value.title, Math.max(0, room)) : props.block.title;
});
// ---- A click on the title names it in place ----
const editing = ref(false);
const draft = ref("");
const field = ref<HTMLInputElement | null>(null);
async function rename(event: MouseEvent) {
  if (dragging.active) return;
  event.stopPropagation();
  insp.openSection(props.block.id);
  draft.value = props.block.title;
  editing.value = true;
  await nextTick();
  field.value?.focus();
  field.value?.select();
}
function done(keep: boolean) {
  if (!editing.value) return;
  editing.value = false;
  const title = draft.value.trim();
  if (keep && title && title !== props.block.title) setSectionFields(props.block.id, { title });
}
function open(event: MouseEvent) {
  event.stopPropagation();
  insp.openSection(props.block.id);
}

// ---- The grips: wider or narrower at the right edge, taller or lower at the bottom ----
const now = ref<{ columns: number; rows: number } | null>(null);
const sized = (axis: Axis, cells: number) => ({ ...now.value!, [axis]: Math.max(1, Math.round(cells)) });
let shown = 0;
const grip = useEdgeGrip({
  onMove(cells, axis) {
    const { columns, rows } = sized(axis, cells), value = axis === "columns" ? columns : rows;
    if (value === shown) return;
    shown = value;
    // The page shows the section at that size as it moves, its tiles laid out again where it gets too narrow for them.
    showEdit(doc.layout && doc.draftGrid ? model.resizeSection(doc.layout, doc.draftGrid, props.block.id, columns, rows) : null);
  },
  onDrop(cells, axis) {
    // The block as it was when the grip was taken: the props show the preview until the page is drawn again.
    const next = sized(axis, cells);
    if (next[axis] !== now.value![axis]) resizeSection(props.block.id, next.columns, next.rows);
  },
  onEnd: () => showEdit(null),
});
function take(event: PointerEvent, axis: Axis) {
  const tiles = (event.currentTarget as HTMLElement).closest<HTMLElement>(".section-panel")?.parentElement;
  if (event.button !== 0 || grip.held.value || !tiles) return;
  const rect = tiles.getBoundingClientRect(), gap = parseFloat(getComputedStyle(tiles).columnGap) || 0;
  now.value = { columns: props.block.columns, rows: props.block.rows };
  shown = props.block[axis];
  grip.take(event, axis, { cells: shown, pitch: ((axis === "columns" ? rect.width : rect.height) + gap) / doc.editorLayout.grid[axis] });
}
function step(by: number, axis: Axis) {
  const { id, columns, rows } = props.block;
  resizeSection(id, columns + (axis === "columns" ? by : 0), rows + (axis === "rows" ? by : 0));
}
</script>

<template>
  <div class="section-panel" :class="{ chosen, carried }" :style="panelStyle" :data-section-id="block.id" @click="open">
    <EdgeGrip v-for="axis in AXES" :key="axis" :axis="axis" :label="t(`editor.sections.resize_${axis}`)" @take="take($event, axis)" @step="step($event, axis)" />
  </div>
  <div ref="head" class="section-head" :class="{ chosen }" :style="headStyle" :data-section-id="block.id"
    v-drag="{ kind: 'section', id: block.id }" :title="t('editor.sections.head_title')"
    role="button" tabindex="0" :aria-label="t('editor.sections.aria', { title: block.title })"
    @click="open" @keydown.enter.prevent="insp.openSection(block.id)">
    <svg v-if="!drawn" class="section-words" aria-hidden="true">
      <text v-if="iconGlyph" :x="iconX" :y="iconY" :fill="ink" :style="{ font: fonts.icon }">{{ iconGlyph }}</text>
      <text v-if="!editing" class="section-title" :x="titleX" :y="baseline" :fill="ink" :style="{ font: fonts.title }">{{ titleShown }}</text>
      <text v-if="summaryText" x="100%" :dx="-px(metrics.inset)" :y="baseline" text-anchor="end" :fill="muted" :style="{ font: fonts.summary }">{{ summaryText }}</text>
    </svg>
    <button v-if="!editing" type="button" class="section-title-hit" :style="{ left: `${titleX}px`, top: `${baseline + cap.top - px(2)}px`, height: `${-cap.top + px(6)}px`, font: fonts.title }"
      :aria-label="t('editor.sections.rename')" @click="rename">{{ titleShown }}</button>
    <input v-if="editing" ref="field" v-model="draft" class="section-title-field" maxlength="48" :aria-label="t('editor.sections.title')"
      :style="{ left: `${titleX - 3}px`, top: `${baseline + cap.top - px(4)}px`, font: fonts.title }"
      @pointerdown.stop @click.stop @keydown.enter.prevent="done(true)" @keydown.esc.prevent.stop="done(false)" @blur="done(true)" />
  </div>
</template>

<style>
/* A section's panel stands behind the page's cards and empty cells, which come after it. */
.tiles > .cell { position: relative; }
.section-panel { position: relative; min-width: 0; min-height: 0; z-index: 0; cursor: default; transition: box-shadow .12s ease; }
.section-panel.chosen { box-shadow: 0 0 0 2px var(--accent); }
.section-panel.carried { opacity: .55; }
/* The grips take the pointer even before they show, so a press on a section's edge always takes them. */
.section-panel > .resize-handle { pointer-events: auto; transition: opacity .12s ease; }
.section-panel:is(:hover, .chosen) > .resize-handle, .section-panel > .resize-handle:is(:hover, :focus-visible) { opacity: 1; }
.section-head { position: relative; align-self: start; min-width: 0; min-height: 0; z-index: 1; cursor: grab; touch-action: none; user-select: none; }
.section-head:focus-visible { outline: 2px solid var(--accent); outline-offset: -2px; border-radius: 8px; }
.section-words { position: absolute; inset: 0; width: 100%; height: 100%; overflow: hidden; pointer-events: none; }
.section-title-hit { position: absolute; padding: 0; border: 0; background: transparent; color: transparent; white-space: nowrap; cursor: text; max-width: calc(100% - 40px); overflow: hidden; }
.section-title-hit:hover { background: rgb(0 0 0 / .05); border-radius: 4px; }
.section-title-field { position: absolute; width: min(70%, 18em); padding: 1px 3px; border: 1px solid var(--accent); border-radius: 4px; background: #fff; color: #1b1b1b; outline: none; box-shadow: 0 0 0 3px rgb(0 0 0 / .06); }
</style>
