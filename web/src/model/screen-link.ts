// How a screen is connected, over Wi-Fi or its network cable, in the words the editor shows (the app judges it: screen_manager/app/screen_link.py).
// The mark beside a screen's name says the signal of now, quietly; only what lasts gets a line and a colour, because a
// weak moment is no news and a warning that comes often is no longer read.
import { t } from "../i18n";
import { CABLE_GLYPH, WIFI_GLYPHS, glyph } from "./topbar";
import type { Screen } from "../types";

const QUALITY = ["", "weak", "fair", "good", "excellent"] as const;
export type LinkMark = { glyph: string; label: string; text: string; warn: boolean };

/** The signal or the cable of a screen that is there, or null: away, not measured yet, or a screen of the editor alone. */
export function linkMark(screen: Screen): LinkMark | null {
  const link = screen.link;
  if (screen.virtual || !screen.online || !link) return null;
  // Ethernet is called that in every language.
  if (link.cable != null) return { glyph: glyph(CABLE_GLYPH), label: "Ethernet", text: link.cable || t("editor.common.online"), warn: false };
  if (!link.bars) return null;
  const text = `${t(`editor.link.quality.${QUALITY[link.bars]}`)} · ${String(link.signal).replace("-", "−")} dBm`;
  return { glyph: glyph(WIFI_GLYPHS[link.bars]!), label: t("editor.link.label"), text, warn: link.trouble === "weak" };
}

/** What lasts: the line under its name and what to do about it, or null. */
export function linkTrouble(screen: Screen): { text: string; why: string } | null {
  const link = screen.link;
  if (screen.virtual || !link?.trouble) return null;
  return { text: t(`editor.link.trouble.${link.trouble}`), why: t(`editor.link.why.${link.trouble}`, { n: link.falls }) };
}
