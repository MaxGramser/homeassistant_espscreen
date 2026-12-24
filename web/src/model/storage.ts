// The Storage tab's rules (docs/STORAGE.md), free of the page: what the add-on says of a screen's SD card, the sizes and
// dates as a person reads them, how full the card is, and what a file on its way says of itself.
import { editorLanguage, editorNumber } from "../i18n";
import type { IconName } from "./ui-icons";

/** What a screen says of its slot (storage.card_of): always there, before anything is asked of the card. */
export type Card = { state: "empty" | "starting" | "ready" | "unreadable"; n: number; fs?: "fat" | "exfat"; mb?: number; free_mb?: number };
/** A screen's slot in the inventory: `ready`, its firmware manages the card; else it has a slot and an update brings it. */
export type ScreenStorage = { ready: boolean; card: Card | null; layout: boolean };
export type Entry = { key: string; name: string; size: number; at: string; folder: boolean; picture: boolean };
export type PluginFolder = { id: string; files: number; bytes: number; key: string };
export type Overview = { photos: { count: number; bytes: number; first: string[] }; plugins: PluginFolder[]; others: number; others_there: boolean };
export type StoragePart = "photos" | "files" | `plugin-${string}`;

const KB = 1024, MB = 1024 * KB, GB = 1024 * MB;
/** A size as the card's own number on a computer: 248 KB, 3.6 MB, 12.9 GB. */
export function sizeText(bytes: number): string {
  if (bytes >= GB) return `${editorNumber((bytes / GB).toFixed(1))} GB`;
  if (bytes >= 10 * MB) return `${editorNumber(Math.round(bytes / MB))} MB`;
  if (bytes >= MB) return `${editorNumber((bytes / MB).toFixed(1))} MB`;
  return `${editorNumber(Math.max(bytes ? 1 : 0, Math.round(bytes / KB)))} KB`;
}

/** The day of a file, short: "12 Dec", with the year when it is another one. The time has no zone, so none is applied. */
export function dayText(at: string, now = new Date(), locale = editorLanguage()): string {
  const found = /^(\d{4})-(\d{2})-(\d{2})T/.exec(at);
  if (!found) return "";
  const day = new Date(Number(found[1]), Number(found[2]) - 1, Number(found[3]));
  return new Intl.DateTimeFormat(locale, { day: "numeric", month: "short", ...(day.getFullYear() !== now.getFullYear() ? { year: "numeric" } : {}) }).format(day);
}

/** The room a screen keeps free (storage.RESERVE_MB): below it, it takes nothing more. */
export const RESERVE_MB = 64;
export type Level = "" | "warn" | "full";
export function levelOf(card: Card | null): Level {
  if (!card || card.state !== "ready" || !card.mb) return "";
  const free = card.free_mb ?? 0;
  return free <= RESERVE_MB ? "full" : free < card.mb / 10 ? "warn" : "";
}

/** The bar's parts, in shares of the whole card: what is there shows, however little it is. */
export function barOf(card: Card | null, overview: Overview | null): { kind: "photos" | "plugins" | "others"; share: number }[] {
  if (!card?.mb) return [];
  const all = card.mb * MB;
  if (!overview) {
    const used = all - (card.free_mb ?? 0) * MB;
    return used > 8 * MB ? [{ kind: "others", share: (used / all) * 100 }] : [];
  }
  const parts = [
    { kind: "photos" as const, bytes: overview.photos.bytes },
    { kind: "plugins" as const, bytes: overview.plugins.reduce((sum, one) => sum + one.bytes, 0) },
    { kind: "others" as const, bytes: overview.others },
  ];
  return parts.filter((part) => part.bytes > 0).map((part) => ({ kind: part.kind, share: Math.max(0.6, (part.bytes / all) * 100) }));
}

/** A file's icon by its name. */
export function iconOf(entry: Pick<Entry, "name" | "folder" | "picture">): IconName {
  if (entry.folder) return "folder";
  if (entry.picture) return "image-multiple-outline";
  const end = entry.name.split(".").pop()!.toLowerCase();
  if (["mp3", "wav", "flac", "m4a", "ogg", "aac"].includes(end)) return "music-note";
  if (["mov", "mp4", "avi", "mkv", "webm"].includes(end)) return "video";
  return end === "pdf" ? "file-pdf-box" : "file-outline";
}

// ---- A file on its way ----
/** `queued` waits in this browser; the rest is the add-on's word for it (storage.Upload.state). */
export type SendState = "queued" | "receiving" | "making" | "waiting" | "sending" | "checking" | "done" | "failed";
export type Send = {
  id: string; screen: string; name: string; album: boolean; folder: string; file: File | null; picture: string;
  state: SendState; percent: number; error: string; number: string;
};
export const ended = (send: Pick<Send, "state">) => send.state === "done" || send.state === "failed";
/** How far one is, of 100: getting it ready counts for a third, the way to the card for the rest. */
export function progressOf(send: Pick<Send, "state" | "percent">): number {
  switch (send.state) {
    case "queued": return 0;
    case "receiving": return Math.round(send.percent * 0.25);
    case "making": return 30;
    case "waiting": return 35;
    case "sending": return 35 + Math.round(send.percent * 0.6);
    case "checking": return 97;
    default: return 100;
  }
}
export const progressOfAll = (sends: readonly Pick<Send, "state" | "percent">[]) =>
  sends.length ? Math.round(sends.reduce((sum, one) => sum + progressOf(one), 0) / sends.length) : 0;

/** The largest file the add-on takes (storage.MAX_FILE), and the pieces it goes in (storage.MAX_PIECE). */
export const MAX_FILE = 50 * MB;
export const PIECE = MB;
/** What a photo may be when it is chosen; what the app cannot read it says itself. */
export const PHOTO_TYPES = "image/*,.heic,.heif";
