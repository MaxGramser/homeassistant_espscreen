// A tile or a page brought into sight on the mockup once it is drawn: one opened from elsewhere (the overview's broken
// tiles, the sidebar, ⌘K, the Dock in a page's settings) may stand far to the side of the row of pages. Only the boxes
// around it that scroll move (the row of pages across, the canvas down), never the window: a phone's page would otherwise
// slide sideways under its sheet. Quiet motion unless the person asked for none. The ids are instance ids (hex digits),
// safe in a selector as they are.
import { nextTick } from "vue";

const scrolls = (element: HTMLElement, axis: "x" | "y") => {
  const style = getComputedStyle(element), overflow = axis === "x" ? style.overflowX : style.overflowY;
  return ["auto", "scroll"].includes(overflow) && (axis === "x" ? element.scrollWidth > element.clientWidth : element.scrollHeight > element.clientHeight);
};

/** How a box scrolls to what is asked for: smoothly, or at once for a person who asked for less motion. */
export const scrollMotion = (): ScrollBehavior => typeof matchMedia === "function" && matchMedia("(prefers-reduced-motion: reduce)").matches ? "auto" : "smooth";

export const revealTile = (id: string) => reveal(`[data-tile-id="${id}"]`);
export const revealPage = (id: string) => reveal(`[data-page-id="${id}"]`);

async function reveal(selector: string) {
  await nextTick();
  const shown = document.querySelector<HTMLElement>(`.pages ${selector}`);
  if (!shown) return;
  const behavior = scrollMotion();
  let across: HTMLElement | null = null, down: HTMLElement | null = null;
  for (let box = shown.parentElement; box && box !== document.body && (!across || !down); box = box.parentElement) {
    if (!across && scrolls(box, "x")) across = box;
    if (!down && scrolls(box, "y")) down = box;
  }
  const at = shown.getBoundingClientRect();
  if (across) {
    const room = across.getBoundingClientRect();
    across.scrollBy({ left: at.left + at.width / 2 - (room.left + room.width / 2), behavior });
  }
  if (down) {
    const room = down.getBoundingClientRect();
    const by = at.top < room.top ? at.top - room.top - 16 : at.bottom > room.bottom ? at.bottom - room.bottom + 16 : 0;
    if (by) down.scrollBy({ top: by, behavior });
  }
}
