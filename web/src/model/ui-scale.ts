// The firmware's sizes the editor works out itself (app 0.4.32): ui_scale.h's px() and the room LVGL's grid gives a card,
// from the board's density, look and grid, for the page it lays out and the library's samples. What is inside a card is the
// firmware's own drawing.
import type { Foot } from "./pages";

export type Shape = { width?: number; height?: number; dpi?: number; look?: string; spacing?: Spacing;
  fonts?: { label?: number; sublabel?: number; icon_mini?: number } };
// The glass's grid (boards.json "spacing"): its margin, the gaps between columns and between rows, a card's padding, where
// the tile area starts under the top bar (SCROLL_Y), the page bar's height (PAGE_BAR_H) and a card's corner
// (TILE_RADIUS).
type Spacing = { margin: number; gap: number; tile_pad: number; gap_y?: number; top?: number; page_bar?: number; radius?: number; dock?: number[] };

/** ui::configure and ui::px: a size of the reference look (170 dpi standard, 143 dpi compact) in this board's pixels. */
export function uiScale(shape: Shape) {
  const compact = shape.look === "compact", reference = compact ? 143 : 170;
  const dpi = Math.round(shape.dpi || reference);
  const scalePct = Math.floor((dpi * 100 + Math.floor(reference / 2)) / reference);
  const px = (n: number) => (scalePct === 100 ? n : n >= 0 ? Math.floor((n * scalePct + 50) / 100) : -Math.floor((-n * scalePct + 50) / 100));
  return { compact, px };
}

const spacingOf = (shape: Shape) => shape.spacing ?? (uiScale(shape).compact ? { margin: 9, gap: 6, tile_pad: 8 } : { margin: 16, gap: 12, tile_pad: 12 });

/** The glass's grid with its heights (app 0.4.74): a shape from boards.json has them all; one stored before (a preview
 * screen kept in the browser) gets the look's own, scaled to its density as the board files scale them. */
export function frameOf(shape: Shape): Required<Omit<Spacing, "dock">> & Pick<Spacing, "dock"> {
  const s = spacingOf(shape), { compact, px } = uiScale(shape), dpi = shape.dpi || (compact ? 143 : 170);
  return { ...s, gap_y: s.gap_y ?? Math.min(px(compact ? 6 : 12), compact ? 4 : 12), top: s.top ?? px(compact ? 37 : 56),
    page_bar: s.page_bar ?? Math.min(px(compact ? 36 : 60), Math.round((dpi * 7) / 25.4)),
    radius: s.radius ?? px(compact ? 18 : 22) };
}

/** The height of what stands under the tiles: the page bar, the Dock (boards.json has its band for the glass lying down and
 * standing up), or the margin alone. */
export function footHeight(shape: Shape, foot: Foot) {
  const s = frameOf(shape);
  return !foot ? s.margin : foot === "dock" && s.dock ? s.dock[(shape.height ?? 0) > (shape.width ?? 0) ? 1 : 0]! : s.page_bar;
}

/** A card's height in glass pixels, its padding and border included: `rows` of the page's `down` rows from row `start`,
 * as LVGL's grid shares the tile area between its rows (one fr each, as cardContent shares the columns), with the gaps
 * between them. The area runs from under the top bar to what stands at the foot (`foot`, pages.ts navigationFoot). */
export function cardHeight(shape: Shape, down: number, rows: number, start = 0, foot: Foot = null) {
  const s = frameOf(shape), n = Math.max(1, down);
  let free = Math.max(0, (shape.height ?? 240) - s.top - footHeight(shape, foot) - (n - 1) * s.gap_y), height = 0;
  for (let i = 0, left = n; i < n; ++i, --left) {
    const track = Math.floor((free + Math.floor(left / 2)) / left);
    free -= track;
    if (i >= start && i < start + rows) height += track;
  }
  return height + (rows - 1) * s.gap_y;
}

/** A card's content width in glass pixels: `columns` of the page's `across` cells from column `start`, as LVGL's grid
 * shares the page between its columns (lv_grid.c, one fr each: every column the nearest whole share of what is left, so
 * the last one ends on the margin), with the gaps between them, less the card's padding and its border. */
export function cardContent(shape: Shape, across: number, columns: number, start = 0) {
  const s = spacingOf(shape), n = Math.max(1, across);
  let free = Math.max(0, (shape.width ?? 320) - 2 * s.margin - (n - 1) * s.gap), width = 0;
  for (let i = 0, left = n; i < n; ++i, --left) {
    const track = Math.floor((free + Math.floor(left / 2)) / left);
    free -= track;
    if (i >= start && i < start + columns) width += track;
  }
  return width + (columns - 1) * s.gap - 2 * s.tile_pad - 2;
}

/** The least room the energy card's diagram takes, in millimetres of the card's content (energy_card.h MIN_WIDTH_MM and
 * MIN_HEIGHT_MM, firmware 0.47.0): a card lower than that on its look shows the house's use alone, so the editor does
 * not offer it. tests/test_energy_card.cpp proves the firmware draws the diagram from there up on every board. */
export const ENERGY_MIN_MM = { width: 30, compact: 25, standard: 32 };
/** Whether the energy card's diagram fits `columns` x `rows` of the glass's `across` x `down` cells, with what
 * stands under them (the page bar, the lowest the card is without the Dock), as energy_card::offered measures it with ui::mm. */
export function energyFits(shape: Shape, across: number, down: number, columns: number, rows: number, foot: Foot = "bar") {
  const { compact } = uiScale(shape), dpi = Math.round(shape.dpi || (compact ? 143 : 170)), pad = frameOf(shape).tile_pad;
  const mm = (n: number) => Math.floor((dpi * n + 12) / 25);
  const width = cardContent(shape, across, columns), height = cardHeight(shape, down, rows, 0, foot) - 2 * (pad + 1);
  return width >= mm(ENERGY_MIN_MM.width) && height >= mm(compact ? ENERGY_MIN_MM.compact : ENERGY_MIN_MM.standard);
}
