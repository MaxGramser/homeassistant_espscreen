<script setup lang="ts">

// One page of the screen: the page as the firmware draws it (PageGlass: its top bar, its sections and its page bar) with
// its cards (TileCard) and its empty cells laid over it, in the screen's own grid.
import { useTimeoutFn } from "@vueuse/core";
import { computed, nextTick, onBeforeUnmount, provide, ref, shallowRef, watch } from "vue";
import { usePageTitle } from "../composables/usePageTitle";
import { useTileAsk } from "../composables/useTileAsk";
import { vDrag } from "../drag";
import { t } from "../i18n";
import { sizeOf } from "../model/layout";
import type { SectionBlock, Tile } from "../types";
import TileCard from "./TileCard.vue";
import SectionBand from "./SectionBand.vue";
import PlaceBand from "./PlaceBand.vue";
import PageGear from "./PageGear.vue";
import { placeAt, placeRoom, ringOf } from "../model/places";
import SectionMaker from "./SectionMaker.vue";
import SectionMenuItems from "./SectionMenuItems.vue";
import { addSection, canMakeSection, sectionsOffered } from "../editor/sections";
import { glassMargins, insideMargins, OTHER_LOOK, sectionMetrics } from "../model/sections";
import { NO_MARGINS, PLAIN_GRID, SECTION_GRID, type SectionGrid } from "../composables/useSectionGrid";
import PageGlass from "./PageGlass.vue";
import PageMenu from './PageMenu.vue';
import PageMenuItems from './PageMenuItems.vue';
import UiContextMenu from './ui/UiContextMenu.vue';
import UiMenuItem from './ui/UiMenuItem.vue';
import UiMenuSeparator from './ui/UiMenuSeparator.vue';
import TileMenuItems from './TileMenuItems.vue';
import Icon from './ui/Icon.vue';
import { useUiStore } from "../stores/ui";
import { useFacesStore } from "../stores/faces";
import { useScreenStore } from "../stores/screen";
import { useDragStore } from "../stores/drag";
import { useFirstDrawingStore } from "../stores/first-drawing";
import { useCanvasStore } from "../stores/canvas";
import { copiedTiles, copyChosen, cutChosen, pasteCopied, removeTiles, shortcut } from "../editor/clipboard";
import { movePage, pageTitleShown } from "../editor/pages";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";

const ui = useUiStore();
const faces = useFacesStore();
const scr = useScreenStore();
const dragging = useDragStore();
const first = useFirstDrawingStore();
const canvas = useCanvasStore();
// The glass's sizes for its layout, and the width and the scale it is shown at (stores/canvas.ts pageScale).
const pageStyle = computed(() => ({ ...canvas.deviceStyle, "--page-width": `${canvas.pageWidth}px`, "--page-scale": String(canvas.pageScale) }));
const doc = useDocumentStore();
const insp = useInspectorStore();
const { cellsOf, grid, pageOf, spanOf } = doc.editorLayout;

const props = defineProps<{ page: number; entries: { tile: Tile; slot: number }[]; pages: number; moving: Tile | null; map?: boolean }>();
const owned = computed(() => doc.pageAt(props.page));
// The page under the pointer lives: its names roll by as on the glass, and every other page stands (GlassFaces.vue). A finger
// points at a page by touching it, until it touches another.
function point() { faces.pointed = owned.value?.id ?? ""; }
function leave(event?: PointerEvent) { if (event?.pointerType !== "touch" && faces.pointed === owned.value?.id) faces.pointed = ""; }
onBeforeUnmount(() => leave());
// A click on the page itself opens its settings: its head ("Page 3"), the room around the tiles and its dots. A tile, an
// empty cell, the screen's top bar and the menus keep their own click (app 0.4.32).
function pageClick(event: MouseEvent) {
  if (!owned.value) return;
  const target = event.target as HTMLElement;
  if (target.closest(".tile, .cell, .bar-wrap, .foot-wrap, .home-chip, .section-panel, .section-head, .section-maker, .place-band, .page-gear, a, input, [role='menu'], [role='menuitem'], button:not(.grab)")) return;
  insp.openPage(owned.value.id);
}
const isHome = computed(() => owned.value?.id === doc.document?.homePageId);
// The title on the page's own row (composables/usePageTitle.ts): the page's, or the screen's where they are one thing.
const title = usePageTitle(() => owned.value?.id);
const titlePlaceholder = computed(() => pageTitleShown(props.page) || t("editor.pages.title"));
// Until the firmware has drawn the page its bar says so.
const drawn = computed(() => Boolean(owned.value && faces.pages.has(owned.value.id)));
const bySlot = computed(() => new Map(props.entries.map((e) => [e.slot, e])));
const covered = computed(() => new Set(props.entries.flatMap((e) => cellsOf(e.slot, sizeOf(e.tile)).slice(1))));
const cells = computed(() => Array.from({ length: grid.slots }, (_, cell) => props.page * grid.slots + cell).filter((slot) => !covered.value.has(slot)));
const barSelected = computed(() => doc.barPage === props.page && (insp.inspector?.kind === "bar" || insp.inspector?.kind === "bar-add"));
// The page bar under the page is a way to its own settings, as the top bar is: going from page to page, and the Dock.
const footSelected = computed(() => insp.inspector?.kind === "pager" && insp.inspector.id === owned.value?.id);
const filled = computed(() => props.entries.filter((e) => pageOf(e.slot) === props.page).reduce((n, e) => n + spanOf(sizeOf(e.tile)), 0));
// ---- Sections (docs/PAGES.md "Sections"): the room they take from their own cards, as the glass lays them out ----
// The sections as they stand, or as a drag, a grip or "Make a section" would leave them (the drag store's preview).
const blocks = computed(() => (dragging.previewBlocks ?? doc.layout?.sections ?? []).filter((block) => block.page === props.page));
// Cards that stand as an earlier visit left them, dimmed (TileFace.vue `kept`), until they are drawn with what their tiles
// read now. Mostly a blink; what takes longer (a picture that has to be fetched, a home far away) is said at the edge of
// the glass, or a pale page reads as one that is broken.
const askOf = useTileAsk();
const old = computed(() => [...bySlot.value.values()].some(({ tile }) => {
  const ask = pageOf(tile.slot) === props.page ? askOf(tile, true) : null;
  return Boolean(ask && faces.of(faces.keyOf(ask))?.kept);
}));
const SAID = 500, updating = ref(false), say = useTimeoutFn(() => { updating.value = true; }, SAID, { immediate: false });
watch(old, (now) => { if (now) say.start(); else { say.stop(); updating.value = false; } }, { immediate: true });
const metrics = computed(() => sectionMetrics(doc.screenShape as Parameters<typeof sectionMetrics>[0]));
const sectionGrid = computed<SectionGrid>(() => {
  const list = blocks.value;
  if (!list.length) return PLAIN_GRID;
  const m = metrics.value;
  const at = (column: number, row: number, columns: number, n: number) =>
    list.find((b) => column >= b.column && column + columns <= b.column + b.columns && row >= b.row && row + n <= b.row + b.rows);
  const rings = { tiles: props.entries.filter((e) => e.tile.in === undefined).map((e) => ({ ...e.tile, id: String(e.slot), slot: e.slot })), sections: blocks.value };
  return {
    ring: (column, row) => {
      const b = list.find((one) => one.place === "console" && column >= one.column && row < one.rows);
      if (!b) return null;
      const slot = props.page * grid.slots + row * grid.columns + column, share = ringOf(rings, { id: String(slot), slot } as Tile, grid.slots);
      if (!share) return null;
      const [n, of] = share;
      return { gridColumn: `${b.column + 1} / span ${b.columns}`, gridRow: `${b.row + 1} / span ${b.rows}`, marginLeft: `${(n / of) * 100}%`, marginRight: `${(1 - (n + 1) / of) * 100}%` };
    },
    otherLook: (column, row, columns, n) => Boolean(at(column, row, columns, n)?.contrastTiles),
    margins: (column, row, columns, n) => {
      const b = at(column, row, columns, n);
      if (!b || b.place) return NO_MARGINS;
      const inside = insideMargins(m, b.rows, row - b.row, row + n - 1 - b.row);
      return { left: column === b.column ? m.pad : 0, right: column + columns === b.column + b.columns ? m.pad : 0, ...inside };
    },
  };
});
provide(SECTION_GRID, sectionGrid);
const cellStyle = (slot: number) => {
  const place = placeOf(slot);
  if (place) return holeStyle(place, slot);
  const column = slot % grid.columns, row = Math.floor(slot % grid.slots / grid.columns);
  return { gridColumn: column + 1, gridRow: row + 1, ...glassMargins(sectionGrid.value.margins(column, row, 1, 1)),
    ...(sectionGrid.value.otherLook(column, row, 1, 1) ? { filter: OTHER_LOOK } : {}) };
};
// A place's free room: beside a console's instruments one small key while it has room for another (its whole block while it
// is empty), in the column a cell for every free row, as wide as the column.
const placeOf = (slot: number) => { const own = doc.documentGrid ? doc.screenGridOf(doc.documentGrid) : null; return own ? placeAt(blocks.value, slot, own) : undefined; };
const ringsOn = (block: SectionBlock) => props.entries.filter((e) => placeOf(e.slot)?.id === block.id);
function holeStyle(block: SectionBlock, slot: number) {
  if (block.place === "console") return { gridColumn: `${block.column + 1} / span ${block.columns}`, gridRow: `${block.row + 1} / span ${block.rows}` };
  return { gridColumn: `${block.column + 1} / span ${block.columns}`, gridRow: `${Math.floor((slot % grid.slots) / grid.columns) + 1}` };
}
const holes = computed(() => {
  const seen = new Set<string>(), own = doc.documentGrid ? doc.screenGridOf(doc.documentGrid) : null;
  return cells.value.filter((slot) => {
    const block = bySlot.value.has(slot) ? undefined : placeOf(slot);
    if (!block || !own) return true;
    if (block.place === "widgets") return slot % grid.columns === block.column;
    if (seen.has(block.id) || ringsOn(block).length >= placeRoom(doc.screenShape, own, canvas.pageBarShown).slots(block.columns)) return false;
    seen.add(block.id);
    return true;
  });
});
const holeClass = (slot: number) => {
  const block = placeOf(slot);
  return block ? [`in-${block.place}`, block.place === "console" && ringsOn(block).length ? "small" : "", block.light ? "light" : ""] : [];
};
function pickCell(slot: number) {
  doc.selectedPageId = owned.value?.id || doc.selectedPageId;
  const marked = insp.insertAt === slot && !ui.phone;
  insp.insert = marked ? null : { kind: "cell", slot };
  // On a phone the empty cell opens the sheet to add a tile there (app 0.4.40), without a keyboard over the list.
  if (insp.insertAt >= 0 && ui.phone) { insp.closeInspector(); ui.addSheet = true; }
  else if (insp.insertAt >= 0) document.querySelector<HTMLInputElement>("#search")?.focus();
}
// The right mouse button on the page (docs/PAGES.md, "Menus"): one menu for the whole page, with the items of what is
// under the pointer. A tile gets its own, the ones behind its inspector's ···, and is chosen first, as a file manager
// does: one of the tiles chosen together keeps them all and gets what goes for all of them. An empty cell offers to be
// filled, from the library or with what was copied; it shows as marked while its menu is open and is marked only by
// what is chosen there, since a marked cell opens the library's search (Library.vue), which would take the menu's
// focus. Anywhere else the page gets its own menu, its ···, and its settings open.
type MenuFor = { kind: "tile"; tile: Tile; several: boolean } | { kind: "cell"; slot: number } | { kind: "section"; id: string } | { kind: "page" };
const menuFor = shallowRef<MenuFor>({ kind: "page" });
function aim(e: MouseEvent) {
  const under = e.target as HTMLElement;
  const card = under.closest<HTMLElement>("[data-tile-id]:not(.placeholder)");
  const tile = card ? doc.layout?.tiles.find((item) => item.id === card.dataset.tileId) : undefined;
  const cell = under.closest<HTMLElement>(".cell[data-slot]");
  const section = under.closest<HTMLElement>("[data-section-id]")?.dataset.sectionId;
  menuFor.value = tile ? { kind: "tile", tile, several: insp.isPicked(tile) && insp.chosenTiles.length > 1 }
    : cell ? { kind: "cell", slot: Number(cell.dataset.slot) } : section ? { kind: "section", id: section } : { kind: "page" };
}
function menuOpened(open: boolean) {
  const aimed = menuFor.value;
  if (!open || !owned.value) return;
  if (aimed.kind === "tile" && !aimed.several && !doc.isSelected(aimed.tile)) insp.openTile(aimed.tile);
  else if (aimed.kind === "section") insp.openSection(aimed.id);
  else if (aimed.kind === "page") insp.openPage(owned.value.id);
}
const menuOpen = ref(false);
const menuCell = computed(() => (menuOpen.value && menuFor.value.kind === "cell" ? menuFor.value.slot : -1));
function markCell(slot: number) {
  doc.selectedPageId = owned.value?.id || doc.selectedPageId;
  insp.insert = { kind: "cell", slot };
}
function addHere(slot: number) {
  markCell(slot);
  if (ui.phone) { insp.closeInspector(); ui.addSheet = true; }
}
function pasteHere(slot: number) { markCell(slot); void pasteCopied(); }
// An empty cell inside a section takes a tile, never a section of its own (a section never holds another).
const inSection = (slot: number) => {
  const column = slot % grid.columns, row = Math.floor(slot % grid.slots / grid.columns);
  return blocks.value.some((b) => column >= b.column && column < b.column + b.columns && row >= b.row && row < b.row + b.rows);
};
// A whole page moves by its label (app 0.2.121) and leaves by the button beside its cell count (app 0.2.123). One
// page has nowhere to go and cannot leave either, and the page a tile can start behind the last one isn't a page yet.
const movable = computed(() => !props.map && props.pages > 1 && props.page < props.pages);
// The Home label carried to another page (drag.ts): the page it would land on shows it, and its own page shows it leaving.
const homeLands = computed(() => Boolean(dragging.home && dragging.home.to !== dragging.home.from && dragging.home.to === owned.value?.id));
const homeLeaves = computed(() => Boolean(dragging.home && dragging.home.to !== dragging.home.from));
// This is the page being carried, drawn in the place it would land.
const carried = computed(() => dragging.page?.to === props.page);
// Left and right move the page a place along, for a finger on a phone and for anyone who can't drag.
async function onKey(e: KeyboardEvent) {
  const step = ({ ArrowLeft: -1, ArrowRight: 1 } as Record<string, number>)[e.key];
  if (!step) return;
  e.preventDefault();
  const to = props.page + step;
  if (movePage(props.page, to)) {
    await nextTick();
    document.querySelector<HTMLElement>(`.pages [data-page="${to}"]`)?.focus();
  }
}
</script>

<template>
  <UiContextMenu v-model:open="menuOpen" width="248px" :disabled="!owned" @update:open="menuOpened">
  <div class="page" :class="{ carried, 'home-lands': homeLands, refused: dragging.refused === page, chosen: !!owned && doc.selectedPageId === owned.id && insp.inspector?.kind === 'page' }" :style="pageStyle" :data-page-id="owned?.id" @click="pageClick" @contextmenu="aim" @pointerenter="point" @pointerleave="leave">
    <div class="page-head" :class="{ selected: doc.selectedPageId === owned?.id && insp.inspector?.kind === 'page' }">
      <button v-if="movable" type="button" class="grab" :data-page="page" v-drag="{ kind: 'page', page }"
        :title="t('editor.page.move_title')" :aria-label="t('editor.page.move_aria', { page: page + 1 })" @keydown="onKey">
        <Icon name="drag-vertical" class="grip" />{{ t("editor.page.label", { page: page + 1 }) }}
      </button>
      <slot v-else name="handle"><span class="page-name">{{ t("editor.page.label", { page: page + 1 }) }}</span></slot>
      <!-- The page's title, typed in its place: one click and the cursor is in it. Empty, it says what the page shows
           instead (the screen's title). Enter and Escape leave the field. -->
      <span v-if="owned" class="page-title" :data-value="title.draft.value.value.value || titlePlaceholder">
        <input class="page-title-field" size="1" :value="title.draft.value.value.value" :placeholder="titlePlaceholder" maxlength="60"
          :aria-label="`${t('editor.pages.title')}: ${t('editor.page.label', { page: page + 1 })}`" :title="t('editor.pages.rename')" autocomplete="off" spellcheck="false"
          @focus="doc.beginFieldEdit(title.key.value); title.draft.value.focus()" @blur="doc.endFieldEdit(); title.draft.value.blur()"
          @input="title.draft.value.input(($event.target as HTMLInputElement).value)"
          @keydown.enter.prevent="($event.target as HTMLInputElement).blur()" @keydown.esc.stop.prevent="($event.target as HTMLInputElement).blur()"
          @pointerdown.stop @click.stop @dblclick.stop />
      </span>
      <span v-if="isHome" class="home-chip" :class="{ movable: scr.pageReady, leaving: homeLeaves }" v-drag="scr.pageReady && owned ? { kind: 'home', id: owned.id } : null" role="img" :aria-label="t('editor.pages.drag_home')" :title="t('editor.pages.drag_home')"
        @pointerdown.stop><Icon name="home" />{{ t('editor.pages.home_chip') }}</span>
      <span v-if="homeLands" class="home-chip landing" aria-hidden="true"><Icon name="home" />{{ t('editor.pages.home_chip') }}</span>
      <span v-if="owned?.navigation.excludeFromPagination" class="detail-chip" :title="t('editor.pages.include_navigation_hint')"><Icon name="link-variant" />{{ t('editor.pages.detail_chip') }}</span>
      <span class="page-side">
        <span class="page-count" :title="t('editor.pages.cells_used')">{{ filled }}/{{ grid.slots }}</span>
        <slot name="actions" />
        <PageMenu v-if="owned" :id="owned.id" />
      </span>
    </div>
    <!-- The glass, laid out at the scale its letters are drawn for and shown scaled whole (stores/canvas.ts pageScale). -->
    <div class="device-fit">
    <PageGear v-if="owned && !map" :id="owned.id" :page="page" />
    <Transition name="page-updating">
      <span v-if="updating" class="page-updating" role="status" :title="t('editor.page.updating_hint')"><span class="spin small" aria-hidden="true"></span>{{ t("editor.page.updating") }}</span>
    </Transition>
    <div class="device" :class="{ paged: canvas.pageBarShown }">
      <PageGlass v-if="owned" :page-id="owned.id" class="glass" />
      <div class="bar-wrap" :class="{ selected: barSelected }" :title="t('editor.page.edit_bar')" role="button" tabindex="0" :aria-label="t('editor.topbar.aria', { name: pageTitleShown(page) })"
        @click="insp.openBar(0, page)" @keydown.enter.prevent="insp.openBar(0, page)">
        <span v-if="!drawn" class="bar-wait" :role="first.busy || first.without ? undefined : 'status'"><span v-if="!first.busy && !first.without" class="spin small" aria-hidden="true"></span><b>{{ pageTitleShown(page) }}</b><small v-if="!first.busy && !first.without">{{ t("editor.preview.drawing") }}</small></span>
      </div>
      <div class="tiles">
        <PlaceBand v-for="block in blocks.filter((b) => b.place)" :key="block.id" :block="block" :page-id="owned?.id" :blocks="blocks" />
        <SectionBand v-for="block in blocks.filter((b) => !b.place)" :key="block.id" :block="block" :metrics="metrics" :page-id="owned?.id" :blocks="blocks"
          :carried="dragging.section === block.id" />
        <template v-for="slot in holes" :key="slot">
          <TileCard v-if="bySlot.get(slot)" :tile="insp.previewed(bySlot.get(slot)!.tile)" :at="slot" :placeholder="bySlot.get(slot)!.tile === moving" />
          <button v-else type="button" class="cell" :style="cellStyle(slot)" :class="[{ 'insert-here': insp.insertAt === slot || menuCell === slot }, ...holeClass(slot)]" :data-slot="slot"
            :title="t('editor.page.cell.title')"
            :aria-label="t('editor.page.cell.aria', { slot: (slot % grid.slots) + 1, page: page + 1 })" @click="pickCell(slot)">
            <span>+</span><small>{{ insp.insertAt === slot ? t("editor.page.cell.next") : t("editor.page.cell.empty") }}</small>
          </button>
        </template>
        <SectionMaker :page="page" />
      </div>
      <div v-if="owned && canvas.pageBarShown" class="foot-wrap" :class="{ selected: footSelected }" role="button" tabindex="0" :title="t('editor.page.edit_pager')" :aria-label="t('editor.page.edit_pager')"
        @click="insp.openPager(owned.id)" @keydown.enter.prevent="insp.openPager(owned.id)">
        <span class="edit-mark" aria-hidden="true"><Icon name="cog-outline" /></span>
      </div>
    </div>
    </div>
  </div>
  <template #menu>
    <template v-if="menuFor.kind === 'tile' && menuFor.several">
      <UiMenuItem class="tiles-copy" icon="content-copy" :hint="shortcut('C')" @select="copyChosen">{{ t("editor.selection.copy") }}</UiMenuItem>
      <UiMenuItem class="tiles-cut" icon="content-cut" :hint="shortcut('X')" @select="cutChosen">{{ t("editor.menu.cut") }}</UiMenuItem>
      <UiMenuItem v-if="canMakeSection()" class="tiles-section" icon="view-grid-outline" @select="insp.makingSection = true">{{ t("editor.sections.make") }}</UiMenuItem>
      <UiMenuSeparator />
      <UiMenuItem class="tiles-remove" icon="delete-outline" danger hint="⌫" @select="removeTiles(insp.chosenTiles)">{{ t("editor.selection.remove", { n: insp.chosenTiles.length }, insp.chosenTiles.length) }}</UiMenuItem>
    </template>
    <TileMenuItems v-else-if="menuFor.kind === 'tile'" :tile="menuFor.tile" />
    <SectionMenuItems v-else-if="menuFor.kind === 'section'" :id="menuFor.id" />
    <template v-else-if="menuFor.kind === 'cell'">
      <UiMenuItem class="cell-add" icon="plus" @select="addHere(menuFor.slot)">{{ t("editor.menu.add_here") }}</UiMenuItem>
      <UiMenuItem v-if="sectionsOffered() && !inSection(menuFor.slot)" class="cell-add-section" icon="view-grid-outline" @select="addSection(page, menuFor.slot)">{{ t("editor.sections.add_here") }}</UiMenuItem>
      <UiMenuItem class="cell-paste" icon="content-paste" :hint="shortcut('V')" :disabled="!copiedTiles()" @select="pasteHere(menuFor.slot)">{{ t("editor.menu.paste_here") }}</UiMenuItem>
    </template>
    <PageMenuItems v-else-if="owned" :id="owned.id" />
  </template>
  </UiContextMenu>
</template>

<style scoped>
.page { min-width: 0; }
/* The room the glass takes as it is shown, and in it the glass at the size it is laid out at, scaled whole. */
.device-fit { position: relative; width: var(--page-width, var(--mockup-width)); aspect-ratio: var(--screen-aspect, 1 / 1); }
/* On the edge of the glass, where a phone has no head over its page to say it in, and in no one's way. */
.page-updating { position: absolute; z-index: 4; left: 50%; top: 0; translate: -50% -32%; display: inline-flex; align-items: center; gap: 6px; padding: 2px 9px 2px 7px; border-radius: 999px; white-space: nowrap;
  font-size: 11px; line-height: 16px; font-weight: 550; color: var(--ink-2); background: var(--surface); border: 1px solid var(--line-strong); box-shadow: 0 1px 4px rgba(20, 24, 40, 0.16); cursor: default; }
.page-updating-enter-active, .page-updating-leave-active { transition: opacity 0.2s ease; }
.page-updating-enter-from, .page-updating-leave-to { opacity: 0; }
.device-fit > .device { width: var(--mockup-width); transform: scale(var(--page-scale, 1)); transform-origin: 0 0; }
/* The page in the glass's proportions (stores/canvas.ts deviceStyle, app 0.4.74): the top bar from the top edge of the glass down
   to where the tiles start, the grid's margins and gaps, and the page bar at its own height, so every card is as high
   against its page as the screen draws it. */
.device { position: relative; padding: 0 var(--frame-side, 10px) var(--frame-bottom, 10px); gap: 0; grid-template-rows: var(--frame-top, 48px) minmax(0, 1fr); }
.device.paged { grid-template-rows: var(--frame-top, 48px) minmax(0, 1fr) var(--frame-bar, 32px); }
.tiles { gap: var(--frame-gap-y, 8px) var(--frame-gap-x, 8px); }
.glass { position: absolute; inset: 0; border-radius: inherit; }
.bar-wrap, .foot-wrap { position: relative; min-height: 0; }
/* Over a bar the pointer says that it opens settings: a cog on the glass's corner, where a tile has its own key, so it
   covers nothing the bar shows. It keeps its size at every scale of the page, as the tile's key does. Shown, it is
   part of its bar under the pointer too: half of it lies outside the bar, and it would go as the pointer came to it. */
.edit-mark { position: absolute; right: -21px; width: 30px; height: 30px; border-radius: 50%; display: grid; place-items: center; font-size: 18px; background: var(--surface); color: var(--ink); cursor: pointer;
  border: 1px solid var(--line-strong); box-shadow: 0 1px 4px rgba(20, 24, 40, 0.2); opacity: 0; transition: opacity 0.12s; pointer-events: none; z-index: 3; scale: calc(1 / var(--page-scale, 1)); }
.foot-wrap > .edit-mark { bottom: -6px; transform-origin: 100% 100%; }
@media (hover: hover) { .foot-wrap:hover > .edit-mark { opacity: 1; pointer-events: auto; } }
.foot-wrap:focus-visible > .edit-mark { opacity: 1; }
.bar-wait { position: absolute; left: 8px; bottom: 20%; display: flex; align-items: center; gap: 8px; font-size: 13px; color: var(--glass-ink-soft); white-space: nowrap; }
.bar-wait small { font-size: 12px; opacity: 0.8; }
.tiles { position: relative; }
/* The room left in the page's places: words on their own ground, so they carry the outline of that ground. */
.cell.in-console { color: #fff; border-color: rgb(255 255 255 / .35); background: transparent; }
.cell.in-console.light { color: var(--glass-ink-soft, #555); border-color: rgb(0 0 0 / .25); }
.cell.in-console.small { z-index: 2; justify-self: end; align-self: center; width: 34px; height: 34px; min-height: 0; margin-right: 4px; padding: 0; border-radius: 50%; }
.cell.in-console.small small { display: none; }
</style>
