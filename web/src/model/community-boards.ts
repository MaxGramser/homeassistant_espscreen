// ---- The boards other people made and keep up ----
// What the add-on says of each board of the community list (screen_manager/app/community_boards.py, docs/OWN_BOARDS.md):
// its maker's own words, its photo, its newest release. Nothing here names a board.
import type { IconName } from "./ui-icons";

export type BoardChange = { version: string; text: string };
export type CommunityBoard = {
  id: string; key: string; maintainer: string; version: string; date: string; name: string; model: string;
  works: string[]; does_not_work: string[]; not_tested: string[];
  chip: string; touch: string; glass: { width: number; height: number; columns: number; rows: number; inch: number };
  repo: string; link: string; image: string; changes: BoardChange[];
  // The Tessera it was built with last, and the one it does not build with yet ("" when it does).
  built: string; waits: string;
  // What people think of it (board_numbers.py): the public numbers, this app's own heart and stars, and whether a screen
  // here has the board, which is who can give stars.
  likes?: number; rating?: number | null; ratings?: number; homes?: number;
  liked?: boolean; stars?: number | null; here?: boolean;
  // Whether this app has the board already, so a screen can be built on it at once.
  added: boolean;
};

export type BoardNumbers = Pick<CommunityBoard, "likes" | "rating" | "ratings" | "homes" | "liked" | "stars" | "here">;
// What this app shares about boards: whether a heart may count, and whether the boards of its screens are counted.
export type BoardSharing = { consented: boolean; counting: boolean; usable: boolean };

export type PartState = "works" | "does_not_work" | "not_tested";
export type BoardPart = { state: PartState; name: string; why: string };
export const PART_ICON: Record<PartState, IconName> = { works: "check", does_not_work: "close", not_tested: "help-circle-outline" };

/** What a maker says of a board, part by part: "Sound: the codec has no driver yet" is the part and why. */
export const boardParts = (said: Pick<CommunityBoard, PartState>): BoardPart[] =>
  (["works", "does_not_work", "not_tested"] as const).flatMap((state) => said[state].map((line) => {
    const [, name, why] = /^([^:]{1,40}):\s+(.+)$/.exec(line) || [null, line, ""];
    return { state, name: name!, why: why!.charAt(0).toUpperCase() + why!.slice(1) };
  }));

/** Where a person tells the maker that something is wrong: the issues of the repository a link leads to. */
export const issuesOf = (link: string | null | undefined) => {
  const repo = /^https:\/\/github\.com\/[^/]+\/[^/]+/.exec(link || "")?.[0];
  return repo ? `${repo}/issues` : null;
};

/** The lines of a maker's changelog, without their dashes. */
export const changeLines = (change: BoardChange) => change.text.split("\n").map((line) => line.replace(/^\s*[-*]\s+/, "").trim()).filter(Boolean);
