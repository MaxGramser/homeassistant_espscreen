// The firmware's sizes in the editor's mockup (app 0.4.32): ui_scale.h's px() and the -/+ pill of a card's controls
// (runtime_tiles panel_metrics, stepper_keys), computed the same way from the board's density and look, so the mockup
// draws them at the size the glass does instead of sizes of its own.
export type Shape = { width?: number; height?: number; dpi?: number; look?: string;
  fonts?: { watch_value?: number; sublabel_big?: number; sublabel?: number; icon_mini?: number; label?: number; headline?: number; watch_icon?: number; setpoint?: number; icon?: number; large_title?: number };
  spacing?: Spacing; section?: { band: number; title_top: number }; label_weight?: number;
  // The bits a pixel of its icon fonts (boards.json icon_bpp, FONT_ICON_BPP): ESPHome builds a glyph's box by them.
  icon_bpp?: number };
// The glass's grid (boards.json "spacing"): its margin, the gaps between columns and between rows, a card's padding, where
// the tile area starts under the top bar (SCROLL_Y), the page bar's height (PAGE_BAR_H), a card's icon circle and its
// corner (TILE_RADIUS).
type Spacing = { margin: number; gap: number; tile_pad: number; gap_y?: number; top?: number; page_bar?: number; circle?: number; radius?: number };

/** The weight of a tile's name (boards.json label_weight, the look's TILE_NAME_FONT_FILE): bold, medium on the compact
 * look; for a shape stored without it, the look's. */
export function labelWeight(shape: Shape) {
  return shape.label_weight ?? (shape.look === "compact" ? 500 : 700);
}
/** ui::configure and ui::px: a size of the reference look (170 dpi standard, 143 dpi compact) in this board's pixels. */
export function uiScale(shape: Shape) {
  const compact = shape.look === "compact", reference = compact ? 143 : 170;
  const dpi = Math.round(shape.dpi || reference);
  const scalePct = Math.floor((dpi * 100 + Math.floor(reference / 2)) / reference);
  const px = (n: number) => (scalePct === 100 ? n : n >= 0 ? Math.floor((n * scalePct + 50) / 100) : -Math.floor((-n * scalePct + 50) / 100));
  return { compact, large: !compact, px };
}

/** The pill of a wide card's -/+ in glass pixels: its height (panel_metrics key_h + 2), the inset of its keys and their
 * diameter (stepper_keys), and the faces its number is drawn in (watch_value first, then sublabel_big, then sublabel). */
export function pillMetrics(shape: Shape) {
  const { large, px } = uiScale(shape);
  const height = px(large ? 46 : 34) + 2, inset = Math.max(2, px(large ? 4 : 3)), key = Math.max(1, height - 2 * inset);
  const fonts = shape.fonts || {};
  return { height, inset, key, faces: [fonts.watch_value, fonts.sublabel_big, fonts.sublabel].filter((size): size is number => Boolean(size)) };
}

const spacingOf = (shape: Shape) => shape.spacing ?? (uiScale(shape).compact ? { margin: 9, gap: 6, tile_pad: 8 } : { margin: 16, gap: 12, tile_pad: 12 });

/** The glass's grid with its heights (app 0.4.74): a shape from boards.json has them all; one stored before (a preview
 * screen kept in the browser) gets the look's own, scaled to its density as the board files scale them. */
export function frameOf(shape: Shape): Required<Spacing> {
  const s = spacingOf(shape), { compact, px } = uiScale(shape), dpi = shape.dpi || (compact ? 143 : 170);
  return { ...s, gap_y: s.gap_y ?? Math.min(px(compact ? 6 : 12), compact ? 4 : 12), top: s.top ?? px(compact ? 37 : 56),
    page_bar: s.page_bar ?? Math.min(px(compact ? 36 : 60), Math.round((dpi * 7) / 25.4)), circle: s.circle ?? px(compact ? 36 : 54),
    radius: s.radius ?? px(compact ? 18 : 22) };
}

/** A card's height in glass pixels, its padding and border included: `rows` of the page's `down` rows from row `start`,
 * as LVGL's grid shares the tile area between its rows (one fr each, as cardContent shares the columns), with the gaps
 * between them. The area runs from under the top bar to the page bar where the layout has one (more than one page,
 * page_protocol.h footer), else to the margin (runtime_tiles place_page). */
export function cardHeight(shape: Shape, down: number, rows: number, start = 0, paged = false) {
  const s = frameOf(shape), n = Math.max(1, down);
  let free = Math.max(0, (shape.height ?? 240) - s.top - (paged ? s.page_bar : s.margin) - (n - 1) * s.gap_y), height = 0;
  for (let i = 0, left = n; i < n; ++i, --left) {
    const track = Math.floor((free + Math.floor(left / 2)) / left);
    free -= track;
    if (i >= start && i < start + rows) height += track;
  }
  return height + (rows - 1) * s.gap_y;
}

/** A font's line in glass pixels: Roboto's ascender and descender at that size, as LVGL measures it. */
export const lineOf = (size: number) => Math.round(size * 1.172);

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
/** Whether the energy card's diagram fits `columns` x `rows` of the glass's `across` x `down` cells, with a page bar
 * under them (the lowest the card can be), as energy_card::offered measures it with ui::mm. */
export function energyFits(shape: Shape, across: number, down: number, columns: number, rows: number) {
  const { compact } = uiScale(shape), dpi = Math.round(shape.dpi || (compact ? 143 : 170)), pad = frameOf(shape).tile_pad;
  const mm = (n: number) => Math.floor((dpi * n + 12) / 25);
  const width = cardContent(shape, across, columns), height = cardHeight(shape, down, rows, 0, true) - 2 * (pad + 1);
  return width >= mm(ENERGY_MIN_MM.width) && height >= mm(compact ? ENERGY_MIN_MM.compact : ENERGY_MIN_MM.standard);
}
