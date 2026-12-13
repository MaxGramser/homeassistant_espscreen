// The screen's own colours where the editor draws its glass: the mockup's page (.device), its empty cells, the card that
// waits for the firmware, and the strip the library's tiles stand on (LibraryShelf.vue). They are the firmware's roles
// (components/smart_display/theme.h, read at build time into virtual:esp-screens-theme), in the look the screen is set
// to: its Dark mode makes the editor's glass dark too, as the firmware's cards on it are (App.vue follows the screen).
// Set on the page's root as CSS variables, so no stylesheet writes the glass's colours as numbers of its own. Tested by
// tests/glass-colours.spec.ts.
import theme from "virtual:esp-screens-theme";

const hex = (color: number) => `#${color.toString(16).padStart(6, "0")}`;
const ROLES = { "--glass-page": "PAGE", "--glass-page-soft": "PAGE_SOFT", "--glass-card": "CARD", "--glass-line": "LINE", "--glass-tick": "TICK",
  "--glass-ink": "INK", "--glass-ink-soft": "INK_SOFT", "--glass-muted": "MUTED", "--glass-slate": "SLATE", "--glass-chevron": "CHEVRON" } as const;

/** The glass's colours as CSS variables, light or dark: the page behind the cards, its cells and lines, and its words,
 * strong, soft and quiet. Both pages stand beside them too, for a glass of another screen than the one chosen. */
export const glassColours = (dark = false): Record<string, string> => ({
  ...Object.fromEntries(Object.entries(ROLES).map(([name, role]) => [name, hex(theme.roles[role][dark ? "dark" : "light"])])),
  "--glass-page-light": hex(theme.roles.PAGE.light), "--glass-page-dark": hex(theme.roles.PAGE.dark),
});

/** Sets them on an element, the page's root by default, so everything under it and every popup reads them. */
export function applyGlassColours(target: HTMLElement = document.documentElement, dark = false) {
  for (const [name, value] of Object.entries(glassColours(dark))) target.style.setProperty(name, value);
  target.dataset.glass = dark ? "dark" : "light";
}
