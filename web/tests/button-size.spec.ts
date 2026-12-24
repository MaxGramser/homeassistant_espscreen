import { beforeEach, describe, expect, it, vi } from "vitest";
import { mount } from "@vue/test-utils";
import { nextTick } from "vue";
import ButtonSection from "../src/components/inspector/ButtonSection.vue";
import { useDocumentStore } from "../src/stores/document";
import { useScreenIconsStore } from "../src/stores/screenIcons";
import { openScreen, screenFixture } from "./helpers/fixtures";

// How large a button's name is (docs/BUTTON.md, "Its colour and its words"): the text steps the screen's board has, XL only
// where it has the large title, Auto without a choice; a pick is kept in the button's own option (button.validate's `size`).
const slot = { template: "<div><slot /></div>" };
const STUBS = { PopoverRoot: slot, PopoverPortal: slot, PopoverContent: slot, PopoverTrigger: slot, ButtonPressWizard: true };
const FOUR = { columns: 2, rows: 3, width: 480, height: 480, look: "standard", dpi: 170, fonts: { label: 18, headline: 27, watch_value: 38 } };
const TEN = { columns: 5, rows: 5, width: 1280, height: 800, look: "standard", dpi: 149, fonts: { label: 16, headline: 24, watch_value: 33, large_title: 47 } };

function open(shape: Record<string, unknown>, button: Record<string, unknown>, more: Record<string, unknown> = {}) {
  openScreen(screenFixture({ id: "keys", name: "Keys", firmware: "0.75.0", online: true, shape,
    layout: { title: "Home", tiles: [{ entity: "screen.button", name: "Movie", slot: 0, options: { button, ...more } }] } } as any));
  const tile = useDocumentStore().layout!.tiles[0];
  return { tile, view: mount(ButtonSection, { props: { tile }, global: { stubs: STUBS } }) };
}
const sizes = (view: ReturnType<typeof mount>) => view.findAll(".button-size button");

describe("a button's text size", () => {
  beforeEach(() => {
    vi.stubGlobal("fetch", vi.fn(async () => new Response(JSON.stringify({ images: [] }))));
  });

  it("offers the steps of a board without the large title, and keeps a pick", async () => {
    const { view } = open(FOUR, { tap: { local: "home" } });
    expect(sizes(view).map((item) => item.text())).toEqual(["Auto", "S", "M", "L"]);
    expect(sizes(view)[0].attributes("data-state")).toBe("on");
    await sizes(view)[3].trigger("click");
    await nextTick();
    expect(useDocumentStore().layout!.tiles[0].options?.button).toEqual({ tap: { local: "home" }, size: "l" });
    // The inspector hands it the tile as it is now.
    await view.setProps({ tile: useDocumentStore().layout!.tiles[0] });
    expect(sizes(view)[3].attributes("data-state")).toBe("on");
    await sizes(view)[0].trigger("click");
    await nextTick();
    expect(useDocumentStore().layout!.tiles[0].options?.button).toEqual({ tap: { local: "home" } });
  });

  it("offers XL where the board has the large title, and shows a kept XL as L on a board without it", async () => {
    const large = open(TEN, { tap: { local: "home" }, size: "xl" });
    expect(sizes(large.view).map((item) => item.text())).toEqual(["Auto", "S", "M", "L", "XL"]);
    expect(sizes(large.view)[4].attributes("data-state")).toBe("on");
    large.view.unmount();
    const small = open(FOUR, { tap: { local: "home" }, size: "xl" });
    expect(sizes(small.view)[3].attributes("data-state")).toBe("on");
  });

  it("offers a large icon on a board with room for it, for a button that has an icon, and keeps a pick", async () => {
    const icons = (view: ReturnType<typeof mount>) => view.findAll(".button-icon-size button");
    const { view } = open({ ...FOUR, own_icons: true }, { tap: { local: "home" } }, { icon: "television" });
    expect(icons(view).map((item) => item.text())).toEqual(["Normal", "Large"]);
    await icons(view)[1].trigger("click");
    await nextTick();
    expect(useDocumentStore().layout!.tiles[0].options?.button).toEqual({ tap: { local: "home" }, icon_size: "l" });
    await view.setProps({ tile: useDocumentStore().layout!.tiles[0] });
    await icons(view)[0].trigger("click");
    await nextTick();
    expect(useDocumentStore().layout!.tiles[0].options?.button).toEqual({ tap: { local: "home" } });
    view.unmount();
    expect(icons(open({ ...FOUR, own_icons: true }, { tap: { local: "home" } }).view)).toHaveLength(0);
    expect(icons(open({ ...FOUR, own_icons: false }, { tap: { local: "home" } }, { icon: "television" }).view)).toHaveLength(0);
  });

  it("says that a large icon the screen's firmware lacks waits for its next update", async () => {
    const { view } = open({ ...FOUR, own_icons: true }, { tap: { local: "home" }, icon_size: "l" }, { icon: "television" });
    const icons = useScreenIconsStore();
    const lists = { room: 9, most: 9, fixed: 0, chosen: [], built: [], waiting: [], leaving: [], building: false, own_yaml: false, icons: {}, suggested: [] };
    const waits = () => view.html().includes("turns large with the next update");
    // An older firmware had every icon large, and the app does not say (null).
    icons.view = { ...lists, large: null };
    await nextTick();
    expect(waits()).toBe(false);
    icons.view = { ...lists, large: ["sofa"] };
    await nextTick();
    expect(waits()).toBe(true);
    icons.view = { ...lists, large: ["sofa", "television"] };
    await nextTick();
    expect(waits()).toBe(false);
    view.unmount();
  });
});
