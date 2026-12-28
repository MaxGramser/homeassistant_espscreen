// A layout on another grid (app 0.4.85: the screen's columns and rows are a choice in the editor). Every tile keeps its
// page and, where the new grid still has it free, its place; it keeps its size where the grid takes it, else the largest
// part of it the grid holds. What no longer fits on its page moves, in reading order, to a new page right after it with
// the same top bar, so nothing is ever dropped and a page's tiles stay together. Page identity, Home and every link stay
// as they were.
import { t } from "../i18n";
import type { Page, PageGrid, PageLayout, PageTile, Section } from "../types";
import { dimensions } from "./layout";
import { sectionsOf, tilesIn } from "./page-tiles";
import { clone, emptyPage, footprintSize, instanceId, pageLimit, validatePages } from "./pages";
import { sizeFor, type Size } from "./sizes";

type Box = PageTile["placement"];
// What moves as one: a loose tile, or a whole section with its tiles beside it, each placed from the section's own corner.
type Unit = { tile: PageTile; placement: Box } | { section: Section; tiles: PageTile[]; placement: Box };
const inReadingOrder = <T extends { placement: Box }>(list: readonly T[]) =>
  [...list].sort((a, b) => a.placement.row - b.placement.row || a.placement.column - b.placement.column);
const right = ({ column, columns }: Box) => column + columns, bottom = ({ row, rows }: Box) => row + rows;

/** The cells that are taken of a page of `columns`, or of a section that is as high as its tiles make it (no `rows`). */
class Cells {
  private taken = new Set<string>();
  constructor(private columns: number, private rows = Infinity) {}
  private of({ row, column, columns, rows }: Box) {
    return Array.from({ length: rows * columns }, (_, n) => `${row + Math.floor(n / columns)}:${column + (n % columns)}`);
  }
  free(box: Box) { return bottom(box) <= this.rows && right(box) <= this.columns && this.of(box).every((cell) => !this.taken.has(cell)); }
  take(box: Box) { for (const cell of this.of(box)) this.taken.add(cell); }
  /** Puts the box on the first cells that are free for it, in reading order. False with none. */
  takeFirst(box: Box) {
    for (let row = 0; row + box.rows <= this.rows; row++) for (let column = 0; column + box.columns <= this.columns; column++)
      if (this.free({ ...box, row, column })) { Object.assign(box, { row, column }); this.take(box); return true; }
    return false;
  }
}

/** A tile at the largest part of its size that fits on the new grid, at most `columns` wide (a section's width). True when
 * that is less than it had. */
function shrink(tile: PageTile, columns: number, source: PageGrid, target: PageGrid) {
  const had = footprintSize(tile, source), full = dimensions(had, target);
  const shrunk = full.columns > Math.min(columns, target.columns) || full.rows > target.rows;
  let next: Size = shrunk ? sizeFor(Math.min(full.columns, columns, target.columns), Math.min(full.rows, target.rows), target) ?? "single" : had;
  if (next === "full" && columns < target.columns) next = "single";
  let size = shrunk ? dimensions(next, target) : full;
  if (size.columns > columns) { next = "single"; size = { columns: 1, rows: 1 }; }
  tile.appearance.presentation = next;
  Object.assign(tile.placement, size);
  return shrunk;
}
/** A section on the new grid: as wide as it was where that fits, else narrower with its tiles laid out again in reading
 * order. */
function adaptSection(section: Section, tiles: PageTile[], source: PageGrid, target: PageGrid): Unit[] {
  const { placement } = section, width = Math.min(placement.columns, target.columns);
  const shrunk = tiles.map((tile) => shrink(tile, width, source, target)).some(Boolean);
  if (width < placement.columns || shrunk || tiles.some((tile) => right(tile.placement) > width)) {
    const cells = new Cells(width);
    for (const tile of inReadingOrder(tiles)) cells.takeFirst(tile.placement);
    placement.rows = Math.max(1, ...tiles.map((tile) => bottom(tile.placement)));
  }
  placement.columns = width;
  return noHigher(section, tiles, target.rows);
}
/** A section no higher than a page: what makes it so becomes a section of its own, with the same title and icon. */
function noHigher(section: Section, tiles: PageTile[], rows: number): Unit[] {
  const { placement } = section;
  if (placement.rows <= rows) return [{ section, tiles, placement }];
  const stay = tiles.filter((tile) => bottom(tile.placement) <= rows), later = tiles.filter((tile) => !stay.includes(tile));
  placement.rows = Math.max(1, ...stay.map((tile) => bottom(tile.placement)));
  const top = Math.min(...later.map((tile) => tile.placement.row));
  for (const tile of later) tile.placement.row -= top;
  const rest: Section = { ...clone(section), id: instanceId(), placement: { row: 0, column: 0, columns: placement.columns, rows: Math.max(...later.map((tile) => bottom(tile.placement))) } };
  return [{ section, tiles: stay, placement }, ...noHigher(rest, later, rows)];
}
/** A page's loose tiles and sections in reading order, each at its size on the new grid. */
function unitsOf(page: Page, source: PageGrid, target: PageGrid): Unit[] {
  const sections = sectionsOf(page).map((section) => ({ section, tiles: tilesIn(page, section), placement: section.placement }));
  const held = new Set(sections.flatMap((unit) => unit.tiles));
  for (const { tiles, placement } of sections) for (const tile of tiles) { tile.placement.row -= placement.row; tile.placement.column -= placement.column; }
  const loose = page.tiles.filter((tile) => !held.has(tile)).map((tile) => ({ tile, placement: tile.placement }));
  return inReadingOrder<Unit>([...loose, ...sections]).flatMap((unit) => {
    if ("section" in unit) return adaptSection(unit.section, unit.tiles, source, target);
    shrink(unit.tile, target.columns, source, target);
    return [unit];
  });
}
/** A unit on its page, a section's tiles back at their own cells there. */
function stand(page: Page, unit: Unit) {
  if ("tile" in unit) { page.tiles.push(unit.tile); return; }
  (page.sections ??= []).push(unit.section);
  for (const tile of unit.tiles) { tile.placement.row += unit.placement.row; tile.placement.column += unit.placement.column; page.tiles.push(tile); }
}
/** A page on the new grid, with the new pages after it for what it has no room for. */
function adaptPage(page: Page, source: PageGrid, target: PageGrid): Page[] {
  const units = unitsOf(page, source, target), out = [page];
  let cells = new Cells(target.columns, target.rows);
  page.tiles = [];
  delete page.sections;
  const pending = units.filter((unit) => {
    if (!cells.free(unit.placement)) return true;
    cells.take(unit.placement);
    stand(page, unit);
    return false;
  });
  // What does not fit stays on its page where there is room, and goes on to the next new page where there is none.
  for (const unit of pending) {
    if (!cells.takeFirst(unit.placement)) {
      // A page of its own in the row of pages, reached by a swipe or the page keys, even when the page it continues is
      // one only a link opens: no link leads to the new one.
      out.push(emptyPage(page.topbar));
      cells = new Cells(target.columns, target.rows);
      cells.takeFirst(unit.placement);
    }
    stand(out.at(-1)!, unit);
  }
  return out;
}

/** The layout on another grid. More pages than the screen takes refuses the change. The caller shows the result before it
 * is saved; going back to the old grid does not merge the added pages again. */
export function adaptGrid(layout: PageLayout, source: PageGrid, target: PageGrid): PageLayout {
  validatePages(layout, source);
  const draft = clone(layout);
  draft.pages = draft.pages.flatMap((page) => adaptPage(page, source, target));
  if (draft.pages.length > pageLimit(target))
    throw new Error(t("editor.grid.too_many_pages", { grid: `${target.columns} × ${target.rows}`, needed: draft.pages.length, most: pageLimit(target) }));
  return validatePages(draft, target);
}
