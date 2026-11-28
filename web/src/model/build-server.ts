// What follows from a build server's view (the add-on's build_server.py, docs/BUILDS.md "When it builds here instead")
// for more than one place of the page: its card (BuildServerCard) and the Builds row of Settings (AppSettingsView).
import { parseVersion, versionAtLeast } from "./layout";
import type { BuildServerView } from "../types";

/** The server could not install the ESPHome Tessera builds with: the last build fell back for it and none runs now.
 * Every build runs here until the server is updated. */
export const needsUpdate = (view: BuildServerView | undefined | null) =>
  Boolean(view?.server && !view.building && view.last?.where === "here" && view.last.reason === "provision");

/** The server's own ESPHome is older than the one Tessera builds with, where both are plain versions (x.y.z): it may
 * not be able to install the newer one. A version this cannot rank (a beta) is no reason to say so. */
export function olderEsphome(view: BuildServerView | undefined | null) {
  const ours = view?.esphome, theirs = view?.server?.esphome;
  return parseVersion(ours).length === 3 && parseVersion(theirs).length === 3 && !versionAtLeast(theirs, ours!);
}
