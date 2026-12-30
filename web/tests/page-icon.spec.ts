// The icon the Dock shows for a page without one of its own, as the app picks it: tests/fixtures/page-icon.json holds the
// cases, which tests/test_page_icon.py runs on the app's side.
import { describe, expect, it } from "vitest";
import cases from "../../tests/fixtures/page-icon.json";
import { automaticPageIcon, dockName, iconOfName } from "../src/model/page-icon";
import type { Page, PageLayout } from "../src/types";

describe("the automatic icon of a page", () => {
  it.each(cases.names as [string, string | null][])("%s: %s", (name, icon) => { expect(iconOfName(name)).toBe(icon); });
  it.each(cases.pages.map((one) => [one.name, one] as const))("%s", (_, one) => {
    const tiles = (one.tiles as [string, string, number, number, number, number][]).map(([kind, name, row, column, columns, rows]) => ({
      content: { kind, name, entityId: name }, placement: { row, column, columns, rows } }));
    const page = { navigation: { excludeFromPagination: false }, topbar: { title: one.title ? { source: "text", text: one.title } : { source: "screen" } }, tiles } as unknown as Page;
    expect(automaticPageIcon(page, "home" in one)).toBe(one.icon);
  });
});

describe("what the Dock calls a page", () => {
  const page = (id: string, text?: string) => ({ id, topbar: { title: text === undefined ? { source: "screen" } : { source: "text", text } } }) as unknown as Page;
  const layout = { title: "Hall", homePageId: "a" } as PageLayout;
  it("is its own title", () => { expect(dockName(layout, page("b", "Garden"))).toBe("Garden"); });
  it("is the screen's for the Home page without one, and nothing for another", () => {
    expect(dockName(layout, page("a"))).toBe("Hall");
    expect(dockName(layout, page("b"))).toBe("");
  });
});
