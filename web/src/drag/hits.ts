// What lies under the pointer on the mockup, read from the page as it is drawn: a cell, a key place under a bedside clock,
// a page. Only questions: where something may land is editor/drop.ts's.
import rules from "../model/page-rules.json";
import { useDocumentStore } from "../stores/document";
import type { KeyPlace } from "../stores/drag";
import type { Tile } from "../types";
import { visibleSpan } from "./scrolling";

// The cell of a card that a point is on, from the card's top left, by the cells it covers (its data-columns and
// data-rows, as slotAt reads them): a 2 x 2 card taken by its lower right quarter is held by its cell (1, 1).
export function grabbedCell(card: HTMLElement, x: number, y: number) {
  const r = card.getBoundingClientRect();
  const columns = Number(card.dataset.columns || 1), rows = Number(card.dataset.rows || 1);
  const along = (offset: number, size: number, count: number) => size > 0 ? Math.max(0, Math.min(count - 1, Math.floor(offset / size * count))) : 0;
  return { column: along(x - r.left, r.width, columns), row: along(y - r.top, r.height, rows) };
}
// Only a tile that may be a key looks for a key place (rules.keyDomains), and never one of its own clock's.
export function keyAt(moving: Tile, x: number, y: number): KeyPlace | null {
  if (!(rules.keyDomains as string[]).includes(moving.entity.split(".")[0])) return null;
  for (const place of document.querySelectorAll<HTMLElement>(".pages [data-key][data-holder]")) {
    if (place.dataset.holder === moving.id) continue;
    const r = place.getBoundingClientRect();
    if (x >= r.left - 6 && x <= r.right + 6 && y >= r.top - 6 && y <= r.bottom + 6)
      return { holder: place.dataset.holder!, key: Number(place.dataset.key) };
  }
  return null;
}
// The cell under the pointer: the nearest card or empty cell (the gaps between them count
// too); on a wide card the left or right half decides. -1 away from the mockup.
export function slotAt(x: number, y: number) {
  let best: { cell: HTMLElement; r: DOMRect } | null = null, nearest = Infinity;
  for (const cell of document.querySelectorAll<HTMLElement>(".pages [data-slot]")) {
    const r = cell.getBoundingClientRect();
    const distance = Math.hypot(Math.max(r.left - x, 0, x - r.right), Math.max(r.top - y, 0, y - r.bottom));
    if (distance < nearest) { nearest = distance; best = { cell, r }; }
  }
  if (!best || nearest > 16) return -1;
  let slot = Number(best.cell.dataset.slot);
  const columns = Number(best.cell.dataset.columns || 1), rows = Number(best.cell.dataset.rows || 1);
  const column = Math.max(0, Math.min(columns - 1, Math.floor((x - best.r.left) / best.r.width * columns)));
  const row = Math.max(0, Math.min(rows - 1, Math.floor((y - best.r.top) / best.r.height * rows)));
  slot += row * useDocumentStore().editorLayout.grid.columns + column;
  return slot;
}
// The place in the row under the pointer, by the mockups as they stand right now: the page nearest to it, which
// while dragging is the moved page itself as long as the pointer stays on it. -1 away from the row.
export function pageAt(x: number, y: number) {
  return nearestRect([...document.querySelectorAll<HTMLElement>(".pages .page:not(.ghost)")].map((page) => page.getBoundingClientRect()), x, y);
}
// The page under the pointer by its id, in the row and on the map alike; none away from the pages or where
// the library lies over them.
export function pageIdAt(x: number, y: number) {
  const canvas = document.querySelector(".canvas");
  const inside = (at: number, axis: "x" | "y") => { const [start, end] = visibleSpan(canvas!, axis); return at >= start && at <= end; };
  if (!canvas || !inside(x, "x") || !inside(y, "y")) return undefined;
  const pages = [...document.querySelectorAll<HTMLElement>("[data-page-id]")];
  return pages[nearestRect(pages.map((page) => page.getBoundingClientRect()), x, y)]?.dataset.pageId;
}
// The rectangle nearest to a point, or -1 when the nearest one is further off than `tolerance`.
export function nearestRect(rects: { left: number; right: number; top: number; bottom: number }[], x: number, y: number, tolerance = 40) {
  let best = -1, nearest = Infinity;
  rects.forEach((r, index) => {
    const distance = Math.hypot(Math.max(r.left - x, 0, x - r.right), Math.max(r.top - y, 0, y - r.bottom));
    if (distance < nearest) { nearest = distance; best = index; }
  });
  return nearest > tolerance ? -1 : best;
}
// Whether the pointer is over the right half of the instrument at `slot`: a tile let go there goes behind it.
export function behind(slot: number, x: number) {
  const card = document.querySelector<HTMLElement>(`.pages .tile[data-slot="${slot}"]`)?.getBoundingClientRect();
  return Boolean(card && x > card.left + card.width / 2);
}
