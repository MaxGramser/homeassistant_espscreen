// How a cover is drawn (docs/COVERS.md): the rules of components/smart_display/cover_look.h that the editor needs to say
// what a tile does by itself. The choices themselves are the catalogue's (catalogue/cover.yaml `drawn`). The editor
// draws no cover of its own beyond a plain bar: a cover's card is the one the firmware draws (TileCover.vue).
import { ofType } from "./catalogue";
import { largeGlass } from "./ui-scale";

export const COVER_OPTIONS = ["cover_kind", "closes", "cover_look", "fabric"] as const;
export const COVER = ofType("cover")!.drawn!;
export type CoverLook = "flat" | "window" | "real";

type Drawn = { cover_kind?: string; closes?: string; cover_look?: string };
/** What hangs there: the tile's choice, else Home Assistant's device class, else a plain panel. */
export function coverKind(options: Drawn | undefined, deviceClass?: unknown) {
  const own = options?.cover_kind;
  if (own && own !== "auto" && own in COVER.sides) return own;
  return typeof deviceClass === "string" && deviceClass in COVER.sides ? deviceClass : "panel";
}
/** The edges a kind can close from, the one it does by itself first. */
export const coverSides = (kind: string) => COVER.sides[kind] ?? COVER.sides.panel;
/** The edge it closes from: the tile's choice where its kind has that edge. */
export function coverCloses(options: Drawn | undefined, deviceClass?: unknown) {
  const sides = coverSides(coverKind(options, deviceClass));
  return options?.closes && sides.includes(options.closes) ? options.closes : sides[0];
}
/** The style a glass starts with (cover_look::usual_style): flat where nothing else can be drawn, a window, and the real
 * one on a glass of 8 inches and more. */
export const usualLook = (windows: boolean, shape: { width: number; height: number; dpi?: number }): CoverLook =>
  !windows ? "flat" : largeGlass(shape) ? "real" : "window";
/** The style a tile is drawn in there. */
export const coverLook = (options: Drawn | undefined, windows: boolean, shape: { width: number; height: number; dpi?: number }): CoverLook =>
  windows && options?.cover_look && options.cover_look !== "auto" ? options.cover_look as CoverLook : usualLook(windows, shape);
