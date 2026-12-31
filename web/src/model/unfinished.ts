// The screens New screen began and Home Assistant does not have yet (the inventory's `pending`): what the wizard says of
// each before it asks anything, and what it can do with it. The add-on writes a screen's profile before its firmware is
// built, so one whose installation broke off keeps its name; without this, trying again under that name was refused as
// if another screen had it. The profile holds the keys the screen runs with, so starting over is only free while the
// firmware never left the add-on (`reached`, screen_manager/app/firmware/reached.py).
import type { Inventory, LineBuild, Screen } from "../types";
import { pendingBuilds } from "./screen-status";
import { entitySlug } from "./slug";

export type Unfinished = NonNullable<Inventory["pending"]>[number];
/** Where it stands: its build waits or runs, Home Assistant found it and it is being added, Home Assistant asks what only
 * a person can answer, its firmware is on it, may be on it, or never left the add-on. */
export type Standing = "building" | "adding" | "asks" | "installed" | "maybe" | "made";
export function standing(entry: Unfinished, build?: Pick<LineBuild, "state"> | null): Standing {
  if (pendingBuilds(build)) return "building";
  if (entry.pairing === "failed") return "asks";
  if (entry.seen) return "adding";
  if (entry.reached === "installed" || entry.installed) return "installed";
  return entry.reached === "made" ? "made" : "maybe";
}
/** Whether its installation can go on: not for one that is on the Wi-Fi already, which needs no cable any more. */
export const goesOn = (now: Standing) => now === "installed" || now === "maybe" || now === "made";
/** What starting over costs, asked first: the keys of firmware that may be on the screen, and lines someone wrote. */
export const costs = (entry: Unfinished, now: Standing) => ({ keys: now !== "made", override: !!entry.override });
/** The unfinished screen that has the name being typed, by the start of its entity ids or its device name, as nameClash
 * compares; null when a screen of Home Assistant has it too, since starting over would not free the name then. */
export function unfinishedCalled(pending: readonly Unfinished[], screens: readonly Pick<Screen, "name" | "node">[], friendly: string, node: string): Unfinished | null {
  const prefix = entitySlug(friendly.trim()), device = node.trim().toLowerCase();
  const same = (name: string | undefined | null, its: string | undefined | null) =>
    (!!prefix && entitySlug(name || "") === prefix) || (!!device && (its || "").toLowerCase() === device);
  return screens.some((screen) => same(screen.name, screen.node)) ? null : pending.find((entry) => same(entry.friendly, entry.node)) ?? null;
}
