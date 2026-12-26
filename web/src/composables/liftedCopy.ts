// What the pointer holds while a row of a list or a page on the map is dragged: a copy of it that follows the pointer over
// everything, as drag.ts carries a tile, a section, a page and the Home label. The copy stands in the page's body, away from
// what gave the element its ink, its letters and its ground, so it takes those along; it keeps the size it is shown at, also
// off a map that is zoomed. While it is in the air the page selects no text. Who lifts it lets go of it (`drop`), also when
// the drag is cancelled.
import { letGo } from "../model/canvas-room";

export type LiftedCopy = { move: (at: { clientX: number; clientY: number }) => void; drop: () => void };

// The first ground behind an element that nothing shows through: rgb() without an alpha, a colour without one after a "/".
function groundOf(element: HTMLElement) {
  for (let at: HTMLElement | null = element; at; at = at.parentElement) {
    const ground = getComputedStyle(at).backgroundColor;
    if (ground && ground !== "transparent" && !ground.startsWith("rgba(") && !ground.includes("/")) return ground;
  }
  return "";
}

/** Lifts a copy of `element`, held by the point it was pressed at. */
export function liftCopy(element: HTMLElement, press: { clientX: number; clientY: number }): LiftedCopy {
  const rect = element.getBoundingClientRect(), style = getComputedStyle(element);
  // How much a zoomed map shows it smaller or larger; a fraction of a pixel that offsetWidth rounds off is no zoom.
  const ratio = element.offsetWidth ? rect.width / element.offsetWidth : 1, shown = Math.abs(ratio - 1) > 0.02 ? ratio : 1;
  const ghost = document.createElement("div"), copy = element.cloneNode(true) as HTMLElement;
  for (const part of [copy, ...copy.querySelectorAll("[id]")]) part.removeAttribute("id");
  // A copied canvas is empty: its picture goes along.
  const drawn = element.querySelectorAll("canvas");
  copy.querySelectorAll("canvas").forEach((canvas, at) => { canvas.getContext("2d")?.drawImage(drawn[at]!, 0, 0); });
  copy.style.width = copy.style.height = "100%";
  copy.style.margin = "0";
  ghost.className = "drag-ghost lifted-copy";
  ghost.setAttribute("aria-hidden", "true");
  Object.assign(ghost.style, { width: `${rect.width / shown}px`, height: `${rect.height / shown}px`, transformOrigin: "0 0",
    color: style.color, fontFamily: style.fontFamily, fontSize: style.fontSize, fontWeight: style.fontWeight, lineHeight: style.lineHeight,
    letterSpacing: style.letterSpacing, background: groundOf(element), borderRadius: style.borderRadius });
  ghost.append(copy);
  const held = { x: press.clientX - rect.left, y: press.clientY - rect.top };
  const move: LiftedCopy["move"] = (at) => {
    ghost.style.transform = `translate(${at.clientX - held.x}px, ${at.clientY - held.y}px)${shown !== 1 ? ` scale(${shown})` : ""}`;
  };
  move(press);
  document.body.append(ghost);
  document.documentElement.classList.add("lifting");
  return { move, drop: () => {
    ghost.querySelectorAll("canvas").forEach((canvas) => letGo(canvas));
    ghost.remove();
    document.documentElement.classList.remove("lifting");
  } };
}
