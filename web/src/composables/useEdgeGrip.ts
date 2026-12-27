// A grip at the right or bottom edge of something on the page (a tile, a section), held to make it wider or higher: where
// the pointer stands against where it took hold, in cells of the grid. The pointer is followed on the whole window while
// the edge is held, and Escape lets go of it with nothing changed. The click the browser sends after a release beyond the
// grip lands on the page under it, which would choose the page: it is no click.
import { useEventListener } from "@vueuse/core";
import { shallowRef } from "vue";
import { useGesture } from "./useGesture";

export type Axis = "columns" | "rows";
export const AXES: readonly Axis[] = ["columns", "rows"];
const along = (event: PointerEvent, axis: Axis) => (axis === "columns" ? event.clientX : event.clientY);
/** What an arrow key on a grip asks: one cell less, one more, or nothing (0). */
export const arrowStep = (event: KeyboardEvent, axis: Axis) =>
  (axis === "columns" ? { ArrowLeft: -1, ArrowRight: 1 } : { ArrowUp: -1, ArrowDown: 1 } as Record<string, number>)[event.key as "ArrowLeft"] ?? 0;

export type EdgeGripOptions = {
  /** The pointer moved: the length it asks for, in cells, not rounded. */
  onMove: (cells: number, axis: Axis) => void;
  /** Let go, with the length asked for; the hold has ended. */
  onDrop: (cells: number, axis: Axis) => void;
  /** The hold ended, by a release, Escape or the pointer taken away. */
  onEnd?: () => void;
  /** A scroll ends it as well: what is shown stands on the window, not on the page. */
  endOnScroll?: boolean;
};

export function useEdgeGrip({ onMove, onDrop, onEnd, endOnScroll }: EdgeGripOptions) {
  const following = useGesture(), held = shallowRef<Axis | null>(null);
  let hold: { axis: Axis; pointer: number; start: number; pitch: number; cells: number } | null = null;
  const asked = (event: PointerEvent) => hold!.cells + (along(event, hold!.axis) - hold!.start) / hold!.pitch;

  /** Takes hold of an edge: `cells` long now, `pitch` pixels to a cell with its gap. */
  function take(event: PointerEvent, axis: Axis, { cells, pitch }: { cells: number; pitch: number }) {
    hold = { axis, pointer: event.pointerId, start: along(event, axis), pitch, cells };
    held.value = axis;
    event.preventDefault();
    following.begin(() => {
      useEventListener(window, "pointermove", (e: PointerEvent) => {
        if (!hold || e.pointerId !== hold.pointer) return;
        e.preventDefault();
        onMove(asked(e), hold.axis);
      });
      useEventListener(window, "pointerup", (e: PointerEvent) => {
        if (!hold || e.pointerId !== hold.pointer) return;
        const cells = asked(e), { axis } = hold;
        swallowClick();
        letGo();
        onDrop(cells, axis);
      });
      useEventListener(window, "pointercancel", letGo);
      useEventListener(window, "keydown", (e: KeyboardEvent) => { if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); letGo(); } }, { capture: true });
      if (endOnScroll) useEventListener(window, "scroll", letGo, { capture: true });
    });
  }
  function letGo() {
    if (!hold) return;
    hold = null;
    held.value = null;
    following.end();
    onEnd?.();
  }
  return { held, take, letGo };
}
function swallowClick() {
  const swallow = (click: MouseEvent) => { click.stopPropagation(); click.preventDefault(); };
  window.addEventListener("click", swallow, { capture: true, once: true });
  setTimeout(() => window.removeEventListener("click", swallow, { capture: true }), 0);
}
