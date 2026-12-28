// What a drag near an edge scrolls (app 0.2.78): on a phone the row of pages sideways and the page itself up and
// down, on a wide window the canvas both ways.
import { beforeEach, describe, expect, it, vi } from "vitest";
import { HOLD_MS } from "../src/composables/usePointerDrag";
import { vDrag } from "../src/drag";
import { grabbedCell, nearestRect, slotAt } from "../src/drag/hits";
import { dragScrollers, edgeStep, scrollsAlong } from "../src/drag/scrolling";
import { useDragStore } from '../src/stores/drag';
import { useDocumentStore } from "../src/stores/document";

let doc: ReturnType<typeof useDocumentStore>;
beforeEach(() => { doc = useDocumentStore(); });

// jsdom has no layout: give an element the sizes a browser would measure, and the overflow longhands it computes.
function sized(element: HTMLElement, size: { scrollWidth?: number; clientWidth?: number; scrollHeight?: number; clientHeight?: number }) {
  for (const [key, value] of Object.entries(size)) Object.defineProperty(element, key, { configurable: true, value });
  return element;
}
let canvas: HTMLElement, pages: HTMLElement;
beforeEach(() => {
  document.body.innerHTML = '<div class="canvas"><div class="pages"></div></div>';
  canvas = document.querySelector<HTMLElement>(".canvas")!;
  pages = document.querySelector<HTMLElement>(".pages")!;
});

describe("the scroller of a drag", () => {
  it('targets each covered cell of a multi-row tile and clamps nearby gaps', () => {
    doc.documentGrid = { columns: 3, rows: 3 };
    pages.innerHTML = '<div data-slot="10" data-columns="2" data-rows="2"></div>';
    const tile = pages.firstElementChild as HTMLElement;
    tile.getBoundingClientRect = () => ({ left: 20, top: 40, right: 220, bottom: 240, width: 200, height: 200 } as DOMRect);
    expect(slotAt(30, 50)).toBe(10);
    expect(slotAt(150, 50)).toBe(11);
    expect(slotAt(30, 170)).toBe(13);
    expect(slotAt(150, 170)).toBe(14);
    expect(slotAt(230, 250)).toBe(14);
    expect(slotAt(260, 270)).toBe(-1);
    tile.dataset.columns = '1';
    expect(slotAt(150, 170)).toBe(13);
    doc.documentGrid = { columns: 2, rows: 3 };
  });
  it("knows the cell of a card it was taken by", () => {
    pages.innerHTML = '<div data-slot="10" data-columns="2" data-rows="2"></div>';
    const tile = pages.firstElementChild as HTMLElement;
    tile.getBoundingClientRect = () => ({ left: 20, top: 40, right: 220, bottom: 240, width: 200, height: 200 } as DOMRect);
    expect(grabbedCell(tile, 30, 50)).toEqual({ column: 0, row: 0 });
    expect(grabbedCell(tile, 210, 230)).toEqual({ column: 1, row: 1 });
    expect(grabbedCell(tile, 150, 60)).toEqual({ column: 1, row: 0 });
    // A press on its edge counts as the cell it is on; a single card is always its own first cell.
    expect(grabbedCell(tile, 220, 240)).toEqual({ column: 1, row: 1 });
    tile.dataset.columns = "1"; tile.dataset.rows = "1";
    expect(grabbedCell(tile, 210, 230)).toEqual({ column: 0, row: 0 });
  });
  it("scrolls the canvas both ways on a wide window", () => {
    // The canvas scrolls (overflow: auto); the row of pages is wider than it but doesn't scroll itself.
    Object.assign(canvas.style, { overflowX: "auto", overflowY: "auto" });
    sized(canvas, { scrollWidth: 1800, clientWidth: 900, scrollHeight: 1200, clientHeight: 700 });
    sized(pages, { scrollWidth: 1800, clientWidth: 900 });
    const { x, y } = dragScrollers(document);
    expect(x).toBe(canvas);
    expect(y).toBe(canvas);
  });
  it("scrolls the row of pages sideways and the page up and down on a phone", () => {
    // At 960 px and narrower: the canvas is overflow: visible and the row of pages overflow-x: auto.
    Object.assign(canvas.style, { overflowX: "visible", overflowY: "visible" });
    pages.style.overflowX = "auto";
    sized(canvas, { scrollWidth: 390, clientWidth: 390, scrollHeight: 900, clientHeight: 900 });
    sized(pages, { scrollWidth: 1400, clientWidth: 358 });
    const { x, y } = dragScrollers(document);
    expect(x).toBe(pages);
    expect(y).toBe(document.scrollingElement);
  });
  it("falls back to the canvas when the row of pages fits", () => {
    pages.style.overflowX = "auto";
    sized(pages, { scrollWidth: 358, clientWidth: 358 });
    expect(dragScrollers(document).x).toBe(canvas);
    expect(scrollsAlong(null, "x")).toBe(false);
  });
});

describe("the step near an edge", () => {
  it("moves 12 px towards an edge within 60 px of it, and not in between", () => {
    expect(edgeStep(10, [0, 400])).toBe(-12);
    expect(edgeStep(200, [0, 400])).toBe(0);
    expect(edgeStep(390, [0, 400])).toBe(12);
    expect(edgeStep(120, [100, 900])).toBe(-12);
  });
});

// Where a page being dragged would land (app 0.2.121): the mockup nearest to the pointer, by the row as it stands.
describe("the place in the row under the pointer", () => {
  const row = [
    { left: 20, right: 320, top: 100, bottom: 400 },
    { left: 338, right: 638, top: 100, bottom: 400 },
    { left: 656, right: 956, top: 100, bottom: 400 },
  ];
  it("names the page the pointer is on, the gap between two, and nothing far from the row", () => {
    expect(nearestRect(row, 100, 200)).toBe(0);
    expect(nearestRect(row, 700, 150)).toBe(2);
    // In the gap the nearer of the two wins, so the row only changes once the pointer has really left a page.
    expect(nearestRect(row, 324, 200)).toBe(0);
    expect(nearestRect(row, 334, 200)).toBe(1);
    // Just past the last page still counts, well past it does not.
    expect(nearestRect(row, 980, 200)).toBe(2);
    expect(nearestRect(row, 1200, 200)).toBe(-1);
    expect(nearestRect(row, 400, 600)).toBe(-1);
    expect(nearestRect([], 100, 200)).toBe(-1);
  });
});

// A press belongs to the innermost button or draggable under it (GitHub #93): a bedside clock's key drags and opens
// as the key, its empty place is pressed as a button, and neither is taken over by the clock's card around them.
describe("who a press belongs to", () => {
  function pointer(type: string, target: Element, x: number) {
    const event = new MouseEvent(type, { bubbles: true, cancelable: true, clientX: x, clientY: 10, button: 0 });
    Object.defineProperties(event, { pointerId: { value: 1 }, pointerType: { value: "mouse" } });
    target.dispatchEvent(event);
  }
  it("drags a key under its clock, not the clock", () => {
    const clock = { entity: "screen.nightstand", name: "", slot: 0, id: "clock" }, key = { entity: "light.bed", name: "Bed", slot: -1, id: "key", in: "screen.nightstand", key: 0 };
    pages.innerHTML = '<div class="tile"><span class="key-place"><button class="round-key">Bed</button></span><button class="key-empty">+</button></div>';
    const card = pages.querySelector<HTMLElement>(".tile")!, round = pages.querySelector<HTMLElement>(".round-key")!;
    vDrag.mounted!(card, { value: { kind: "tile", tile: clock } } as any, null as any, null as any);
    vDrag.mounted!(round, { value: { kind: "tile", tile: key } } as any, null as any, null as any);
    pointer("pointerdown", round, 0);
    pointer("pointermove", round, 20);
    expect(useDragStore().active).toBe(true);
    expect(useDragStore().moving).toEqual(key);
    pointer("pointerup", document.documentElement, 20);
    expect(useDragStore().active).toBe(false);
    // The empty place is a button of its own: pressing it starts no drag of the clock.
    pointer("pointerdown", pages.querySelector(".key-empty")!, 0);
    pointer("pointermove", card, 20);
    expect(useDragStore().active).toBe(false);
  });
});

// Chrome on Android decides when a finger lands whether its moves can be stopped: a card carries a touchmove listener
// that may stop them from the start, and stops them only while a drag is under way; a finger held on it opens no menu.
describe("a finger on a card", () => {
  function touch(type: string, target: Element) {
    const event = new Event(type, { bubbles: true, cancelable: true });
    target.dispatchEvent(event);
    return event;
  }
  function pointer(type: string, target: Element, x: number) {
    const event = new MouseEvent(type, { bubbles: true, cancelable: true, clientX: x, clientY: 10, button: 0 });
    Object.defineProperties(event, { pointerId: { value: 2 }, pointerType: { value: "touch" } });
    target.dispatchEvent(event);
    return event;
  }
  it("is followed by a listener that may stop the page scrolling, before any drag begins", () => {
    vi.useFakeTimers();
    pages.innerHTML = '<div class="tile"></div>';
    const card = pages.querySelector<HTMLElement>(".tile")!, added: [string, unknown][] = [];
    const add = card.addEventListener.bind(card);
    card.addEventListener = ((type: string, listener: any, options?: any) => { added.push([type, options]); add(type, listener, options); }) as any;
    vDrag.mounted!(card, { value: { kind: "tile", tile: { entity: "light.a", name: "", slot: 0, id: "a" } } } as any, null as any, null as any);
    expect(added).toContainEqual(["touchmove", { passive: false }]);
    // Scrolling stays the page's until the hold makes it a drag.
    expect(touch("touchmove", card).defaultPrevented).toBe(false);
    pointer("pointerdown", card, 0);
    expect(touch("contextmenu", card).defaultPrevented).toBe(true);
    vi.advanceTimersByTime(HOLD_MS);
    expect(useDragStore().active).toBe(true);
    expect(touch("touchmove", card).defaultPrevented).toBe(true);
    pointer("pointerup", document.documentElement, 0);
    expect(useDragStore().active).toBe(false);
    expect(touch("contextmenu", card).defaultPrevented).toBe(false);
  });
  it("keeps stopping the moves of a finger whose node the mockup drew away", () => {
    vi.useFakeTimers();
    pages.innerHTML = '<div class="tile"><span class="nm">Lamp</span></div>';
    const card = pages.querySelector<HTMLElement>(".tile")!, name = card.querySelector(".nm")!;
    vDrag.mounted!(card, { value: { kind: "tile", tile: { entity: "light.a", name: "", slot: 0, id: "a" } } } as any, null as any, null as any);
    touch("touchstart", name);
    pointer("pointerdown", name, 0);
    vi.advanceTimersByTime(HOLD_MS);
    expect(useDragStore().active).toBe(true);
    // The card is drawn again: the node the finger landed on leaves the page, and Chrome still sends it every move.
    name.remove();
    expect(touch("touchmove", name).defaultPrevented).toBe(true);
    pointer("pointerup", document.documentElement, 0);
    // Once the finger lifts the node lets go.
    touch("touchend", name);
    expect(touch("touchmove", name).defaultPrevented).toBe(false);
  });
});

// The Home label is carried as everything else is: a copy under the pointer, the page it would land on named as it goes,
// and nothing changed by a drop away from the pages.
describe("the Home label", () => {
  function pointer(type: string, target: Element, x: number, y = 10) {
    const event = new MouseEvent(type, { bubbles: true, cancelable: true, clientX: x, clientY: y, button: 0 });
    Object.defineProperties(event, { pointerId: { value: 3 }, pointerType: { value: "mouse" } });
    target.dispatchEvent(event);
  }
  function row() {
    pages.innerHTML = '<div class="page" data-page-id="one"><span class="home-chip">Home</span></div><div class="page" data-page-id="two"></div>';
    canvas.getBoundingClientRect = () => ({ left: 0, right: 900, top: 0, bottom: 300, width: 900, height: 300 } as DOMRect);
    pages.querySelectorAll<HTMLElement>(".page").forEach((page, at) => {
      page.getBoundingClientRect = () => ({ left: at * 300, right: at * 300 + 280, top: 0, bottom: 400, width: 280, height: 400 } as DOMRect);
    });
    const chip = pages.querySelector<HTMLElement>(".home-chip")!;
    vDrag.mounted!(chip, { value: { kind: "home", id: "one" } } as any, null as any, null as any);
    return chip;
  }
  it("follows the pointer, names the page it would land on and makes that page Home", () => {
    const edit = vi.spyOn(doc, "editDocument").mockReturnValue(true as any), chip = row(), drag = useDragStore();
    pointer("pointerdown", chip, 100);
    pointer("pointermove", chip, 120);
    expect(document.querySelector(".drag-ghost.home-chip")?.textContent).toBe("Home");
    expect(drag.home).toEqual({ from: "one", to: "one" });
    pointer("pointermove", document.documentElement, 400);
    expect(drag.home).toEqual({ from: "one", to: "two" });
    pointer("pointerup", document.documentElement, 400);
    expect([drag.active, drag.home, document.querySelector(".drag-ghost")]).toEqual([false, null, null]);
    const draft = { homePageId: "one" };
    edit.mock.calls[0]![0](draft as any);
    expect(draft.homePageId).toBe("two");
  });
  it("stays where it is when it is let go away from the pages, on the library over them, or the drag is cancelled", () => {
    const edit = vi.spyOn(doc, "editDocument").mockReturnValue(true as any), chip = row();
    for (const [x, y, end] of [[400, 900, "pointerup"], [400, 350, "pointerup"], [400, 10, "pointercancel"]] as const) {
      pointer("pointerdown", chip, 100);
      pointer("pointermove", chip, 120);
      pointer("pointermove", document.documentElement, x, y);
      pointer(end, document.documentElement, x, y);
      expect(useDragStore().home).toBe(null);
    }
    expect(edit).not.toHaveBeenCalled();
  });
});

// A section's band draws no words of its own once the firmware has (SectionBand.vue): its copy under the pointer takes
// them from the page's glass, at the band's own height.
describe("a section carried by its band", () => {
  it("shows the part of the glass its title is on", () => {
    vi.spyOn(doc, "layout", "get").mockReturnValue({ title: "Home", tiles: [], sections: [{ id: "s", title: "Lights", page: 0, row: 0, column: 0, rows: 1, columns: 2 }] } as any);
    pages.innerHTML = '<div class="device"><canvas class="page-glass" width="400" height="200"></canvas><div class="section-head" style="height: calc(var(--glass) * 41px)"></div></div>';
    const band = pages.querySelector<HTMLElement>(".section-head")!, glass = pages.querySelector("canvas")!;
    glass.getBoundingClientRect = () => ({ left: 0, top: 0, right: 200, bottom: 100, width: 200, height: 100 } as DOMRect);
    band.getBoundingClientRect = () => ({ left: 20, top: 30, right: 120, bottom: 50, width: 100, height: 20 } as DOMRect);
    vDrag.mounted!(band, { value: { kind: "section", id: "s" } } as any, null as any, null as any);
    const press = (type: string, target: Element, x: number) => {
      const event = new MouseEvent(type, { bubbles: true, cancelable: true, clientX: x, clientY: 40, button: 0 });
      Object.defineProperties(event, { pointerId: { value: 4 }, pointerType: { value: "mouse" } });
      target.dispatchEvent(event);
    };
    press("pointerdown", band, 40);
    press("pointermove", band, 60);
    const copy = document.querySelector<HTMLElement>(".drag-ghost .section-head")!, picture = copy.querySelector("canvas")!;
    expect([picture.width, picture.height, copy.style.height]).toEqual([200, 40, "100%"]);
    press("pointercancel", document.documentElement, 60);
    expect(document.querySelector(".drag-ghost")).toBeNull();
  });
});
