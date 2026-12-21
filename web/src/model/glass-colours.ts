// The screen's own colours where the editor draws its glass: the mockup's page (.device), its empty cells, the card that
// waits for the firmware, and the strip the library's tiles stand on (LibraryShelf.vue). They are the firmware's roles
// (components/smart_display/theme.h, read at build time into virtual:esp-screens-theme), in the look the screen is set
// to: its Dark mode makes the editor's glass dark too, as the firmware's cards on it are (App.vue follows the screen).
// A glass of e-paper has its own tones for the same roles (docs/PAPER.md): the page a light grey of the panel, words of ink.
// Set on the page's root as CSS variables, so no stylesheet writes the glass's colours as numbers of its own. Tested by
// tests/glass-colours.spec.ts.
import theme from "virtual:esp-screens-theme";
import type { ScreenTheme } from "./preview";

const hex = (color: number) => `#${color.toString(16).padStart(6, "0")}`;
const ROLES = { "--glass-page": "PAGE", "--glass-page-soft": "PAGE_SOFT", "--glass-card": "CARD", "--glass-line": "LINE", "--glass-tick": "TICK",
  "--glass-ink": "INK", "--glass-ink-soft": "INK_SOFT", "--glass-muted": "MUTED" } as const;

type Worn = Pick<ScreenTheme, "colors"> | null | undefined;
/** The firmware's roles on a glass: as its theme has them (docs/THEMES.md), or in the tones of ink, which no theme changes. */
export function rolesOf(inks = 0, worn?: Worn): typeof theme.roles {
  if (inks === 2 || inks === 4) return theme.paper[inks];
  if (!worn) return theme.roles;
  return { ...theme.roles, ...Object.fromEntries(Object.entries(worn.colors).map(([role, [light, dark]]) => [role, { light, dark }])) };
}

/** The glass's colours as CSS variables, light or dark, by the inks it prints with (0 for a glass that is lit) and in the
 * theme the screen is built with: the page behind the cards, its cells and lines, and its words, strong, soft and quiet. */
export function glassColours(dark = false, inks = 0, worn?: Worn): Record<string, string> {
  const roles = rolesOf(inks, worn);
  return Object.fromEntries(Object.entries(ROLES).map(([name, role]) => [name, hex(roles[role]![dark ? "dark" : "light"])]));
}

/** Sets them on an element, the page's root by default, so everything under it and every popup reads them. */
export function applyGlassColours(target: HTMLElement = document.documentElement, dark = false, inks = 0, worn?: Worn) {
  for (const [name, value] of Object.entries(glassColours(dark, inks, worn))) target.style.setProperty(name, value);
  target.dataset.glass = dark ? "dark" : "light";
}
