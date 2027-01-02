// The Build server card (BuildServerCard, the add-on's build_server/, docs/BUILDS.md "When it builds here instead"):
// a server that could not install the ESPHome Tessera builds with cannot build until that is put right, and the card
// says so with what to do and what the server said; a server that is merely on another version is told nothing.
import { flushPromises, mount } from "@vue/test-utils";
import { describe, expect, it } from "vitest";
import BuildServerCard from "../src/components/BuildServerCard.vue";
import { i18n } from "../src/i18n";
import { serverStep, waitingText } from "../src/model/screen-status";
import { useInventoryStore } from "../src/stores/inventory";
import { fakeApi } from "./helpers/fake-api";
import type { BuildServersView, BuildServerView } from "../src/types";

const t = (key: string, named: Record<string, unknown> = {}) => i18n.global.t(key, named);
// What a build server says of an ESPHome it could not install, as the app hands it on (build_server/ said): the
// server's own sentence, then the last lines of its pip run. The reason here is made up.
const SAID = "failed to install esphome==2026.11.1 for a remote build (exit 1): .7.2 (from esphome==2026.11.1) ... \nERROR: Could not build wheels for example-package";
const server = (more: Partial<BuildServerView> = {}): BuildServerView => ({
  id: "a", host: "192.168.1.20", port: 6055, name: "Workstation", esphome: "2026.10.1", state: "paired", since: 1, emoji: [], enabled: true,
  connection: "online", error: "", queue: { idle: true, running: false, queue_depth: 0 }, building: null, last: null, ...more,
});
const all = (servers: BuildServerView[], more: Partial<BuildServersView> = {}): BuildServersView =>
  ({ rev: 1, available: true, esphome: "2026.11.1", own: { pin: "", emoji: [] }, here: true, servers, ...more });
const show = (build_servers: BuildServersView, line: object[] = []) => {
  useInventoryStore().inventory = { screens: [], entities: [], build_servers, line } as any;
  return mount(BuildServerCard, { attachTo: document.body });
};
const one = (more: Partial<BuildServerView> = {}) => show(all([server(more)]));
const fellBack = (reason: string, detail?: string) => ({ file: "kitchen.yaml", where: "here" as const, server: "Workstation", reason, at: 1, ...(detail ? { detail } : {}) });

describe("a build server that could not install ESPHome", () => {
  it("is told to be updated, with what the server said", () => {
    const card = one({ last: fellBack("provision", SAID) });
    const advice = card.find(".bs-update");
    expect(advice.exists()).toBe(true);
    expect(advice.text()).toContain(t("editor.settings.build_server.update_text", { name: "Workstation", ours: "2026.11.1" }));
    expect(advice.find(".bs-said").text()).toBe(SAID);
    expect(advice.find("a").attributes("href")).toContain("docs/BUILDS.md#when-it-builds-here-instead");
    expect(advice.find("a").text()).toBe(t("editor.settings.build_server.update_how"));
    // The chip no longer says Ready: the server answers, and cannot build.
    expect(card.find(".chip.status").text()).toBe(t("editor.settings.build_server.status.update"));
    // The last build's line names the file and the same reason.
    expect(card.find(".bs-says").text()).toContain("kitchen.yaml");
    expect(card.find(".bs-says").text()).toContain(t("editor.build.server.fallback.provision"));
  });

  it("gets the advice without the server's words when it sent none", () => {
    const advice = one({ last: fellBack("provision") }).find(".bs-update");
    expect(advice.exists()).toBe(true);
    expect(advice.find(".bs-said").exists()).toBe(false);
  });

  it("is left alone again after a build that ran on it, and while one runs", () => {
    const built = one({ last: { file: "kitchen.yaml", where: "server", server: "Workstation", seconds: 95, at: 2 } });
    expect(built.find(".bs-update").exists()).toBe(false);
    expect(built.find(".chip.status").text()).toBe(t("editor.settings.build_server.status.online"));
    const building = one({ last: fellBack("provision", SAID), building: { file: "kitchen.yaml", phase: "build", started: 3 } });
    expect(building.find(".bs-update").exists()).toBe(false);
  });

  it("is not what another reason for a build here means", () => {
    for (const reason of ["offline", "lost", "refused_job", "cancelled", "fetch", "bundle"]) {
      const card = one({ last: fellBack(reason) });
      expect(card.find(".bs-update").exists(), reason).toBe(false);
      expect(card.find(".chip.status").text(), reason).toBe(t("editor.settings.build_server.status.online"));
    }
  });
});

describe("a server on another ESPHome than Tessera's", () => {
  it("is fine as it is: it installs Tessera's beside its own, older or newer, and nobody is told to update", () => {
    // What needs an update is a server that failed to install it, never one that is merely on another version: a
    // server on 2026.10.1 could not install 2026.11.1 because it was a Mac with an Intel chip, not because it was older.
    for (const theirs of ["2026.10.1", "2025.12.7", "2026.12.0", "2026.11.0b2"]) {
      const card = one({ esphome: theirs });
      expect(card.find(".bs-server small[title]").attributes("title"), theirs).toBe(t("editor.settings.build_server.version_other", { ours: "2026.11.1", theirs }));
      expect(card.find(".bs-update").exists(), theirs).toBe(false);
      expect(card.find(".chip.status").text(), theirs).toBe(t("editor.settings.build_server.status.online"));
    }
    expect(one({ esphome: "2026.11.1" }).find(".bs-server small[title]").attributes("title")).toBe(t("editor.settings.build_server.version_same", { version: "2026.11.1" }));
  });
});

describe("the debug information of builds on the server", () => {
  it("is off until asked for, and what is kept can be downloaded", () => {
    const off = one();
    expect(off.find("#build-server-symbols").exists()).toBe(true);
    expect(off.find("#build-server-kept").exists()).toBe(false);
    const kept = show(all([server()], { symbols: true, kept: [{ name: "kitchen", bytes: 56_687_064 }] })).find("#build-server-kept");
    expect(kept.text()).toContain(t("editor.settings.build_server.symbols_kept"));
    expect(kept.find("a").attributes("href")).toBe("api/build-servers/symbols/kitchen");
    expect(kept.find("a").text()).toContain("57 MB");
  });
});

describe("several build servers", () => {
  const word = (key: string, named: Record<string, unknown> = {}) => t(`editor.settings.build_server.${key}`, named);
  const laptop = (more: Partial<BuildServerView> = {}) => server({ id: "laptop", name: "Laptop", ...more });
  const mini = (more: Partial<BuildServerView> = {}) => server({ id: "mini", name: "Mini", ...more });
  const rows = (card: ReturnType<typeof show>) => card.findAll("[data-server]");
  const switchOf = (row: { find: (selector: string) => any }) => row.find("[role=switch]");

  it("stand in the order they build, with Home Assistant itself last, and each says its own state", () => {
    const card = show(all([laptop({ building: { file: "hall.yaml", phase: "build", started: 1 } }), mini({ connection: "offline" })]));
    expect(rows(card).map((row) => [row.find(".bs-place").text(), row.find(".bs-name").text(), row.find(".chip.status").text()])).toEqual([
      [word("first"), "Laptop", word("status.building")], [word("then"), "Mini", word("status.offline")]]);
    expect(rows(card)[0].find(".bs-says").text()).toContain("hall.yaml");
    const last = card.find("#build-servers").element.lastElementChild!;
    expect(last.id).toBe("build-here");
    expect(last.textContent).toContain(word("here_on"));
  });

  it("says calmly that one is away: a laptop that sleeps is no error", () => {
    const row = rows(show(all([laptop({ connection: "offline" }), mini()])))[0];
    expect(row.find(".chip.status").classes()).not.toContain("bad");
    expect(row.find(".chip.status").classes()).not.toContain("update");
    expect(row.find(".bs-problem").exists()).toBe(false);
    expect(row.find(".bs-says").text()).toBe(word("offline_text"));
  });

  it("changes place with the arrow keys", async () => {
    const api = fakeApi({ "PUT build-servers": (request: any) => all(request.body.order.map((id: string) => (id === "mini" ? mini() : laptop())), { rev: 2 }) });
    const card = show(all([laptop(), mini()]));
    await card.findAll(".bs-sort")[1].trigger("keydown", { key: "ArrowUp" });
    expect(rows(card)[0].attributes("data-server")).toBe("mini");   // at once, before the add-on answered
    await flushPromises();
    expect(api.count("build-servers")).toBe(1);
    expect(rows(card).map((row) => row.attributes("data-server"))).toEqual(["mini", "laptop"]);
  });

  it("is switched off for a while, and so is Home Assistant itself", async () => {
    const sent: any[] = [];
    fakeApi({ "PUT build-servers/mini": (request: any) => { sent.push(request.body); return all([laptop(), mini({ enabled: false })], { rev: 2 }); },
      "PUT build-servers": (request: any) => { sent.push(request.body); return all([laptop(), mini({ enabled: false })], { rev: 3, here: false }); } });
    const card = show(all([laptop(), mini()]));
    await switchOf(rows(card)[1]).trigger("click");
    await flushPromises();
    expect(rows(card)[1].find(".bs-says").text()).toBe(word("off"));
    expect(rows(card)[1].find(".chip.status").text()).toBe(word("status.online"));   // its link stays
    await switchOf(card.find("#build-here")).trigger("click");
    await flushPromises();
    expect(sent).toEqual([{ enabled: false }, { here: false }]);
    expect(card.find("#build-here").text()).toContain(word("here_off"));
    // The last one that is on stays on, and the card says why.
    expect(switchOf(rows(card)[0]).attributes("disabled")).toBeDefined();
    expect(switchOf(rows(card)[1]).attributes("disabled")).toBeUndefined();
    expect(rows(card)[0].find(".bs-only").text()).toBe(word("last_on"));
    expect(card.findAll(".bs-only")).toHaveLength(1);
  });

  it("says how many builds wait for one that is away", () => {
    const waits = { id: "laptop", name: "Laptop", why: "offline" };
    const card = show(all([laptop({ connection: "offline" })], { here: false }),
      [{ id: 1, by: "update", state: "queued", waits }, { id: 2, by: "update", state: "queued", waits }, { id: 3, by: "update", state: "queued", waits: null }]);
    expect(rows(card)[0].find(".bs-waiting").text()).toBe(word("waiting", { n: 2 }));
  });

  it("connects another beside the ones that are there", async () => {
    fakeApi({ "POST build-servers/preview": { host: "10.0.0.9", port: 6055, pin: `mini${"0".repeat(60)}`, name: "Mini", esphome: "2026.11.1", needs_key: true, provisions: true, emoji: [] },
      "POST build-servers/pair": () => all([laptop(), mini()], { rev: 2 }) });
    const card = show(all([laptop()]));
    expect(card.find("#build-server-connect").text()).toContain(word("another"));
    await card.find("#build-server-connect").trigger("click");
    await card.find("#build-server-host").setValue("10.0.0.9");
    await card.find("form").trigger("submit");
    await flushPromises();
    await card.find("#build-server-key").setValue("ABCD-EFGH-JKLM-NPQR");
    await card.find("form").trigger("submit");
    await flushPromises();
    expect(rows(card).map((row) => row.attributes("data-server"))).toEqual(["laptop", "mini"]);
    expect(card.find("form").exists()).toBe(false);
  });
});

describe("a build that waits for a server", () => {
  it("says for which one, and why", () => {
    const build = (why: string) => ({ place: 1, waits: { id: "laptop", name: "Laptop", why } }) as any;
    expect(waitingText(build("offline"))).toBe("Waits for Laptop, which is offline");
    expect(waitingText(build("mismatch"))).toBe("Waits for Laptop, which has to be paired again");
    // Busy with other builds: its turn says more.
    expect(waitingText(build("busy"))).toBe(t("editor.build.waiting_place", 1 as any));
    expect(serverStep({ ...build("offline"), where: null })?.text).toBe("Waits for Laptop, which is offline");
  });
});
