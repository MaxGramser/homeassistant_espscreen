// Pointer-based drag & drop, mouse and touch, from the library into the mockup, between cells, a whole page to another
// place in the row (app 0.2.121), and the Home label to another page. Touch starts after a short hold so the page still
// scrolls. While dragging, the mockup already shows where everything ends up; the drop confirms exactly that, and a drop
// off the grid changes nothing. A finished drag never doubles as a click.
// Here is the course of a drag, from the press to the drop: the pointer's own bookkeeping, outside any store. What the
// mockup draws of it is the drag store's (stores/drag.ts); what lies under the pointer is hits.ts, the copy it carries
// ghost.ts, and where a tile may land and what a drop does to the draft editor/drop.ts.
import type { ObjectDirective } from "vue";
import { CLICK_AFTER_DRAG_MS, HOLD_MS, SLOP_PX, THRESHOLD_PX } from "../composables/usePointerDrag";
import { dropAt, dropSection, dropTile, NOWHERE } from "../editor/drop";
import { movePage, pagesShown, setHomePage } from "../editor/pages";
import { startTile } from "../editor/tiles";
import { entriesOf, pageOrder, sectionTile, sizeOf } from "../model/layout";
import { useDocumentStore } from "../stores/document";
import { useDragStore } from "../stores/drag";
import type { SectionBlock, Tile } from "../types";
import { dropGhost, makeGhost } from "./ghost";
import { behind, grabbedCell, keyAt, pageAt, pageIdAt, slotAt } from "./hits";
import { dragScrollers, edgeStep, visibleSpan } from "./scrolling";

type DragSource = { kind: "tile"; tile: Tile } | { kind: "entity"; id: string; tile?: Tile } | { kind: "page"; page: number }
  // A section carried whole by its band (docs/PAGES.md "Sections"): it goes as one block, its tiles with it.
  | { kind: "section"; id: string }
  // The Home label of a page, carried to the page that becomes Home.
  | { kind: "home"; id: string };
type Drag = {
  source: DragSource | null; element: HTMLElement | null; ghost: HTMLElement | null; timer: number;
  start: { x: number; y: number } | null; offset: { x: number; y: number }; pointerId: number | null;
  suppressUntil: number; last: { x: number; y: number } | null; scroller: number;
  // What the mockup shows a landing for: the cell pointed at and the cell the tile's first cell would take, and on a
  // console which half of an instrument. Worked out again only when that changes.
  aimed: string; slot: number;
  // The cell of the carried tile it was taken by, from its top left (grabbedCell): that cell lands under the pointer.
  grab: { column: number; row: number };
};
const idle = (): Drag => ({ source: null, element: null, ghost: null, timer: 0, start: null, offset: { x: 0, y: 0 }, pointerId: null, suppressUntil: 0, last: null, scroller: 0, aimed: "", slot: -1, grab: { column: 0, row: 0 } });
const drag = idle();

export const vDrag: ObjectDirective<HTMLElement, DragSource | null> = {
  mounted(element, binding) {
    (element as any).__dragSource = binding.value;
    element.dataset.drag = "";
    element.addEventListener("pointerdown", (e: PointerEvent) => {
      const source = (element as any).__dragSource as DragSource;
      // A press belongs to the innermost button or draggable under it: a bedside clock's key, its empty place and a
      // card's remove key are pressed, not the card around them. The card that took the pointer here also took the
      // click, so a key could never be opened (GitHub #93).
      const owner = (e.target as HTMLElement).closest("button, [data-drag]");
      if (!source || owner !== element || e.button !== 0 || (element as HTMLButtonElement).disabled) return;
      // No text selection while the mouse drags; touch keeps its default so the page can scroll.
      if (e.pointerType !== "touch") e.preventDefault();
      Object.assign(drag, { source, element, start: { x: e.clientX, y: e.clientY }, pointerId: e.pointerId });
      // A fast flick may leave the card before its first move event: keep the pointer until the drag begins.
      try { element.setPointerCapture(e.pointerId); } catch { /* the pointer is gone already: the drag goes on without it */ }
      clearTimeout(drag.timer);
      if (e.pointerType === "touch") drag.timer = window.setTimeout(() => beginDrag(e), HOLD_MS);
    });
    element.addEventListener("pointermove", (e: PointerEvent) => {
      if (useDragStore().active || !drag.start || drag.element !== element) return;
      const distance = Math.hypot(e.clientX - drag.start.x, e.clientY - drag.start.y);
      if (e.pointerType === "touch") { if (distance > SLOP_PX) { clearTimeout(drag.timer); drag.start = null; } return; }
      if (distance >= THRESHOLD_PX) beginDrag(e);
    });
    const cancel = () => { if (drag.element === element && !useDragStore().active) { clearTimeout(drag.timer); drag.start = null; } };
    element.addEventListener("pointerup", cancel);
    element.addEventListener("pointercancel", cancel);
    // Chrome on Android (a Samsung phone, the Home Assistant app) sends every move of a finger to the node it landed
    // on, also once the mockup has drawn that node away: the card under the finger is drawn again as the tile is carried
    // over another one. Such a node is no longer in the page, so the listener the drag adds to the page no longer heard
    // its moves, the page scrolled under the finger, Chrome cancelled the pointer and the tile went back halfway. The node
    // itself now stops its moves while a drag is under way, for as long as the finger is down (Safari on iOS never
    // showed it). The card's own listener is there from the start, so a move over it can be stopped whatever else listens to the page. A finger held on the
    // card is also no long press: no menu, no text selected, no picture of the card dragged out of the page, each of
    // which ends the pointer as well.
    element.addEventListener("touchmove", blockScroll, { passive: false });
    element.addEventListener("touchstart", (e) => holdNode(e.target), { passive: true });
    element.addEventListener("contextmenu", (e) => { if (drag.element === element && (drag.start || useDragStore().active)) e.preventDefault(); });
    element.addEventListener("dragstart", (e) => e.preventDefault());
  },
  updated(element, binding) {
    (element as any).__dragSource = binding.value;
  },
};

const blockSlot = (block: SectionBlock) => {
  const { grid } = useDocumentStore().editorLayout;
  return block.page * grid.slots + block.row * grid.columns + block.column;
};
/** The tile a source carries: itself, a new one, or for a section one of its block's size (model/layout.ts sectionTile). */
function carriedTile(source: DragSource, block?: SectionBlock): Tile | null {
  if (source.kind === "tile") return source.tile;
  if (source.kind === "entity") return source.tile ?? startTile(source.id);
  return block ? sectionTile(block, blockSlot(block)) : null;
}
function beginDrag(e: PointerEvent) {
  const dragging = useDragStore();
  if (dragging.active || !drag.start || !drag.source || !drag.element) return;
  const source = drag.source;
  // A section is carried with its tiles.
  const block = source.kind === "section" ? useDocumentStore().layout?.sections?.find((b) => b.id === source.id) : undefined;
  if (source.kind === "section" && !block) return;
  // The row as it stands, read before the drag begins: from here on a tile drag adds a page to it.
  const pages = pagesShown();
  dragging.active = true;
  dragging.section = block?.id ?? null;
  dragging.moving = carriedTile(source, block);
  // A page keeps its own place until the pointer names another one; the ghost is the label you grabbed it by.
  dragging.page = source.kind === "page" ? { from: source.page, to: source.page, order: pageOrder(pages, source.page, source.page) } : null;
  dragging.home = source.kind === "home" ? { from: source.id, to: source.id } : null;
  dragging.preview = null;
  getSelection()?.removeAllRanges();
  const rect = drag.element.getBoundingClientRect(), label = source.kind === "home", { ghost, shown } = makeGhost(drag.element, { ownSize: label });
  drag.ghost = ghost;
  // Held by the point it was taken by; a label at its own size by the same point of that.
  drag.offset = { x: (e.clientX - rect.left) / (label ? shown : 1), y: (e.clientY - rect.top) / (label ? shown : 1) };
  // Where the press was, not where the drag began a few pixels later: the cell a finger or the mouse took the tile by.
  drag.grab = source.kind === "tile" ? grabbedCell(drag.element, drag.start.x, drag.start.y) : { column: 0, row: 0 };
  // The mockup re-renders while hovering, so the pointer is followed on the document, not the card.
  document.addEventListener("pointermove", moveDrag);
  document.addEventListener("pointerup", finishDrag);
  document.addEventListener("pointercancel", finishDrag);
  try { drag.element.releasePointerCapture(drag.pointerId!); } catch { /* no longer captured */ }
  try { document.documentElement.setPointerCapture(drag.pointerId!); } catch { /* the pointer is gone already */ }
  document.addEventListener("touchmove", blockScroll, { passive: false });
  // Near the edges the pages scroll along, so every page can be reached.
  drag.scroller = window.setInterval(() => {
    if (!drag.last) return;
    const { x, y } = dragScrollers(document);
    const dx = x ? edgeStep(drag.last.x, visibleSpan(x, "x")) : 0;
    const dy = y ? edgeStep(drag.last.y, visibleSpan(y, "y")) : 0;
    x?.scrollBy(dx, 0);
    y?.scrollBy(0, dy);
    if (dx || dy) aim(drag.last.x, drag.last.y);
  }, 16);
  moveDrag(e);
}
function blockScroll(e: TouchEvent) { if (useDragStore().active) e.preventDefault(); }
// The node a finger landed on stops its moves while a drag is under way, until the finger lifts.
function holdNode(node: EventTarget | null) {
  if (!node) return;
  const done = () => {
    node.removeEventListener("touchmove", blockScroll as EventListener);
    node.removeEventListener("touchend", done);
    node.removeEventListener("touchcancel", done);
  };
  node.addEventListener("touchmove", blockScroll as EventListener, { passive: false });
  node.addEventListener("touchend", done);
  node.addEventListener("touchcancel", done);
}
function finishDrag(e: PointerEvent) { if (e.pointerId === drag.pointerId) endDrag(e.type === "pointerup"); }
function moveDrag(e: PointerEvent) {
  if (!drag.ghost || e.pointerId !== drag.pointerId) return;
  drag.last = { x: e.clientX, y: e.clientY };
  drag.ghost.style.transform = `translate(${e.clientX - drag.offset.x}px, ${e.clientY - drag.offset.y}px)`;
  aim(e.clientX, e.clientY);
}
// What the pointer is over: a cell for a tile, a place in the row of pages for a page, a page for the Home label.
function aim(x: number, y: number) {
  const dragging = useDragStore();
  if (dragging.page) return setPageTarget(pageAt(x, y));
  if (dragging.home) { dragging.home.to = pageIdAt(x, y) ?? dragging.home.from; return; }
  // A section lands with its top left corner in the cell under the band's top left corner, as it is carried.
  if (dragging.section) return aimTile(slotAt(x - drag.offset.x + 12, y - drag.offset.y + (drag.ghost?.offsetHeight ?? 0) + 12), x);
  // A key place under a bedside clock takes a tile as a cell does (app 0.4.12); it is checked first, since it lies on
  // the clock's card, which is a cell too.
  dragging.key = dragging.moving && keyAt(dragging.moving, x, y);
  if (dragging.key) { drag.aimed = ""; dragging.show(NOWHERE); }
  else aimTile(slotAt(x, y), x);
}
// The cell under the pointer is the cell the tile was taken by; its first cell lies that far up and to the left.
function aimTile(pointed: number, x: number) {
  const dragging = useDragStore(), moving = dragging.moving;
  if (!moving) return;
  const slot = useDocumentStore().editorLayout.anchorAt(pointed, sizeOf(moving), drag.grab), after = pointed >= 0 && behind(pointed, x);
  const aimed = [pointed, slot, after].join();
  if (drag.aimed === aimed) return;
  drag.aimed = aimed;
  drag.slot = slot;
  dragging.show(dropAt(moving, { pointed, slot, after, section: dragging.section }));
}
// Off the row the page goes back where it came from, so a drop away from the pages changes nothing.
function setPageTarget(place: number) {
  const dragging = useDragStore(), doc = useDocumentStore(), page = dragging.page;
  if (!page || !doc.layout) return;
  const to = place < 0 ? page.from : place;
  if (to === page.to) return;
  page.to = to;
  page.order = pageOrder(pagesShown(), page.from, to);
  dragging.preview = doc.editorLayout.reorderPages(entriesOf(doc.layout), page.order);
}
function endDrag(drop: boolean) {
  const dragging = useDragStore(), { moving, page, home, key, section } = dragging, slot = drag.slot;
  const landing = { preview: dragging.preview, blocks: dragging.previewBlocks, refused: dragging.refused, reason: dragging.reason };
  document.removeEventListener("pointermove", moveDrag);
  document.removeEventListener("pointerup", finishDrag);
  document.removeEventListener("pointercancel", finishDrag);
  document.removeEventListener("touchmove", blockScroll);
  try { document.documentElement.releasePointerCapture(drag.pointerId!); } catch { /* no longer captured */ }
  dropGhost(drag.ghost);
  clearInterval(drag.scroller);
  const fresh = drag.source?.kind === "entity";
  Object.assign(drag, idle(), { suppressUntil: Date.now() + CLICK_AFTER_DRAG_MS });
  dragging.clear();
  if (!drop) return;
  // A page lands exactly where the row showed it; the move takes its title and its Go to page tiles with it. Home goes to
  // the page that showed the label; let go on its own page or away from the pages it stays.
  if (page) movePage(page.from, page.to);
  else if (home) { if (home.to !== home.from) setHomePage(home.to); }
  else if (section) dropSection(landing);
  else if (moving) void dropTile(moving, { ...landing, key, slot, fresh });
}
// A finished drag is no click (startDrag, from boot.ts): the click the browser sends after it stops before anything sees it.
function swallowClick(e: MouseEvent) { if (Date.now() < drag.suppressUntil) { e.stopPropagation(); e.preventDefault(); } }
export function startDrag() {
  window.addEventListener("click", swallowClick, true);
  return () => window.removeEventListener("click", swallowClick, true);
}
/** A drag still under way lets go of the page, as a cancelled one does, and the pointer's bookkeeping starts again (between
 * tests, tests/setup.ts). */
export function resetDrag() {
  clearTimeout(drag.timer);
  if (drag.ghost) endDrag(false);
  Object.assign(drag, idle());
}
