<script setup lang="ts">
// A card on the mockup. What it shows is the card the screen's own firmware draws (TileFace.vue): the editor draws no
// card of its own. This is the card's frame, which stays the editor's: where it stands on the page and in its section,
// what a click, a double click and the keys do to it, its ring when chosen, its handle to resize and its key to remove.
// A placeholder is the tile being dragged, drawn where it will land.
import { computed, nextTick } from "vue";
import { vDrag } from "../drag";
import { t } from "../i18n";
import { dimensions, isFull, pageTarget, sizeOf } from "../model/layout";
import TileFace from "./TileFace.vue";
import TileResize from "./TileResize.vue";
import { useUiStore } from "../stores/ui";
import { placeTile, removeTile } from "../editor/tiles";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useInspectorStore } from "../stores/inspector";
import { useRegionStore } from "../stores/region";
import { PLAIN_GRID, useSectionGrid } from "../composables/useSectionGrid";
import { useScreenStore } from "../stores/screen";
import { glassMargins, OTHER_LOOK } from "../model/sections";
import type { Tile } from "../types";
import theme from "virtual:esp-screens-theme";

const ui = useUiStore();
const doc = useDocumentStore();
const entities = useEntitiesStore();
const insp = useInspectorStore();
const region = useRegionStore();

// `at`: the slot the card is drawn at; `preview`: a card that is shown, not worked (the library, the inspector's head).
const props = defineProps<{ tile: Tile; at: number; placeholder?: boolean; preview?: boolean }>();
const emit = defineEmits<{ navigate: [tileId: string] }>();
const grid = computed(() => doc.editorLayout.grid);
const shape = computed(() => dimensions(sizeOf(props.tile), grid.value));
const goesTo = computed(() => pageTarget(props.tile.entity));
const live = computed(() => !props.placeholder && Boolean(doc.layout?.tiles.some((tile) => tile.id === props.tile.id)));
const chosen = computed(() => (doc.isSelected(props.tile) && insp.inspector?.kind === "tile") || insp.isPicked(props.tile));
const name = computed(() => props.tile.name || (props.tile.entity.startsWith("screen.") && region.screenBuiltinName(props.tile.entity)) || entities.entityName(props.tile.entity));

// ⌘, Ctrl or Shift with a click takes the card into the tiles chosen together, or out of them (Keynote, the Finder).
function activate(e?: MouseEvent | KeyboardEvent) {
  if (props.preview) { if (goesTo.value && props.tile.id) emit("navigate", props.tile.id); }
  else if (live.value && e && (e.metaKey || e.ctrlKey || e.shiftKey) && props.tile.in === undefined) insp.toggleTile(props.tile);
  else if (live.value) insp.openTile(props.tile);
}
// A double click on the name on the card goes to its Name field, as renaming a file in the Finder starts on its name:
// the name is where the firmware drew it (TileFace's parts).
function renameFrom(e: MouseEvent) {
  const under = (e.target as HTMLElement | null)?.closest?.(".nm");
  if (props.preview || !live.value || !under) return;
  e.preventDefault();
  insp.renameTile(props.tile);
}
const label = computed(() => t("editor.tile_card.label", { name: name.value, slot: (props.at % grid.value.slots) + 1, page: Math.floor(props.at / grid.value.slots) + 1 }));
// The remove key's words, said again only when the name changes, not each time the card is drawn.
const removeText = computed(() => t("editor.tile_card.remove"));
const removeLabel = computed(() => t("editor.tile_card.remove_named", { name: name.value }));
// Focus, a tap and a drag: a card of the editor's own layout; in the preview a tile that opens a page.
const reachable = computed(() => (props.preview ? Boolean(goesTo.value) : live.value));
const classes = computed(() => ({ placeholder: props.placeholder || !live.value, chosen: chosen.value,
  "just-added": !props.preview && !!props.tile.id && doc.justAdded === props.tile.id }));
// A page with sections (docs/PAGES.md "Sections"): the card's rows with the bands and edges between them, and the panel's
// padding at a block's side, as the glass lays it out (module_sections.h place).
const sections = useSectionGrid();
// The other look's hairline (theme.h LINE), for a card in a contrast section: the dark one on a light screen, and the
// light one on a screen in Dark mode.
const scr = useScreenStore();
const otherLine = computed(() => `#${theme.roles.LINE[scr.currentScreen?.settings?.values?.dark_mode === true ? "light" : "dark"].toString(16).padStart(6, "0")}`);
const style = computed(() => {
  const at = props.at < 0 ? 0 : props.at, column = at % grid.value.columns, row = Math.floor(at % grid.value.slots / grid.value.columns);
  const sg = sections?.value ?? PLAIN_GRID, m = sg.margins(column, row, shape.value.columns, shape.value.rows);
  return { gridColumn: `${column + 1} / span ${shape.value.columns}`, gridRow: `${row + 1} / span ${shape.value.rows}`, ...glassMargins(m),
    ...(sg.otherLook(column, row, shape.value.columns, shape.value.rows) ? { filter: OTHER_LOOK } : {}),
    ...(sg.standsOut(column, row, shape.value.columns, shape.value.rows) ? { borderColor: otherLine.value } : {}) };
});

async function onKey(e: KeyboardEvent) {
  if (e.key === "Enter" || e.key === " ") { e.preventDefault(); activate(e); return; }
  if (props.preview) return;
  // Delete or Backspace removes the focused card (app 0.4.32); Undo brings it back. Of tiles chosen together, the page's
  // own key (ScreenView) takes them all.
  if ((e.key === "Delete" || e.key === "Backspace") && live.value) {
    if (insp.isPicked(props.tile)) return;
    e.preventDefault(); removeTile(props.tile); return;
  }
  // Up and down are a row of the screen's grid, whatever its columns; left and right one cell.
  const g = grid.value;
  const step = ({ ArrowLeft: -1, ArrowRight: 1, ArrowUp: -g.columns, ArrowDown: g.columns } as Record<string, number>)[e.key];
  if (!step) return;
  e.preventDefault();
  // A full card moves by the page.
  const to = props.tile.slot + (isFull(props.tile) ? Math.sign(step) * g.slots : step);
  if (!placeTile(props.tile, to)) {
    // Nowhere to go without pushing a tile off its page (app 0.4.2): say so instead of doing nothing.
    if (to >= 0 && to < g.slots * 8) ui.toast(t("editor.layout.no_room", { page: Math.floor(to / g.slots) + 1 }));
    return;
  }
  // The card that moved, found by its id: the cards are keyed by their place, so the one under the old place is
  // another tile now, and focusing that sent the next arrow key to the neighbour (app 0.4.1).
  await nextTick();
  document.querySelector<HTMLElement>(`.pages [data-tile-id="${props.tile.id}"]`)?.focus();
}
</script>

<template>
  <div class="tile" :class="classes" :data-slot="at" :data-tile-id="tile.id" :data-columns="shape.columns" :data-rows="shape.rows" :style="style"
    :tabindex="reachable ? 0 : -1" :role="reachable ? 'button' : undefined" :aria-label="live ? label : undefined"
    v-drag="preview ? null : { kind: 'tile', tile }" @click="activate" @dblclick="renameFrom" @keydown="live && onKey($event)">
    <TileFace :tile="tile" :columns="shape.columns" :rows="shape.rows" :name="name" :editable="live && !preview" :placed="Boolean(sections)" />
    <TileResize v-if="live && !preview && !placeholder" :tile="tile" />
    <button v-if="live && !preview" type="button" class="remove" :title="removeText" :aria-label="removeLabel" @click.stop="removeTile(tile)">✕</button>
  </div>
</template>
