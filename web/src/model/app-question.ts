// What the app is asked to draw a layout with, beside the layout (POST api/firmware-preview/draw, docs/EMULATOR_ARCHITECTURE.md
// "Who draws"): the shape the app makes a screen's messages for, the glass the firmware draws on, and what a screen of it
// knows of itself. One place, so a page drawn now (components/AppPreview.vue) and a library drawn ahead
// (composables/useLibraryAhead.ts) are asked the same and come out the same.
import type { Glass } from "../composables/useScreenGlass";
import { PREVIEW_NUMBER } from "../stores/plugin-code";
import { settingsOf } from "../wasm/session";
import { profileOf } from "./preview";

/** `plugins`: the plugins of the screen whose own code draws their tiles; `name`: the screen's title. */
export function questionOf(glass: Glass, { plugins, language, name }: { plugins: string[]; language: string; name: string }) {
  const { width, height, columns, rows, dpi, inks, pictures, dark, board, theme } = glass;
  return {
    shape: { width, height, columns, rows, ...(board ? { board } : {}) },
    glass: { width, height, columns, rows, dpi, inks, pictures, dark, profile: profileOf(glass)?.key },
    language, settings: { name, values: settingsOf(glass.values) }, offset: -new Date().getTimezoneOffset() * 60,
    ...(theme ? { theme: { screen: theme.screen, key: theme.key } } : {}),
    ...(plugins.length ? { plugins: { screen: glass.pluginsOf.id, abi: PREVIEW_NUMBER, ids: plugins } } : {}),
  };
}
