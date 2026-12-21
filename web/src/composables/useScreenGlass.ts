// What the firmware preview draws a screen with (components/FirmwarePreview.vue `glass`): its glass on the grid of what is
// shown, its board, density, look and inks, whether it draws pictures, its light or dark look, its theme, the plugins it runs and
// its settings. One answer for everything that draws a screen: the pages and cards of the editor, a layout that is only
// proposed, and the screens of the overview.
import { computed } from "vue";
import { previewShapeOf, type GlassTheme } from "../model/preview";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";
import { drawsPictures, inksOf, useScreenStore } from "../stores/screen";
import type { PageGrid, Screen, ScreenShape } from "../types";

export type Glass = Pick<ScreenShape, "width" | "height" | "columns" | "rows" | "board" | "look"> & {
  dpi: number; pictures: boolean; inks: number; dark: boolean; theme?: GlassTheme | null; pluginsOf: Screen; values: Record<string, unknown> };

/** A screen's glass, its layout on `grid`; null for a board this preview does not know. */
export function glassOf(screen: Screen, grid: PageGrid | null | undefined, shape: Screen["shape"] = screen.shape): Glass | null {
  const live = previewShapeOf({ shape }, grid);
  if (!live?.dpi) return null;
  const values = screen.settings?.values ?? {};
  return { ...live, dpi: live.dpi, pictures: drawsPictures(screen), inks: inksOf(screen), dark: values.dark_mode === true,
    theme: screen.theme ? { ...screen.theme, screen: screen.id } : null, pluginsOf: screen, values };
}

/** The open screen's, the way the draft stands it. */
export function useScreenGlass() {
  const scr = useScreenStore(), doc = useDocumentStore(), canvas = useCanvasStore();
  return computed(() => {
    const glass = scr.currentScreen && glassOf(scr.currentScreen, doc.documentGrid, doc.screenShape);
    // Whether the bar stands under the pages is the draft's to say: what is drawn may have more pages than the screen.
    return glass ? { ...glass, values: { ...glass.values, page_buttons: canvas.pageBarShown } } : null;
  });
}
