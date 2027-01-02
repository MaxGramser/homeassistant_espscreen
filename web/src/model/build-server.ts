// What follows from the build servers' view (the add-on's build_server/, docs/BUILDS.md "On a build server") for more than
// one place of the page: the card (BuildServerCard, BuildServerRow) and the Builds row of Settings (AppSettingsView).
import { t } from "../i18n";
import type { BuildServersView, BuildServerView, LineBuild } from "../types";

/** The server could not install the ESPHome Tessera builds with: its last build went elsewhere for it and none runs now.
 * It gets no builds until it is updated. */
export const needsUpdate = (server: BuildServerView | undefined | null) =>
  Boolean(server && !server.building && server.last?.where === "here" && server.last.reason === "provision");

/** The servers builds may go to, in their order. */
export const serversOn = (view: BuildServersView | undefined | null) => (view?.servers || []).filter((server) => server.enabled && server.state === "paired");

/** Whether nothing else is on: a build has to have somewhere to go, so this one stays on. */
export const onlyOneOn = (view: BuildServersView) => serversOn(view).length + Number(view.here) === 1;

/** How many builds wait for this server. */
export const waitingFor = (line: readonly LineBuild[], id: string) => line.filter((build) => build.waits?.id === id).length;

/** A server's state in a word. One that is off or asleep is said calmly: a laptop is not always there. Only what a person
 * has to mend stands out. */
export function serverStatus(server: BuildServerView): { kind: "" | "good" | "update" | "bad"; text: string } {
  const say = (key: string) => t(`editor.settings.build_server.status.${key}`);
  if (server.state === "pending") return { kind: "update", text: say("pending") };
  if (server.building) return { kind: "good", text: say("building") };
  if (server.connection === "refused" || server.connection === "mismatch") return { kind: "bad", text: say(server.connection) };
  if (server.connection === "offline") return { kind: "", text: say("offline") };
  if (server.connection !== "online") return { kind: "", text: say("connecting") };
  if (needsUpdate(server)) return { kind: "update", text: say("update") };
  return server.queue && !server.queue.idle ? { kind: "update", text: say("busy") } : { kind: "good", text: say("online") };
}
