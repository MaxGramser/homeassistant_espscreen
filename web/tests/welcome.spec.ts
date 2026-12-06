import { describe, expect, it } from "vitest";
import { flushPromises, mount } from "@vue/test-utils";
import { nextTick } from "vue";
import en from "../../screen_manager/translations/en.json";
import { t } from "../src/i18n";
import AppSettingsView from "../src/components/AppSettingsView.vue";
import WelcomeTour from "../src/components/WelcomeTour.vue";
import { IDEAS, LAST_STEP, picturesAfter, stepAt } from "../src/model/welcome";
import { paletteItems, type PaletteActions } from "../src/model/palette";
import { router } from "../src/router";
import { useInventoryStore } from "../src/stores/inventory";
import { useUiStore } from "../src/stores/ui";
import { screenFixture } from "./helpers/fixtures";

// The welcome tour (docs/PAGES.md, "The welcome"): what the editor shows once, its ideas, and where it goes from there.
describe("the tour's ideas", () => {
  it("has its words in English and a picture for every idea", () => {
    const ideas = (en.editor.welcome.ideas as Record<string, Record<string, string>>);
    expect(Object.keys(ideas).sort()).toEqual(IDEAS.map((idea) => idea.id).sort());
    for (const idea of IDEAS) {
      expect(idea.pictures.length).toBeGreaterThan(0);
      for (const key of ["label", "title", "text", "needs"]) expect(ideas[idea.id]![key], `${idea.id}.${key}`).toBeTruthy();
    }
  });
  it("walks from the welcome through the ideas to the end, and fetches the next step's pictures", () => {
    expect(stepAt(0)).toEqual({ kind: "welcome" });
    expect(stepAt(1)).toMatchObject({ kind: "idea", idea: IDEAS[0], number: 1 });
    expect(stepAt(LAST_STEP)).toEqual({ kind: "end" });
    expect(stepAt(-3)).toEqual({ kind: "welcome" });
    expect(stepAt(LAST_STEP + 4)).toEqual({ kind: "end" });
    expect(picturesAfter(0)).toEqual(IDEAS[0]!.pictures);
    expect(picturesAfter(LAST_STEP - 1)).toEqual([]);
  });
});

describe("the tour", () => {
  const open = async () => {
    const ui = useUiStore();
    ui.openWelcome();
    const view = mount(WelcomeTour, { attachTo: document.body });
    await nextTick();
    return { ui, view };
  };
  const shown = () => document.querySelector(".welcome")!;
  const click = async (selector: string) => { (document.querySelector(selector) as HTMLElement).click(); await nextTick(); };

  it("is seen as soon as it opens, so a reload does not start it again", async () => {
    const ui = useUiStore();
    expect(ui.welcomeSeen).toBe(false);
    await open();
    expect(ui.welcomeSeen).toBe(true);
    expect(localStorage.getItem("esp-screens.welcome-seen")).toBe("1");
  });
  it("starts at the welcome, walks the ideas with Next, Back and the arrow keys, and jumps from a chip", async () => {
    await open();
    expect(shown().getAttribute("data-step")).toBe("welcome");
    expect(shown().querySelector("h1")!.textContent).toBe(t("editor.welcome.title"));
    await click("#welcome-show");
    expect(shown().querySelector("h2")!.textContent).toBe(t(`editor.welcome.ideas.${IDEAS[0]!.id}.title`));
    expect(shown().querySelector(".welcome-screen img")!.getAttribute("src")).toBe(IDEAS[0]!.pictures[0]);
    await click("#welcome-next");
    expect(shown().querySelector(".welcome-label")!.textContent).toBe(t(`editor.welcome.ideas.${IDEAS[1]!.id}.label`));
    shown().dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }));
    await nextTick();
    expect(shown().querySelector(".welcome-label")!.textContent).toBe(t(`editor.welcome.ideas.${IDEAS[0]!.id}.label`));
    await click("#welcome-back");
    const events = IDEAS.findIndex((idea) => idea.id === "events");
    (document.querySelectorAll(".welcome-chip")[events] as HTMLElement).click();
    await nextTick();
    // An idea of more pictures: the others stand smaller over its corners.
    expect(document.querySelectorAll(".welcome-inset")).toHaveLength(IDEAS[events]!.pictures.length - 1);
  });
  it("ends at Add my first screen in a house without screens, and opens New screen", async () => {
    useInventoryStore().inventory = { screens: [], entities: [] } as never;
    const { ui } = await open();
    (document.querySelectorAll(".welcome-dot")[LAST_STEP] as HTMLElement).click();
    await nextTick();
    expect(shown().getAttribute("data-step")).toBe("end");
    expect(document.querySelector("#welcome-start")).toBeNull();
    await click("#welcome-first");
    await router.isReady();
    await new Promise((done) => setTimeout(done, 0));
    expect(ui.welcomeOpen).toBe(false);
    expect(router.currentRoute.value.name).toBe("new-screen");
  });
  it("tries the editor without a screen through New screen's other way", async () => {
    useInventoryStore().inventory = { screens: [], entities: [] } as never;
    await open();
    (document.querySelectorAll(".welcome-dot")[LAST_STEP] as HTMLElement).click();
    await nextTick();
    await click("#welcome-preview");
    await new Promise((done) => setTimeout(done, 0));
    expect(router.currentRoute.value.name).toBe("new-screen");
    expect(router.currentRoute.value.query.try).toBe("preview");
  });
  it("ends at Start building with screens, which closes it", async () => {
    useInventoryStore().inventory = { screens: [screenFixture({ id: "kitchen", name: "Kitchen", layout: { title: "Home", tiles: [] } } as never)], entities: [] } as never;
    const { ui } = await open();
    (document.querySelectorAll(".welcome-dot")[LAST_STEP] as HTMLElement).click();
    await nextTick();
    expect(document.querySelector("#welcome-first")).toBeNull();
    await click("#welcome-start");
    expect(ui.welcomeOpen).toBe(false);
  });
  it("is offered again in the palette", () => {
    let opened = 0;
    const actions = { openScreen: () => {}, go: () => {}, showTab: () => {}, save: () => {}, identify: () => {}, exportLayout: () => {}, addTile: () => {},
      openWelcome: () => { opened++; } } satisfies PaletteActions;
    const facts = { query: "", screens: [], open: null, dirty: false, alerts: false, entities: [], placed: new Set<string>(), repeatable: () => false, full: false };
    const row = paletteItems(facts, actions).find((item) => item.id === "action:welcome");
    expect(row?.label).toBe(t("editor.welcome.menu"));
    row!.run();
    expect(opened).toBe(1);
  });
});

describe("the tour in Settings", () => {
  const part = async () => {
    useInventoryStore().inventory = { screens: [], entities: [], connected: true } as never;
    await router.push("/settings/welcome");
    const view = mount(AppSettingsView, { attachTo: document.body });
    await flushPromises();
    return view;
  };
  it("is a part of Settings that says whether this browser saw it", async () => {
    await router.push("/settings");
    useInventoryStore().inventory = { screens: [], entities: [], connected: true } as never;
    const row = () => mount(AppSettingsView).find("#settings-part-welcome");
    expect(row().find("small").text()).toBe(t("editor.settings.parts.welcome.next"));
    useUiStore().openWelcome();
    expect(row().find("small").text()).toBe(t("editor.settings.parts.welcome.seen"));
  });
  it("resets it, so the next start of the editor in this browser shows it again", async () => {
    const ui = useUiStore();
    ui.openWelcome();
    ui.welcomeOpen = false;
    const view = await part();
    expect(localStorage.getItem("esp-screens.welcome-seen")).toBe("1");
    await view.find("#welcome-reset").trigger("click");
    expect(ui.welcomeSeen).toBe(false);
    expect(localStorage.getItem("esp-screens.welcome-seen")).toBe("0");
    expect(view.find("#welcome-reset").attributes("disabled")).toBeDefined();
    expect(view.find("#welcome-state").text()).toBe(t("editor.settings.welcome.next_hint"));
  });
  it("shows it now", async () => {
    const view = await part();
    await view.find("#welcome-show-now").trigger("click");
    expect(useUiStore().welcomeOpen).toBe(true);
  });
});
