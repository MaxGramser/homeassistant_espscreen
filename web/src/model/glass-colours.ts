// The screen's own colours where the editor draws its glass: the mockup's page (.device), its empty cells, the card that
// waits for the firmware, and the strip the library's tiles stand on (LibraryShelf.vue). They are the firmware's roles
// (components/smart_display/theme.h, read at build time into virtual:esp-screens-theme), in the look the screen is set
// to: its Dark mode makes the editor's glass dark too, as the firmware's cards on it are (App.vue follows the screen).
// A glass of e-paper has its own tones for the same roles (docs/PAPER.md): the page a light grey of the panel, words of ink.
// Set on the page's root as CSS variables, so no stylesheet writes the glass's colours as numbers of its own. Tested by
// tests/glass-colours.spec.ts.
import theme from "virtual:esp-screens-theme";

const hex = (color: number) => `#${color.toString(16).padStart(6, "0")}`;
const ROLES = { "--glass-page": "PAGE", "--glass-page-soft": "PAGE_SOFT", "--glass-card": "CARD", "--glass-line": "LINE", "--glass-tick": "TICK",
  "--glass-ink": "INK", "--glass-ink-soft": "INK_SOFT", "--glass-muted": "MUTED" } as const;

// `amount` of 255 from the first and the rest from the second, as theme::mix has it.
const mixed = (first: number, second: number, amount: number) =>
  [16, 8, 0].reduce((sum, at) => sum | (Math.round((((first >> at) & 255) * amount + ((second >> at) & 255) * (255 - amount)) / 255) << at), 0);

// The Dock's panel and the page on it, dock::tones() in module_dock.h: a little off a tile's own colour.
function dockColours(role: (name: string) => number, dark: boolean, paper: boolean) {
  if (paper) return [role("CARD"), role("PAGE")];
  if (!dark) return [mixed(role("CARD"), role("PAGE"), 115), role("CARD")];
  return [mixed(role("TRACK"), role("CARD"), 150), mixed(role("INK"), role("TRACK"), 28)];
}

/** The glass's colours as CSS variables, light or dark, and by the inks it prints with (0 for a glass that is lit): the
 * page behind the cards, its cells and lines, and its words, strong, soft and quiet. */
export function glassColours(dark = false, inks = 0): Record<string, string> {
  const paper = inks === 2 || inks === 4;
  const roles = paper ? theme.paper[inks] : theme.roles;
  const of = (role: string) => roles[role]![dark ? "dark" : "light"];
  const [dock, onDock] = dockColours(of, dark, paper);
  return { ...Object.fromEntries(Object.entries(ROLES).map(([name, role]) => [name, hex(of(role))])), "--glass-dock": hex(dock!), "--glass-dock-on": hex(onDock!) };
}

/** Sets them on an element, the page's root by default, so everything under it and every popup reads them. */
export function applyGlassColours(target: HTMLElement = document.documentElement, dark = false, inks = 0) {
  for (const [name, value] of Object.entries(glassColours(dark, inks))) target.style.setProperty(name, value);
  target.dataset.glass = dark ? "dark" : "light";
}
