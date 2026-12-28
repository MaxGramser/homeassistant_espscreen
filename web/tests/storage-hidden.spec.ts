// A screen that does not say it can manage its SD card has no Storage tab (docs/STORAGE.md): not in its head, not in the
// phone's menu, not in the search, and an address that asks for it opens the layout. Every screen is one until the
// firmware that can is out.
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it } from "vitest";
import ScreenView from "../src/components/ScreenView.vue";
import { router } from "../src/router";
import { useSessionStore } from "../src/stores/session";
import { useInventoryStore } from "../src/stores/inventory";
import { useUiStore } from "../src/stores/ui";
import type { Inventory, Screen } from "../src/types";
import { fakeApi } from "./helpers/fake-api";
import { screenFixture } from "./helpers/fixtures";

function home(storage: Screen["storage"]) {
  useInventoryStore().inventory = { csrf: "t", connected: true, entities: [], icons: { groups: [], weather: {}, sun: {}, defaults: {}, fallback: "F0335", builtin: {}, controls: {} },
    screens: [screenFixture({ id: "hall", name: "Hall", online: true, in_sync: true, storage, layout: { title: "Hall", tiles: [{ entity: "light.a", name: "A", slot: 0 }] } } as unknown as Screen)] } as unknown as Inventory;
}
const CARD = { ready: true, layout: true, card: { state: "ready", fs: "exfat", mb: 100, free_mb: 90, n: 1 } } as unknown as Screen["storage"];

describe("a screen without storage", () => {
  beforeEach(() => { fakeApi({}); });

  it.each([["nothing", undefined], ["null", null]])("has no tab when the app says %s of it, and its address opens the layout", async (_, storage) => {
    home(storage);
    await router.push("/screens/hall?storage=photos");
    await useSessionStore().select("hall");
    const ui = useUiStore();
    const view = mount(ScreenView);
    await flushPromises();
    expect(view.find("#tab-storage").exists()).toBe(false);
    expect(view.find("#tab-layout").attributes("aria-selected")).toBe("true");
    expect(ui.tab).toBe("layout");
    expect(view.find("#screen-storage").exists()).toBe(false);
    expect(router.currentRoute.value.query.storage).toBeUndefined();
  });

  it("goes back to the layout when a screen stops saying it, as after an older firmware", async () => {
    home(CARD);
    await router.push("/screens/hall");
    await useSessionStore().select("hall");
    const ui = useUiStore(), inventory = useInventoryStore();
    const view = mount(ScreenView);
    await view.find("#tab-storage").trigger("click");
    await flushPromises();
    expect(ui.tab).toBe("storage");
    inventory.inventory = { ...inventory.inventory, screens: inventory.inventory.screens.map((one) => ({ ...one, storage: null })) };
    await flushPromises();
    expect([ui.tab, view.find("#tab-storage").exists()]).toEqual(["layout", false]);
  });
});
