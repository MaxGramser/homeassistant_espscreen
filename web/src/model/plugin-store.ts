// What the plugin store says about a plugin beside its own words (docs/PLUGINS.md, "Finding a plugin"): why it suits
// this home, how much room a screen has for it, and what it may do, in words a person uses.
import { flashShare, headroomKb, type Plugin } from "./plugins";
import type { Screen } from "../types";

// A picture of the store (plugins/shots.py): the cover without words, and up to six screens that run the plugin.
export type PluginPicture = { url: string; width: number; height: number };
export const SHOT_KINDS = ["tiles", "page", "card", "saver", "column", "bar", "settings"] as const;
export type PluginShot = PluginPicture & { kind: (typeof SHOT_KINDS)[number]; theme: "light" | "dark" };

// Why a plugin suits this home (plugins/at_home.py), the strongest first.
export const SUITS = ["integration", "device", "entity", "country", "domain"] as const;
export type Suits = { kind: (typeof SUITS)[number]; name: string };
/** Plugins with a reason, the strongest reason first, then the most used. */
export function suited(list: Plugin[], why: Record<string, Suits>) {
  const strength = (plugin: Plugin) => SUITS.indexOf(why[plugin.id].kind);
  return list.filter((plugin) => why[plugin.id]).sort((a, b) => strength(a) - strength(b) || (b.homes || 0) - (a.homes || 0) || (b.likes || 0) - (a.likes || 0));
}
/** The most used ones, and the ones released last: only those that say so themselves. */
export const mostUsed = (list: Plugin[], most: number) => list.filter((p) => p.homes).sort((a, b) => b.homes! - a.homes! || (b.likes || 0) - (a.likes || 0)).slice(0, most);
export const newest = (list: Plugin[], most: number) => list.filter((p) => p.date).sort((a, b) => b.date!.localeCompare(a.date!)).slice(0, most);

// An icon per topic, as codepoints of Material Design Icons (the editor's second icon font has them all).
export const TOPIC_ICONS: Record<string, string> = {
  time: "F0954", weather: "F0595", calendar: "F00ED", home: "F02DC", energy: "F0241", travel: "F00E7", money: "F01C1",
  sports: "F04B8", news: "F0395", media: "F075A", photos: "F02E9", fun: "F0297", voice: "F036C", tech: "F061A",
};

// ---- Room, in a word ----
// A 4 MB board has a slot that fills up, in kilobytes. A larger one has room for any plugin; there it is the number that
// counts, as every plugin takes working memory: from this many on the app says to go one at a time.
export const MANY_PLUGINS = 4;
const TIGHT_KB = 25;
export type Room = { kind: "plenty" | "left" | "tight" | "many"; kb: number; n: number };
/** What a screen has left with `count` plugins on it, or after adding `plugin` (of `kb` kilobytes) to it. */
export function roomOn(screen: Screen, count: number, plugin?: Plugin, kb = plugin?.flash_kb ?? 0): Room {
  const small = flashShare(plugin ?? ({ flash_kb: 0 } as Plugin), screen);
  const left = small ? Math.max(0, headroomKb(screen) - kb) : 0, n = count + (plugin ? 1 : 0);
  const kind = small ? (left < TIGHT_KB ? "tight" : "left") : n >= MANY_PLUGINS ? "many" : "plenty";
  return { kind, kb: left, n };
}

// ---- What it may do ----
// The manifest names actions (light.toggle) and commands (call_service:calendar.get_events, history/...). A person reads
// what kind of thing it can operate; what only asks for data is said as that.
const ASKS = /^(get|query|browse)/;
export function rights(plugin: Pick<Plugin, "permissions">): { operates: string[]; asks: boolean } {
  const operates = new Set<string>();
  let asks = false;
  for (const kind of plugin.permissions.home_assistant) {
    const called = /^(?:call_service:)?([a-z0-9_]+)\.([a-z0-9_]+)$/.exec(kind);
    if (!called || ASKS.test(called[2]) || called[1] === "homeassistant") asks = true;
    else operates.add(called[1]);
  }
  return { operates: [...operates], asks };
}
