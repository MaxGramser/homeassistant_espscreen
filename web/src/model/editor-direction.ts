// The editor follows the locale, not the orientation of the physical screen.
export type EditorDirection = "ltr" | "rtl";
export type EditorPane = "sidebar" | "drawer";

export function editorDirection(locale: string): EditorDirection {
  return locale.toLowerCase().split("-")[0] === "he" ? "rtl" : "ltr";
}

function fromLeft(pane: EditorPane, dir: EditorDirection): boolean {
  return (pane === "sidebar") === (dir === "ltr");
}

export function paneWidth(pane: EditorPane, dir: EditorDirection,
  bounds: { left: number; right: number }, clientX: number): number {
  return fromLeft(pane, dir) ? clientX - bounds.left : bounds.right - clientX;
}

export function paneWidthDelta(pane: EditorPane, dir: EditorDirection,
  key: "ArrowLeft" | "ArrowRight", step: number): number {
  return (key === "ArrowRight" ? step : -step) * (fromLeft(pane, dir) ? 1 : -1);
}

// Hebrew/Latin text has its own base direction, independent of the editor's locale and the physical grid.
// A leading number or punctuation does not choose the direction. Other scripts keep the existing LTR behavior.
export function labelDirection(text: string): EditorDirection {
  const strong = text.match(/[\p{L}\u200e\u200f]/u)?.[0];
  return strong && /[\p{Script=Hebrew}\u200f]/u.test(strong) ? "rtl" : "ltr";
}
