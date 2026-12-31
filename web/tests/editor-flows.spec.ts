import { screenFixture } from "./helpers/fixtures";
// Editor flows that quietly broke with the page documents of app 0.3.1, found in the audit of app 0.4.1.
import { flushPromises, mount } from "@vue/test-utils";
import { defineComponent, h, nextTick } from "vue";
import { beforeEach, describe, expect, it, vi } from "vitest";
import DevicePage from "../src/components/DevicePage.vue";
import PageInspector from "../src/components/PageInspector.vue";
import { validatePages } from "../src/model/pages";
import { tileCost } from "../src/model/memory";
import type { Question } from "../src/composables/useConfirm";
import { answerDialogs } from "./helpers/dialogs";
import { useScreenStore } from "../src/stores/screen";
import { useSessionStore } from "../src/stores/session";
import { useInventoryStore } from "../src/stores/inventory";
import { addPage } from "../src/editor/pages";
import { addTile, liveEntries, placeTile, retargetPageTile, setTileOption } from "../src/editor/tiles";
import { useDocumentStore } from "../src/stores/document";
import { useInspectorStore } from "../src/stores/inspector";
import { glyph } from "../src/model/topbar";

let doc: ReturnType<typeof useDocumentStore>;
beforeEach(() => { doc = useDocumentStore(); });

let yes = true, asked: Question[] = [];
beforeEach(() => {
  vi.stubGlobal("fetch", vi.fn(async () => new Response(JSON.stringify({ states: {}, capabilities: {} }))));
  // Every question of the editor's is answered yes, unless a test answers otherwise.
  yes = true;
  asked = answerDialogs(() => yes);
  useScreenStore().selected = null;
  useInventoryStore().inventory = { screens: [screenFixture({ id: "test", name: "Test", firmware: "0.4.0", online: true,
    layout: { title: "Home", tiles: [{ entity: "light.a", name: "A", slot: 0 }, { entity: "light.b", name: "B", slot: 1 }] } } as any)],
    entities: [], icons: { groups: [], weather: {}, sun: {}, defaults: {}, fallback: "F0335", builtin: {}, controls: {} } } as any;
  useSessionStore().select("test");
});

describe("the editor", () => {
  it("keeps moving a tile with the arrow keys: the focus follows the tile, not the cell", async () => {
    const host = mount(defineComponent({ setup: () => () => h("div", { class: "pages" }, [h(DevicePage, { page: 0, entries: liveEntries(), pages: 1, moving: null })]) }), { attachTo: document.body });
    const a = () => doc.layout!.tiles.find((t) => t.name === "A")!;
    const card = () => (host.element as HTMLElement).querySelector<HTMLElement>(`[data-tile-id="${a().id}"]`)!;
    for (const expected of [2, 4]) {
      card().focus();
      card().dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
      await flushPromises(); await nextTick();
      expect(a().slot).toBe(expected);
      expect(document.activeElement).toBe(card());
    }
    host.unmount();
  });

  it("leaves nothing unsaved after going home from the logo past a confirmed discard", async () => {
    setTileOption(doc.layout!.tiles[0], "icon", "lightbulb");
    expect(doc.dirty).toBe(true);
    await useSessionStore().goHome();
    expect(useScreenStore().selected).toBeNull();
    expect(doc.dirty).toBe(false);
  });

  it("calls a change that changes nothing no change, whatever order the add-on wrote the fields in", () => {
    // A tile as the add-on writes it after a migration: placement before appearance.
    useSessionStore().select(null);
    const layout = (useInventoryStore().inventory.screens[0].page_document as any).layout;
    const tile = layout.pages[0].tiles[0];
    tile.appearance.icon = "lightbulb";
    layout.pages[0].tiles[0] = { id: tile.id, content: tile.content, placement: tile.placement, interaction: tile.interaction, appearance: tile.appearance };
    useSessionStore().select("test");
    // Picking the icon the tile already has.
    setTileOption(doc.layout!.tiles[0], "icon", "lightbulb");
    expect(doc.undoCount).toBe(0);
    expect(doc.dirty).toBe(false);
  });

  it("never pushes a wide tile onto a new page to make room for a single one (app 0.4.2)", () => {
    // Page 1 is full: A B / W W / C E.
    useInventoryStore().inventory.screens[0] = screenFixture({ ...useInventoryStore().inventory.screens[0], layout: { title: "Home", tiles: [
      { entity: "light.a", name: "A", slot: 0 }, { entity: "light.b", name: "B", slot: 1 },
      { entity: "light.w", name: "W", slot: 2, options: { size: "wide" } },
      { entity: "light.c", name: "C", slot: 4 }, { entity: "light.e", name: "E", slot: 5 }] } } as any);
    useSessionStore().select(null); useSessionStore().select("test");
    const pagesBefore = doc.document!.pages.length;
    // E onto W: W does not fit in the one cell E leaves, and page 1 has no other room, so nothing moves.
    expect(placeTile(doc.layout!.tiles.find((t) => t.name === "E")!, 2)).toBe(false);
    expect(doc.document!.pages.length).toBe(pagesBefore);
    expect(doc.layout!.tiles.find((t) => t.name === "W")!.slot).toBe(2);
    // A tile in the way that fits in the cell left behind still swaps.
    expect(placeTile(doc.layout!.tiles.find((t) => t.name === "E")!, 4)).toBe(true);
    expect(doc.layout!.tiles.find((t) => t.name === "C")!.slot).toBe(5);
  });

  it("makes typing words of your own one step of undo (app 0.4.2)", () => {
    const tile = doc.layout!.tiles[0];
    doc.beginFieldEdit(`sub:${tile.id}`);
    for (const words of ["S", "So", "Sof", "Sofa"]) setTileOption(doc.layout!.tiles[0], "sub", `text:${words}`, `sub:${tile.id}`);
    doc.endFieldEdit();
    expect(doc.layout!.tiles[0].options?.sub).toBe("text:Sofa");
    expect(doc.undoCount).toBe(1);
  });

  it("offers In the Dock on a screen with the Dock, and nothing without it", async () => {
    addPage();
    const id = doc.document!.pages[1].id, page = () => doc.document!.pages[1];
    const inv = useInventoryStore(), screen = inv.inventory.screens[0];
    inv.inventory.icons = { groups: [{ label: "Rooms", icons: [["home", "Home", "F02DC"], ["sofa", "Sofa", "F04B9"], ["flower", "Flower", "F024A"], ["toggle-switch", "Switch", "F0521"]].map(([name, label, cp]) => ({ name, label, cp })) }] } as any;
    screen.dock = false;
    let view = mount(PageInspector, { props: { id } });
    expect(view.find("#page-dock").exists()).toBe(false);
    view.unmount();
    screen.dock = true;
    view = mount(PageInspector, { props: { id } });
    // The Dock in small: every page with its icon and its name, this one marked. The Home page has a house by itself.
    const items = () => view.findAll("#page-dock .mini-page");
    const icons = () => items().map((item) => item.find(".mdi").text());
    expect(items().map((item) => item.attributes("aria-current"))).toEqual([undefined, "page"]);
    expect(icons()).toEqual([glyph("F02DC"), glyph("F0521")]);
    // Its name is the page's title, asked once in these settings, and gives the icon.
    expect(view.find("#dock-page-title").exists()).toBe(false);
    await view.find("#owned-page-title").setValue("Garden");
    expect(page().topbar.title).toEqual({ source: "text", text: "Garden" });
    expect(items()[1].text()).toContain("Garden");
    expect(icons()[1]).toBe(glyph("F024A"));
    expect("icon" in page()).toBe(false);
    // One tap on the icon opens the icons, Automatic first with the icon it gives.
    expect(view.find("#page-dock .picker").exists()).toBe(false);
    await items()[1].trigger("click");
    expect(view.find("#page-dock .picker .icon-choice").text()).toBe(`${glyph("F024A")}Automatic`);
    await view.find("#page-dock .icon-grid [title='Sofa']").trigger("click");
    expect(page().icon).toBe("sofa");
    expect(icons()[1]).toBe(glyph("F04B9"));
    // Left out, one page stays, which makes no Dock, and the page keeps its icon for when it comes back.
    const shown = () => view.find("#page-dock .dock-shown [role='switch']");
    await shown().trigger("click");
    expect(page().navigation.showInDock).toBe(false);
    expect(page().icon).toBe("sofa");
    expect(view.find("#page-dock .mini-dock").text()).toBe("The Dock appears once two pages are in it.");
    expect(view.find("#page-dock .choice-field").exists()).toBe(false);
    await shown().trigger("click");
    expect("showInDock" in page().navigation).toBe(false);
    expect(icons()[1]).toBe(glyph("F04B9"));
    await view.find("#page-dock .picker .icon-auto").trigger("click");
    expect("icon" in page()).toBe(false);
    // Another page of it is one click away.
    await items()[0].trigger("click");
    expect(useInspectorStore().inspector).toEqual({ kind: "page", id: doc.document!.pages[0].id });
    view.unmount();
  });

  it("saves a page title without the spaces at its ends, and keeps them while typing (app 0.4.2)", async () => {
    addPage();
    const id = doc.document!.pages[1].id;
    const view = mount(PageInspector, { props: { id } });
    const input = view.find("#owned-page-title");
    await input.trigger("focus");
    await input.setValue("Study ");
    expect((input.element as HTMLInputElement).value).toBe("Study ");
    expect(doc.document!.pages[1].topbar.title).toEqual({ source: "text", text: "Study" });
  });

  it("empties the screen title from firmware 0.17.0, which shows the logo alone, and keeps it on older firmware", async () => {
    const title = () => doc.document!.title;
    const type = async (text: string) => {
      const view = mount(PageInspector, { props: { id: doc.document!.pages[0].id } });
      const input = view.find("#screen-title");
      await input.trigger("focus");
      await input.setValue(text);
      await input.trigger("blur");
      const hint = view.text().includes("show only the logo");
      view.unmount();
      return hint;
    };
    // Firmware 0.4.0 said "Home" for an empty title: the field keeps its last title.
    const before = title();
    expect(await type("")).toBe(false);
    expect(title()).toBe(before);
    useInventoryStore().inventory.screens[0].no_title = true;
    expect(await type("")).toBe(true);
    expect(title()).toBe("");
    expect(() => validatePages(doc.document!, doc.documentGrid!)).not.toThrow();
  });

  it("keeps a link that follows Home one when it is sent to the home page (app 0.4.2)", () => {
    useInventoryStore().inventory.screens[0] = screenFixture({ ...useInventoryStore().inventory.screens[0], layout: { title: "Home", pages: 2, tiles: [{ entity: "screen.page_1", name: "", slot: 6 }] } } as any);
    const record = useInventoryStore().inventory.screens[0].page_document as any;
    record.layout.pages[1].tiles[0].content.target = { kind: "home" };
    useSessionStore().select(null); useSessionStore().select("test");
    const link = doc.layout!.tiles[0];
    retargetPageTile(link, 1);
    expect(doc.document!.pages[1].tiles[0].content).toEqual({ kind: "navigation", target: { kind: "home" } });
    retargetPageTile(doc.layout!.tiles[0], 2);
    expect((doc.document!.pages[1].tiles[0].content as any).target.kind).toBe("page");
  });

  it("asks before a tile takes the screen past its memory, and adds it when told to (GitHub #157)", async () => {
    // A screen without PSRAM that measured room for about two and a half lights, as one CYD did.
    const memory = { room: 0, used: 0, psram: false, tile: 524, extra: 1056, page: 336, short: false, live: true };
    memory.room = Math.round(2.5 * tileCost({ entity: "light.x" }, memory));
    (useInventoryStore().inventory.screens[0] as any).memory = memory;
    yes = false;
    await addTile("light.c");
    expect(asked).toHaveLength(1);
    expect(asked[0].message).toMatch(/Add it anyway\?/);
    // A warning, not a loss: the yes says what it does and is not red.
    expect(asked[0]).toMatchObject({ kind: "confirm", confirm: "Add anyway" });
    expect("danger" in asked[0]).toBe(false);
    expect(doc.layout!.tiles.some((tile) => tile.entity === "light.c")).toBe(false);
    yes = true;
    await addTile("light.c");
    expect(doc.layout!.tiles.some((tile) => tile.entity === "light.c")).toBe(true);
    // Past the line once, the next tile goes on without asking again, at once.
    asked.length = 0;
    addTile("light.d");
    expect(asked).toEqual([]);
    expect(doc.layout!.tiles.some((tile) => tile.entity === "light.d")).toBe(true);
  });
});
