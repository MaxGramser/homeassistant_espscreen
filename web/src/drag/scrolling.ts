// What scrolls along while something is dragged near an edge of the editor, and how far: the row of pages sideways, the
// canvas up and down. The mockup's drag and the band over tiles (composables/useBandSelect.ts) both go by it.

// True when the element scrolls along that axis: more content than room, and an overflow that lets it scroll.
export function scrollsAlong(element: Element | null, axis: "x" | "y") {
  if (!element) return false;
  const more = axis === "x" ? element.scrollWidth > element.clientWidth : element.scrollHeight > element.clientHeight;
  const overflow = getComputedStyle(element)[axis === "x" ? "overflowX" : "overflowY"];
  return more && (overflow === "auto" || overflow === "scroll");
}
// What a drag near an edge scrolls, per axis (app 0.2.78). The row of pages scrolls sideways on its own (on every width
// since app 0.4.32, so the toolbar above it stays), and the canvas up and down; at 960 px and narrower (a phone, also in
// the Home Assistant app) the canvas grows with its content and the page itself scrolls up and down, so a tile can
// still reach page 2 and beyond.
export function dragScrollers(doc: Document): { x: Element | null; y: Element | null } {
  const pages = doc.querySelector(".pages"), canvas = doc.querySelector(".canvas");
  return {
    x: scrollsAlong(pages, "x") ? pages : canvas,
    y: scrollsAlong(canvas, "y") ? canvas : doc.scrollingElement,
  };
}
// The part of a scroller on screen along one axis; the page itself is the whole window.
export function visibleSpan(element: Element, axis: "x" | "y"): [number, number] {
  const view = axis === "x" ? window.innerWidth : window.innerHeight;
  if (element === element.ownerDocument.scrollingElement) return [0, view];
  const r = element.getBoundingClientRect();
  return axis === "x" ? [Math.max(r.left, 0), Math.min(r.right, view)] : [Math.max(r.top, 0), Math.min(r.bottom, view)];
}
// Within 60 px of either end the scroller moves 12 px per step towards that end.
export function edgeStep(position: number, [start, end]: [number, number]) {
  return position < start + 60 ? -12 : position > end - 60 ? 12 : 0;
}
