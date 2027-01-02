// The pages of a screen that ask its code (docs/LOCK.md), by their ids: none while it has no code. What a page's own
// settings and its chip say, and what the firmware preview marks in the Dock.
import type { Screen } from "../types";

export const lockedPages = (screen: Pick<Screen, "lock" | "virtual">): string[] => (!screen.virtual && screen.lock?.code ? screen.lock.pages : []);
