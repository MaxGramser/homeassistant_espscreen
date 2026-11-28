// The Build server card (BuildServerCard, the add-on's build_server.py, docs/BUILDS.md "When it builds here instead"):
// a server that could not install the ESPHome Tessera builds with has to be updated, and the card says so with what
// the server said; a server whose own ESPHome is older is told ahead; nothing else is taken for it.
import { mount } from "@vue/test-utils";
import { describe, expect, it } from "vitest";
import BuildServerCard from "../src/components/BuildServerCard.vue";
import { i18n } from "../src/i18n";
import { useInventoryStore } from "../src/stores/inventory";
import type { BuildServerView } from "../src/types";

const t = (key: string, named: Record<string, unknown> = {}) => i18n.global.t(key, named);
// What a build server says of an ESPHome it could not install, as the app hands it on (build_server.py _said): the
// server's own sentence, then the last lines of its pip run. The reason here is made up.
const SAID = "failed to install esphome==2026.11.1 for a remote build (exit 1): .7.2 (from esphome==2026.11.1) ... \nERROR: Could not build wheels for example-package";
const view = (more: Partial<BuildServerView> = {}, theirs = "2026.10.1"): BuildServerView => ({
  rev: 1, available: true, enabled: true, esphome: "2026.11.1", own: { pin: "", emoji: [] },
  server: { host: "192.168.1.20", port: 6055, name: "Workstation", esphome: theirs, state: "paired", since: 1, emoji: [] },
  connection: "online", error: "", queue: { idle: true, running: false, queue_depth: 0 }, building: null, last: null, ...more,
});
const show = (build_server: BuildServerView) => {
  useInventoryStore().inventory = { screens: [], entities: [], build_server } as any;
  return mount(BuildServerCard);
};
const fellBack = (reason: string, detail?: string) => ({ file: "kitchen.yaml", where: "here" as const, server: "Workstation", reason, at: 1, ...(detail ? { detail } : {}) });

describe("a build server that could not install ESPHome", () => {
  it("is told to be updated, with what the server said", () => {
    const card = show(view({ last: fellBack("provision", SAID) }));
    const advice = card.find("#build-server-update");
    expect(advice.exists()).toBe(true);
    expect(advice.text()).toContain(t("editor.settings.build_server.update_text", { name: "Workstation", ours: "2026.11.1" }));
    expect(advice.find(".bs-said").text()).toBe(SAID);
    expect(advice.find("a").attributes("href")).toContain("docs/BUILDS.md#when-it-builds-here-instead");
    expect(advice.find("a").text()).toBe(t("editor.settings.build_server.update_how"));
    // The chip no longer says Ready: the server answers, and cannot build.
    expect(card.find("#build-server-status").text()).toBe(t("editor.settings.build_server.status.update"));
    // The last build's line names the file and the same reason.
    expect(card.find("#build-server-last").text()).toContain("kitchen.yaml");
    expect(card.find("#build-server-last").text()).toContain(t("editor.build.server.fallback.provision"));
  });

  it("gets the advice without the server's words when it sent none", () => {
    const advice = show(view({ last: fellBack("provision") })).find("#build-server-update");
    expect(advice.exists()).toBe(true);
    expect(advice.find(".bs-said").exists()).toBe(false);
  });

  it("is left alone again after a build that ran on it, and while one runs", () => {
    const built = show(view({ last: { file: "kitchen.yaml", where: "server", server: "Workstation", seconds: 95, at: 2 } }));
    expect(built.find("#build-server-update").exists()).toBe(false);
    expect(built.find("#build-server-status").text()).toBe(t("editor.settings.build_server.status.online"));
    const building = show(view({ last: fellBack("provision", SAID), building: { file: "kitchen.yaml", phase: "build", started: 3 } }));
    expect(building.find("#build-server-update").exists()).toBe(false);
  });

  it("is not what another reason for a build here means", () => {
    for (const reason of ["offline", "lost", "refused_job", "cancelled", "fetch", "bundle"]) {
      const card = show(view({ last: fellBack(reason) }));
      expect(card.find("#build-server-update").exists(), reason).toBe(false);
      expect(card.find("#build-server-status").text(), reason).toBe(t("editor.settings.build_server.status.online"));
    }
  });
});

describe("the server's own ESPHome beside Tessera's", () => {
  const line = (theirs: string) => show(view({}, theirs)).find(".bs-server small").text();

  it("is said to be older, with the advice to update, before a build fails", () => {
    expect(line("2026.10.1")).toContain(t("editor.settings.build_server.version_older", { ours: "2026.11.1", theirs: "2026.10.1" }));
    expect(line("2025.12.7")).toContain(t("editor.settings.build_server.version_older", { ours: "2026.11.1", theirs: "2025.12.7" }));
  });

  it("is the same, or newer, without that advice", () => {
    expect(line("2026.11.1")).toContain(t("editor.settings.build_server.version_same", { version: "2026.11.1" }));
    expect(line("2026.12.0")).toContain(t("editor.settings.build_server.version_other", { ours: "2026.11.1", theirs: "2026.12.0" }));
    // A version this page cannot rank (a beta) is no reason to tell anyone to update.
    expect(line("2026.11.0b2")).toContain(t("editor.settings.build_server.version_other", { ours: "2026.11.1", theirs: "2026.11.0b2" }));
  });
});
