// A cover's slats beside its controls (docs/COVERS.md): the `_tilt` sets of the catalogue, which hold the primary choice
// and the slats in one key, taken apart and put together, and what a cover's slats can do.
import { bits } from "./catalogue";

export const hasCoverTilt = (kind: string | null | undefined) => ["tilt", "buttons_tilt", "position_tilt"].includes(kind || "");
export const coverPrimary = (kind: string | null | undefined) => (kind === "tilt" ? "none" : (kind || "none").replace(/_tilt$/, ""));
export const withCoverTilt = (primary: string, tilt: boolean) => (tilt ? (primary === "none" ? "tilt" : `${primary}_tilt`) : primary);
export function coverTiltKind(state: string, attributes: Record<string, any>): "" | "position" | "buttons" {
  if (["unavailable", ""].includes(state)) return "";
  const flags = Number(attributes.supported_features || 0);
  return flags & bits("cover", "SET_TILT_POSITION") ? "position" : flags & bits("cover", "OPEN_TILT", "CLOSE_TILT", "STOP_TILT") ? "buttons" : "";
}
