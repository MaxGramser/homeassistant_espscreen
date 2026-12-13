// A card's own parts on the glass (app 0.4.90): its corner, padding and the faces of its name, its line and its icon
// (packages/looks, boards.json), where runtime_tiles puts its head (head_row: the circle at the left, the name and the
// line beside it), which icon face its circle takes (center_icon), which face its name (name_font), and the control a
// card of one row draws at its right (layout_panel, panel_metrics). In glass pixels: the mockup multiplies them by the
// glass's scale (stores/canvas.ts --glass), so a card is drawn as the glass draws it on every board, not at sizes of
// the editor's own. tests/test_editor_parity.py holds these to the firmware.
//
// An icon in its circle (docs/ICONS.md, "An icon in its circle") is sized and placed by the box ESPHome built around
// its glyph, as center_icon measures it on the glass: icon-glyphs.json holds that box for every glyph of the fixed set
// at every board's icon face and keys' face and bits a pixel, asked of ESPHome itself (screen_manager/app/glyph_boxes.py,
// written by tools/generate_icons.py), and the add-on sends the same for a screen's own icons (knowGlyphs).
// icon-ink.json holds each glyph's outline, which is how the browser draws it; it gives the estimate for a face the
// boxes do not hold. tests/test_icon_glyphs.py holds the face and the place of every glyph on every board to ESPHome's
// glyphs and center_icon's rule.
import glyphs from "./icon-glyphs.json";
import ink from "./icon-ink.json";
import { frameOf, labelWeight, uiScale, type Shape } from "./ui-scale";

/** The look's faces and a card's frame on this glass: the board's own sizes, or for a shape stored without them (a
 * preview screen of an older app) the look's, scaled to its density. */
export function cardLook(shape: Shape) {
  const { large, px } = uiScale(shape), fonts = shape.fonts || {}, frame = frameOf(shape);
  const face = (name: keyof NonNullable<Shape["fonts"]>, standard: number, compact: number) => fonts[name] ?? Math.max(8, px(large ? standard : compact));
  return { large, radius: frame.radius, pad: frame.tile_pad, circle: frame.circle, labelWeight: labelWeight(shape),
    label: face("label", 18, 11), sublabel: face("sublabel", 16, 11), sublabelBig: face("sublabel_big", 21, 14), headline: face("headline", 27, 18),
    watch: face("watch_value", 38, 22), setpoint: face("setpoint", 64, 40), largeTitle: fonts.large_title ?? 0, icon: face("icon", 42, 28), iconMini: face("icon_mini", 26, 18),
    // The bits a pixel of its icon fonts (boards.json icon_bpp, FONT_ICON_BPP), which ESPHome builds a glyph's box by;
    // a shape stored without it has none, and its icons take the estimate (inkBox).
    iconBpp: shape.icon_bpp };
}
export type CardLook = ReturnType<typeof cardLook>;

// The boxes ESPHome built: per face ("<size>/<bits a pixel>") and glyph its width and height (glyph_boxes.py's form:
// two characters a glyph in the order of `codes`, each 48 more than its number).
export type GlyphTable = { esphome?: string; codes: string[]; faces: Record<string, string> };
const built = new Map<string, Map<string, { w: number; h: number }>>();
/** Boxes of a screen's own icons from the add-on (stores/screenIcons.ts), beside the fixed set's. */
export function knowGlyphs(table: GlyphTable) {
  for (const [face, text] of Object.entries(table.faces)) {
    const known = built.get(face) ?? new Map<string, { w: number; h: number }>();
    built.set(face, known);
    table.codes.forEach((code, i) => known.set(code.toUpperCase(), { w: text.charCodeAt(2 * i) - 48, h: text.charCodeAt(2 * i + 1) - 48 }));
  }
}
knowGlyphs(glyphs);

// The outlines of icons a screen took on top of the fixed set (stores/screenIcons.ts), which icon-ink.json does not hold.
const ownInk: Record<string, number[]> = {};
export function knowInk(code: string, bounds: number[]) { ownInk[code.toUpperCase()] = bounds; }
const outline = (code: string) => {
  const bounds = ownInk[code] || (ink as Record<string, number[] | number>)[code];
  return Array.isArray(bounds) ? bounds : null;
};

/** A glyph's ink at `size` pixels in a font of `bpp` bits a pixel: the box ESPHome built, where the tables hold it.
 * Elsewhere (a shape stored without its fonts or bits, an own icon the add-on has no boxes of) an estimate,
 * the box around the glyph's outline at that size, which FreeType's hinting, a font of 1 or 2 bits and ESPHome's crop
 * of the pixels it set can make a pixel or two larger or smaller than the glass has it (`built` false). */
export function inkBox(code: string, size: number, bpp?: number) {
  const key = code.toUpperCase(), box = bpp ? built.get(`${size}/${bpp}`)?.get(key) : undefined;
  if (box) return { ...box, built: true };
  const bounds = outline(key);
  if (!bounds) return null;
  const [x0, y0, x1, y1] = bounds, k = size / ink.upm;
  return { w: Math.ceil(x1 * k) - Math.floor(x0 * k), h: Math.ceil(y1 * k) - Math.floor(y0 * k), built: false };
}

const PLAY = "F040A";  // tile_controls::glyph::PLAY
const half = (n: number) => Math.trunc(n / 2);
/** An icon in a circle of `side` as center_icon puts it, starting from `face`: the face it takes, the card's icon font or
 * the keys' smaller one where the corners of its ink would reach past 78 % of the circle (a bulb steps down on an
 * E1001, a thermometer not), and how far the browser's glyph moves from the middle of the circle (`dx`, `dy`, glass
 * pixels) to stand where the glass draws it. center_icon moves the label LVGL centres in the circle by the middle of the
 * glyph's ink, so the ink's left edge stands at half the circle less half the box, whatever the glyph's offsets (a play
 * triangle a sixth of its width to the right): `ink`, in the circle's pixels. The browser centres the glyph's em box,
 * and the ink of its outline stands off that by the glyph's own design. A glyph without ink (words, an empty label)
 * keeps the plain middle. */
export function circleIcon(look: CardLook, code: string, side: number, face = look.icon) {
  const key = code.toUpperCase();
  let box = inkBox(key, face, look.iconBpp);
  if (!box?.w || !box.h) return { icon: face, dx: 0, dy: 0, ink: null };
  const limit = Math.floor((side * 78) / 100);
  if (side > 0 && face !== look.iconMini && box.w * box.w + box.h * box.h > limit * limit) {
    const small = inkBox(key, look.iconMini, look.iconBpp);
    if (small?.w && small.h) { face = look.iconMini; box = small; }
  }
  const placed = { x: half(side) - half(box.w) + (key === PLAY ? Math.trunc((box.w + 3) / 6) : 0), y: half(side) - half(box.h), w: box.w, h: box.h, built: box.built };
  const bounds = outline(key);
  if (!bounds) return { icon: face, dx: 0, dy: 0, ink: placed };
  // The browser's em box, centred in the circle with a line height of one em: its baseline the font's ascent down.
  const [x0, y0, x1, y1] = bounds, k = face / ink.upm;
  const inkX = (side - face) / 2 + ((x0 + x1) / 2) * k, inkY = (side - face) / 2 + (ink.ascent - (y0 + y1) / 2) * k;
  return { icon: face, dx: placed.x + box.w / 2 - inkX, dy: placed.y + box.h / 2 - inkY, ink: placed };
}
