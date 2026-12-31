// The icon the Dock shows for a page that has none of its own: what its name says, else a house for the Home page, else
// what takes the most room on it. The app's own rule and its tables (screen_manager/app/page_icon.py, in page-rules.json),
// so the Dock in the editor shows the icon the screen gets. tests/fixtures/page-icon.json holds the cases both answer.
import rules from "./page-rules.json";
import { allTiles } from "./page-tiles";
import type { Page, PageLayout } from "../types";

const { home: HOME, other: OTHER } = rules.pageIcon;
const NAMES = rules.pageIcon.names as unknown as [icon: string, words: string[]][];
const TILES: Record<string, string> = rules.pageIcon.tiles;

/** A text as its words are compared: small letters without accents, one space around each word. */
const plain = (text: string) => ` ${(text.toLowerCase().replace(/ß/g, "ss").replace(/ł/g, "l").normalize("NFKD").replace(/\p{M}/gu, "").match(/[\p{L}\p{N}]+/gu) ?? []).join(" ")} `;

/** The icon a page's name asks for, or null. */
export function iconOfName(name: string): string | null {
  const said = plain(name);
  return NAMES.find(([, words]) => words.some((word) => said.includes(word)))?.[0] ?? null;
}

/** The icon of what takes the most cells of a page, the first of two alike; null where no tile says anything. */
function iconOfTiles(page: Page): string | null {
  const cells = new Map<string, number>();
  for (const { content, placement } of [...allTiles(page)].sort((a, b) => a.placement.row - b.placement.row || a.placement.column - b.placement.column)) {
    const icon = TILES[content.kind === "builtin" ? `screen.${content.name}` : content.kind === "entity" ? content.entityId.split(".")[0]! : ""];
    if (icon) cells.set(icon, (cells.get(icon) ?? 0) + placement.columns * placement.rows);
  }
  return [...cells].reduce<[string, number] | null>((most, kind) => (most && most[1] >= kind[1] ? most : kind), null)?.[0] ?? null;
}

/** The name of the icon the Dock shows for a page without one of its own; `home`: it is the Home page. */
export const automaticPageIcon = (page: Page, home = false): string =>
  (page.topbar.title.source === "text" && iconOfName(page.topbar.title.text)) || (home ? HOME : iconOfTiles(page)) || OTHER;

/** Whether the Dock shows a page: not one it leaves out, nor one a swipe skips. */
export const inDock = (page: Page) => page.navigation.showInDock !== false && !page.navigation.excludeFromPagination;
/** Whether there is a Dock at all: it needs two pages to choose from. */
export const dockStarts = (layout: PageLayout) => layout.pages.filter(inDock).length > 1;

/** What the Dock calls a page (name_of in module_dock.h): its own title, for the Home page without one the screen's, and
 * nothing for another, which goes by its number. */
export const dockName = (layout: PageLayout, page: Page) =>
  page.topbar.title.source === "text" && page.topbar.title.text ? page.topbar.title.text : page.id === layout.homePageId ? layout.title : "";
