// What the pointer carries on a drag: a copy of what was grabbed, as large as it is shown.
import { letGo } from "../model/canvas-room";

/** The copy on the page, and the size the grabbed element is shown at against the one it is laid out at (the page's scale,
 * the map's zoom). `ownSize`: a label carried at its own size, also off a map that is zoomed. */
export function makeGhost(element: HTMLElement, { ownSize = false } = {}): { ghost: HTMLElement; shown: number } {
  const rect = element.getBoundingClientRect(), shown = element.offsetWidth ? rect.width / element.offsetWidth : 1;
  const ghost = carried(element), copy = ghost.firstElementChild as HTMLElement | null;
  ghost.classList.add("drag-ghost");
  if (!ownSize) Object.assign(ghost.style, { width: `${rect.width}px`, height: `${rect.height}px` });
  // A card of a page that is shown scaled (stores/canvas.ts pageScale) is carried at the size it is shown at: its copy
  // keeps the size it is laid out at, scaled alike, so it does not change under the pointer.
  if (copy && ghost.classList.contains("drag-glass") && Math.abs(shown - 1) > 0.01)
    Object.assign(copy.style, { width: `${element.offsetWidth}px`, height: `${element.offsetHeight}px`, transform: `scale(${shown})`, transformOrigin: "0 0" });
  document.body.append(ghost);
  return { ghost, shown };
}
/** The copy off the page, its pictures' memory with it. */
export function dropGhost(ghost: HTMLElement | null) {
  ghost?.querySelectorAll("canvas").forEach((canvas) => letGo(canvas));
  ghost?.remove();
}

// What the pointer carries: a copy of what was grabbed. A card of the mockup is carried in a copy of its glass (app
// 0.4.90): the glass's sizes, faces and colours are the device's (stores/canvas.ts deviceStyle and .device rules), so a
// copy on its own in the page's body lost them and the card changed its letters and its controls the moment it moved.
function carried(element: HTMLElement): HTMLElement {
  const copy = element.cloneNode(true) as HTMLElement;
  // A copied canvas is empty: the card's picture goes along (TileFace.vue).
  const drawn = element.querySelectorAll("canvas");
  copy.querySelectorAll("canvas").forEach((canvas, at) => { canvas.getContext("2d")?.drawImage(drawn[at]!, 0, 0); });
  const device = element.closest<HTMLElement>(".device");
  if (!device) return copy;
  if (element.classList.contains("section-head")) {
    // Its height is counted in the glass's pixels, which are the page's: off the page it fills the copy.
    copy.style.height = "100%";
    bandPicture(element, copy, device);
  }
  const glass = document.createElement("div");
  glass.className = `${device.className} drag-glass`;
  glass.setAttribute("style", device.getAttribute("style") || "");
  glass.style.setProperty("--card-corner", getComputedStyle(element).borderRadius);
  glass.append(copy);
  return glass;
}

// A section's band has no words of its own once the firmware has drawn them in the page's glass (SectionBand.vue): what is
// carried gets that part of the glass, or it would be an empty strip.
function bandPicture(band: HTMLElement, copy: HTMLElement, device: HTMLElement) {
  const page = device.querySelector<HTMLCanvasElement>("canvas.page-glass");
  if (!page || band.querySelector(".section-words")) return;
  const whole = page.getBoundingClientRect(), part = band.getBoundingClientRect(), scale = page.width / whole.width;
  const picture = document.createElement("canvas");
  picture.width = Math.max(1, Math.round(part.width * scale)); picture.height = Math.max(1, Math.round(part.height * scale));
  picture.className = "section-words";
  picture.getContext("2d")?.drawImage(page, (part.left - whole.left) * scale, (part.top - whole.top) * scale, picture.width, picture.height,
    0, 0, picture.width, picture.height);
  copy.replaceChildren(picture);
}
