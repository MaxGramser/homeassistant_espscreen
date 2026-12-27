// The cells of a page on the mockup as they are filled now: which are free, where each stands, and the room the page's
// sections and places take (docs/PAGES.md "Sections" and "Places"). The cards on the page take their own margins from the
// same grid, which this provides (useSectionGrid.ts).
import { computed, provide } from "vue";
import { sizeOf } from "../model/layout";
import { placeAt, placeRoom, ringOf } from "../model/places";
import { glassMargins, insideMargins, OTHER_LOOK, sectionMetrics } from "../model/sections";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { useDragStore } from "../stores/drag";
import type { SectionBlock, Tile } from "../types";
import { NO_MARGINS, PLAIN_GRID, SECTION_GRID, type SectionGrid } from "./useSectionGrid";

type Entry = { tile: Tile; slot: number };

export function usePageCells(page: () => number, entries: () => readonly Entry[]) {
  const doc = useDocumentStore(), dragging = useDragStore(), canvas = useCanvasStore();
  const { cellsOf, grid, pageOf, spanOf } = doc.editorLayout;
  const cellOf = (slot: number) => ({ column: slot % grid.columns, row: Math.floor(slot % grid.slots / grid.columns) });

  const bySlot = computed(() => new Map(entries().map((entry) => [entry.slot, entry])));
  const filled = computed(() => entries().filter((entry) => pageOf(entry.slot) === page()).reduce((n, entry) => n + spanOf(sizeOf(entry.tile)), 0));

  // The sections as they stand, or as a drag, a grip or "Make a section" would leave them (the drag store's preview).
  const blocks = computed(() => (dragging.previewBlocks ?? doc.layout?.sections ?? []).filter((block) => block.page === page()));
  const blockAt = (column: number, row: number, columns = 1, rows = 1) =>
    blocks.value.find((b) => column >= b.column && column + columns <= b.column + b.columns && row >= b.row && row + rows <= b.row + b.rows);
  const inSection = (slot: number) => { const { column, row } = cellOf(slot); return blockAt(column, row) !== undefined; };

  const metrics = computed(() => sectionMetrics(doc.screenShape as Parameters<typeof sectionMetrics>[0]));
  const blockStyle = (b: SectionBlock) => ({ gridColumn: `${b.column + 1} / span ${b.columns}`, gridRow: `${b.row + 1} / span ${b.rows}` });
  const sectionGrid = computed<SectionGrid>(() => {
    if (!blocks.value.length) return PLAIN_GRID;
    // The instruments of a console by the cells they stand on now, a drag's included.
    const standing = { tiles: entries().filter((e) => e.tile.in === undefined).map((e) => ({ ...e.tile, id: String(e.slot), slot: e.slot })), sections: blocks.value };
    return {
      ring: (column, row) => {
        const console = blocks.value.find((one) => one.place === "console" && column >= one.column && row < one.rows);
        if (!console) return null;
        const slot = page() * grid.slots + row * grid.columns + column, share = ringOf(standing, { id: String(slot), slot } as Tile, grid.slots);
        if (!share) return null;
        const [n, of] = share;
        return { ...blockStyle(console), marginLeft: `${(n / of) * 100}%`, marginRight: `${(1 - (n + 1) / of) * 100}%` };
      },
      otherLook: (...cells) => Boolean(blockAt(...cells)?.contrastTiles),
      margins: (column, row, columns, rows) => {
        const b = blockAt(column, row, columns, rows), { pad } = metrics.value;
        if (!b || b.place) return NO_MARGINS;
        return { left: column === b.column ? pad : 0, right: column + columns === b.column + b.columns ? pad : 0,
          ...insideMargins(metrics.value, b.rows, row - b.row, row + rows - 1 - b.row) };
      },
    };
  });
  provide(SECTION_GRID, sectionGrid);

  // A place's free room: beside a console's instruments one small key while it has room for another (its whole block while
  // it is empty), in the column a cell for every free row, as wide as the column.
  const placeOf = (slot: number) => (doc.draftGrid ? placeAt(blocks.value, slot, doc.draftGrid) : undefined);
  const ringsOn = (block: SectionBlock) => entries().filter((entry) => placeOf(entry.slot)?.id === block.id).length;
  /** The cells the page draws something in: a tile at its first cell, and the free ones. */
  const cells = computed(() => {
    const covered = new Set(entries().flatMap((entry) => cellsOf(entry.slot, sizeOf(entry.tile)).slice(1))), open = new Set<string>();
    return Array.from({ length: grid.slots }, (_, cell) => page() * grid.slots + cell).filter((slot) => {
      if (covered.has(slot)) return false;
      const block = bySlot.value.has(slot) ? undefined : placeOf(slot);
      if (!block) return true;
      if (block.place === "widgets") return slot % grid.columns === block.column;
      if (open.has(block.id) || ringsOn(block) >= placeRoom(doc.screenShape, doc.draftGrid!, canvas.pageBarShown).slots(block.columns)) return false;
      open.add(block.id);
      return true;
    });
  });
  const cellStyle = (slot: number) => {
    const block = placeOf(slot), { column, row } = cellOf(slot);
    if (block) return block.place === "console" ? blockStyle(block) : { ...blockStyle(block), gridRow: `${row + 1}` };
    return { gridColumn: column + 1, gridRow: row + 1, ...glassMargins(sectionGrid.value.margins(column, row, 1, 1)),
      ...(sectionGrid.value.otherLook(column, row, 1, 1) ? { filter: OTHER_LOOK } : {}) };
  };
  const cellClass = (slot: number) => {
    const block = placeOf(slot);
    return block ? { [`in-${block.place}`]: true, small: block.place === "console" && ringsOn(block) > 0, light: Boolean(block.light) } : {};
  };
  return { grid, bySlot, filled, blocks, metrics, cells, cellStyle, cellClass, inSection };
}
