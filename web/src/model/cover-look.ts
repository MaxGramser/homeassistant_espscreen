// How a cover is drawn (docs/COVERS.md): the rules of components/smart_display/cover_look.h that the editor needs to say
// what a tile does by itself. The choices themselves are the catalogue's (catalogue/cover.yaml `drawn`). The editor
// draws no cover of its own: a cover's card is the one the firmware draws (TileFace.vue).
import { bits, ofType } from "./catalogue";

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
/** The style a screen starts with (cover_look::usual_style): flat where nothing else can be drawn, a window everywhere
 * else. The almost real one is only ever somebody's choice. */
export const usualLook = (windows: boolean): CoverLook => (windows ? "window" : "flat");
/** The style a tile is drawn in there. */
export const coverLook = (options: Drawn | undefined, windows: boolean): CoverLook =>
  windows && options?.cover_look && options.cover_look !== "auto" ? options.cover_look as CoverLook : usualLook(windows);
/** What a cover's tile and card draw of it (cover_card in tile_controls.h, docs/COVERS.md): "cover" where it has a
 * position or opens and closes, "slats" where it only turns its slats (their window alone: always a blind's, turned the
 * same way, so what it is and the side it closes from change nothing), "" where it has neither (its keys alone). A cover
 * whose features Home Assistant has not reported is taken for one that has them all. */
export function coverDrawn(attributes: Record<string, unknown> | undefined): "cover" | "slats" | "" {
  const flags = attributes?.supported_features;
  if (typeof flags !== "number") return "cover";
  const has = (...names: string[]) => (flags & bits("cover", ...names)) !== 0;
  if (has("SET_POSITION") || (has("OPEN") && has("CLOSE"))) return "cover";
  return has("SET_TILT_POSITION") ? "slats" : "";
}
