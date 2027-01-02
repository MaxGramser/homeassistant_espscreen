// The Alarm part of Events (docs/ALARM_PANEL.md): after the right code a page is chosen per screen and kept by its id.
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, expect, it, vi } from "vitest";
import AlarmView from "../src/components/AlarmView.vue";
import ChoiceField from "../src/components/ChoiceField.vue";
import { emptyPage } from "../src/model/pages";
import { useInventoryStore } from "../src/stores/inventory";
import type { Inventory } from "../src/types";

const page = (text: string) => { const made = emptyPage(); made.topbar.title = { source: "text", text }; return made; };
const HOME = page("Home"), LAMPS = page("Lamps"), ONLY = page("Only");
const screen = (id: string, pages: typeof HOME[]) => ({ id, name: id, online: true, page_document: { format: "pages-v2", revision: "r1",
  sourceGrid: { columns: 2, rows: 3 }, layout: { title: id, homePageId: pages[0].id, pages } } });
const sent: Record<string, unknown>[] = [];
let alarm: Record<string, unknown>;

beforeEach(() => {
  sent.length = 0;
  alarm = { entity: "alarm_control_panel.house", name: "House", code: true, screens: "all", send_after: "off", after: "back", pages: {} };
  vi.stubGlobal("fetch", vi.fn(async (_url: string, init?: RequestInit) => {
    if (init?.method === "PUT") { const body = JSON.parse(String(init.body)); sent.push(body); alarm = { ...alarm, ...body }; }
    return new Response(JSON.stringify({ alarms: [alarm], send_after: ["off", "4"] }), { headers: { "Content-Type": "application/json" } });
  }));
  useInventoryStore().inventory = { screens: [screen("hall", [HOME, LAMPS]), screen("shed", [ONLY])], entities: [], builtin: [],
    header: { max_items: 6, builtin: [] } } as unknown as Inventory;
});

it("offers the pages of each screen, sends the page's id, and stands on the home page until one is chosen", async () => {
  const view = mount(AlarmView);
  await flushPromises();
  const after = () => view.find(".alarm-after").findAllComponents(ChoiceField);
  expect(after()).toHaveLength(1);
  after()[0].vm.$emit("pick", "page");
  await flushPromises();
  expect(sent[0]).toMatchObject({ after: "page", pages: {} });
  // A screen with a single page has nothing to choose.
  expect(view.findAll(".alarm-page").map((row) => row.attributes("data-screen"))).toEqual(["hall"]);
  expect(after()[1].props("value")).toBe(HOME.id);
  expect(after()[1].props("choices")).toEqual([[HOME.id, "Page 1 · Home"], [LAMPS.id, "Page 2 · Lamps"]]);
  after()[1].vm.$emit("pick", LAMPS.id);
  await flushPromises();
  expect(sent[1]).toMatchObject({ after: "page", pages: { hall: LAMPS.id } });
  expect(after()[1].props("value")).toBe(LAMPS.id);
});
