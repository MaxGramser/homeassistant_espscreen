import { describe, expect, it } from "vitest";
import { emptyLayout } from "../src/model/pages";
import { customPreview, previewGrids, previewProfiles, previewShapeOf, usablePreview } from "../src/model/preview";
import type { BoardChoice } from "../src/types";

describe("previewShapeOf", () => {
  const shape = { width: 480, height: 480, columns: 2, rows: 3, dpi: 170, look: "standard" };
  it("takes a screen's canvas and density on the grid of its layout", () => {
    expect(previewShapeOf({ shape }, { columns: 3, rows: 3 })).toEqual({ ...shape, columns: 3, rows: 3 });
    expect(previewShapeOf({ shape })).toEqual(shape);
  });
  it("keeps a board's round form and spacing when creating a preview screen", () => {
    const spacing = { margin: 35, gap: 11, tile_pad: 15, top: 134, bottom: 134 };
    const board: BoardChoice = { order: 0, name: "Round", model: "Round", status: "experimental", inch: 1.75, touch: "touch",
      calibrate: false, choices: {}, width: 466, height: 466, camera: false, dimmable: true, can_standby: true,
      form: "round", square: true, dpi: 266, look: "compact", spacing,
      orientations: { landscape: { width: 466, height: 466, columns: 2, rows: 2, rotation: 0, min: [1, 1], max: [2, 2] } } };
    const profile = previewProfiles({ round: board })[0]!;
    expect(profile.shape).toMatchObject({ width: 466, height: 466, form: "round", spacing });
    expect(previewShapeOf({ shape: profile.shape })).toMatchObject({ form: "round" });
  });
  it("draws a density the preview has no letters for at the nearest it has, in the same look", () => {
    // An Echo Show 5 with TECHO5: "960x480 4x2 standard" says no density, so the app fills in the CYD's 143, which is
    // there in the compact look only.
    const echo = { width: 960, height: 480, columns: 4, rows: 2, look: "standard" };
    expect(previewShapeOf({ shape: { ...echo, dpi: 143 } })).toMatchObject({ ...echo, dpi: 144 });
    expect(previewShapeOf({ shape: { ...echo, dpi: 195 } })).toMatchObject({ ...echo, dpi: 189 });
  });
  it("has nothing for a screen without a density, or of a look it does not know", () => {
    expect(previewShapeOf({ shape: { ...shape, look: "unheard" } })).toBeNull();
    expect(previewShapeOf({ shape: { ...shape, dpi: undefined } })).toBeNull();
    expect(previewShapeOf({ shape: null })).toBeNull();
  });
});

describe("a preview screen kept in this browser", () => {
  const way = { width: 480, height: 480, columns: 2, rows: 3, rotation: 0, min: [1, 1] as [number, number], max: [3, 5] as [number, number] };
  const stored = (more: object = {}) => ({ id: "virtual.hall-1", name: "Hall", virtual: true, shape: customPreview.shape,
    layout: { title: "Hall", tiles: [] }, page_document: { format: "pages-v2", layout: emptyLayout("Hall"), sourceGrid: { columns: 2, rows: 3 } }, ...more });
  it("takes the grids of its board, the way it was made, and none without its board's catalogue", () => {
    const shape = { ...customPreview.shape, catalog: { orientations: { landscape: way, portrait: { ...way, columns: 3, rows: 2 } } } as any };
    expect(previewGrids(shape, "portrait")).toEqual({ upright: true, landscape: { columns: 2, rows: 3, min: [1, 1], max: [3, 5] },
      portrait: { columns: 3, rows: 2, min: [1, 1], max: [3, 5] } });
    expect(previewGrids(shape, "landscape")?.upright).toBe(false);
    expect(previewGrids(customPreview.shape, "landscape")).toBeNull();
  });
  it("reads one that still reads, and leaves out one that does not, without throwing", () => {
    expect(usablePreview(stored())).toBe(true);
    expect(usablePreview(stored({ id: "hall" }))).toBe(false);
    expect(usablePreview(stored({ shape: { ...customPreview.shape, dpi: 999 } }))).toBe(false);
    expect(usablePreview(stored({ layout: {} }))).toBe(false);
    const broken = stored();
    broken.page_document.layout.homePageId = "missing";
    expect(usablePreview(broken)).toBe(false);
    expect(usablePreview(null)).toBe(false);
  });
});
