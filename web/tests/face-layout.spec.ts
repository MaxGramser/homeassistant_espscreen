// The layout the firmware behind the editor runs (model/face-layout.ts): what goes in first, what a layout holds at
// most, and that a tile the rules refuse leaves the others drawn.
import { describe, expect, it } from "vitest";
import { faceLayout, placeFaces, type FaceRoom } from "../src/model/face-layout";
import { emptyLayout, emptyPage } from "../src/model/pages";
import { NO_SECOND_LINE } from "../src/model/page-validation";
import { canonicalOptions } from "../src/model/tile-options";
import type { Asked } from "../src/stores/faces";
import type { PageLayout, Tile } from "../src/types";

const room: FaceRoom = { columns: 2, rows: 3, pages: 8, tiles: 64 };
const asked = (entity: string, changes: Partial<Asked> & { id?: string; options?: Tile["options"] } = {}): Asked => {
  const { id, options, ...rest } = changes;
  return { key: `${entity}${id ?? ""}`, count: 1, ahead: 0, tile: { ...(id ? { id } : {}), entity, name: "", slot: 0, ...(options ? { options } : {}) }, columns: 1, rows: 1, example: false, by: "firmware:x", ...rest };
};
const none = () => false;

describe("the places of the asked cards", () => {
  it("puts cards without a picture first, and the pages' own before the library's", () => {
    const asks = [asked("light.library"), asked("light.drawn", { id: "a" }), asked("light.own", { id: "b" })];
    expect(placeFaces(asks, room, (key) => key === "light.drawna").map((item) => item.tile.entity)).toEqual(["light.own", "light.library", "light.drawn"]);
  });

  it("holds no more pages and tiles than the firmware takes; the rest waits", () => {
    const many = Array.from({ length: 100 }, (_, i) => asked(`light.l${i}`));
    expect(placeFaces(many, room, none)).toHaveLength(48);
    expect(placeFaces(many, { ...room, pages: 24 }, none)).toHaveLength(64);
    const wide = many.slice(0, 20).map((ask) => ({ ...ask, columns: 2, rows: 3 }));
    expect(placeFaces(wide, room, none).map((item) => item.slot)).toEqual([0, 6, 12, 18, 24, 30, 36, 42]);
  });

  it("takes one bedside clock at a time, whose keys name it", () => {
    const clock = (id?: string) => asked("screen.nightstand", { id, columns: 2, rows: 3, options: { size: "full" }, keys: [{ entity: "light.a", name: "", slot: -1, key: 0 } as Tile] });
    const placed = placeFaces([clock("a"), clock(), asked("light.b")], room, none);
    expect(placed.map((item) => item.key)).toEqual(["screen.nightstanda", "light.b"]);
    const made = faceLayout(placed, null, room);
    expect(made.refused.size).toBe(0);
    expect(made.layout.pages[0]!.tiles[0]!.children?.map((child) => child.content.entityId)).toEqual(["light.a"]);
  });
});

describe("the cards of a page with sections", () => {
  const block = (row: number, changes = {}) => ({ id: "s1", title: "Lamps", page: 4, row, column: 0, columns: 2, rows: 1, ...changes });
  const within = (entity: string, at: number, sections = [block(1)]) => asked(entity, { id: entity, within: { page: "s1", at, sections } });

  it("stand together on a page of their own, each at its place, with the sections' blocks alone", () => {
    const asks = [asked("light.plain", { id: "p" }), within("light.a", 2, [block(1, { contrast: true, icon: "lamp" })]), within("light.b", 3), within("light.loose", 0)];
    const placed = placeFaces(asks, room, none), made = faceLayout(placed, null, room);
    expect(placed.map((item) => [item.tile.entity, item.slot])).toEqual([["light.plain", 0], ["light.a", 8], ["light.b", 9], ["light.loose", 6]]);
    expect(made.refused.size).toBe(0);
    expect(made.layout.pages[0]!.sections).toBeUndefined();
    const [section] = made.layout.pages[1]!.sections!;
    expect(section).toMatchObject({ title: "Lamps", placement: { row: 1, column: 0, columns: 2, rows: 1 } });
    expect(section).not.toHaveProperty("contrast");
  });

  it("leave that page to themselves, and two arrangements of one page stand apart", () => {
    const asks = [within("light.a", 2), within("light.b", 2, [block(0, { rows: 2 })]), asked("light.plain", { id: "p" })];
    expect(placeFaces(asks, room, none).map((item) => item.slot)).toEqual([2, 8, 12]);
  });
});

describe("the layout of those places", () => {
  const compose = (asks: Asked[], draft: PageLayout | null = null) => faceLayout(placeFaces(asks, room, none), draft, room);

  it("draws a button that goes to a page, also one that is gone, with its looks and without its presses", () => {
    const button = { tap: { page: "f655fe556eec4256" }, hold: { page: "0018da60622f4895" }, color: "blue", icon_size: "l" };
    const made = compose([asked("screen.button", { options: { icon: "television", button } as unknown as Tile["options"] }), asked("light.a")]);
    expect(made.refused.size).toBe(0);
    const [tile] = made.layout.pages[0]!.tiles;
    expect(tile!.interaction.button).toEqual({ tap: { local: "home" }, color: "blue", icon_size: "l" });
    expect(tile!.appearance.icon).toBe("television");
  });

  it("leaves out the one tile a layout refuses and names it, and holds the others", () => {
    const made = compose([asked("light.a"), asked("screen.energy", { options: { sub_scroll: "off" } }), asked("light.b")]);
    expect([...made.refused.keys()]).toEqual(["screen.energy"]);
    expect(made.placed.map((item) => item.tile.entity)).toEqual(["light.a", "light.b"]);
    expect(made.layout.pages.flatMap((page) => page.tiles)).toHaveLength(2);
  });

  it("takes every card without a second line as the library shows it, its words standing still", () => {
    const asks = NO_SECOND_LINE.map((entity) => asked(entity, { options: canonicalOptions(entity, { name_scroll: "off", sub_scroll: "off" } as Tile["options"]) }));
    expect(compose(asks).refused.size).toBe(0);
  });

  it("stands on the draft's own pages, so a tile that goes to one has it", () => {
    const draft = { ...emptyLayout("Home") };
    draft.pages = [...draft.pages, { ...emptyPage(), topbar: { leading: [], trailing: [], title: { source: "text", text: "Music" } } }];
    const made = compose([asked("screen.page_2")], draft);
    expect(made.refused.size).toBe(0);
    expect(made.layout.pages.map((page) => page.id)).toEqual(draft.pages.map((page) => page.id));
    expect(made.layout.pages[1]!.topbar.title).toEqual({ source: "text", text: "Music" });
    // A page that is not there is that tile's own fault.
    expect([...compose([asked("screen.page_7"), asked("light.a")], draft).refused.keys()]).toEqual(["screen.page_7"]);
  });
});
