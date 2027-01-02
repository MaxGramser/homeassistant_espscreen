// The lock in the editor (docs/LOCK.md): a code set here and read nowhere, what asks it, and the places that say so.
import { lockedPages } from "../src/model/locked-pages";
import { flushPromises, mount } from "@vue/test-utils";
import { beforeEach, describe, expect, it, vi } from "vitest";
import LockCard from "../src/components/LockCard.vue";
import { answer, question } from "../src/composables/useConfirm";
import { duplicateEditorPage } from "../src/editor/pages";
import { emptyPage } from "../src/model/pages";
import { useDocumentStore } from "../src/stores/document";
import { useInventoryStore } from "../src/stores/inventory";
import { useLockStore } from "../src/stores/lock";
import { useScreenStore } from "../src/stores/screen";
import type { Inventory, PageDocument, ScreenLock } from "../src/types";

const calls: { path: string; body: any }[] = [];
let answers: (path: string, body: any) => any;
const page = (title: string) => { const p = emptyPage(); p.topbar.title = { source: "text", text: title }; return p; };
const HOME = page("Home"), OFFICE = page("Office");

function open(lock: Partial<ScreenLock> = {}, patch: object = {}) {
  const layout = { title: "Hall", homePageId: HOME.id, pages: [structuredClone(HOME), structuredClone(OFFICE)] };
  const document = { format: "pages-v2", revision: "r1", sourceGrid: { columns: 2, rows: 3 }, layout } as unknown as PageDocument;
  useInventoryStore().inventory = { screens: [{ id: "hall", name: "Hall", online: true, shape: { width: 480, height: 480, columns: 2, rows: 3 },
    settings: { owner: "screen", values: { standby_seconds: 600 }, keys: ["standby_seconds"], unavailable: [] },
    page_document: document, lock: { code: false, screen: false, pages: [], ready: true, ...lock }, ...patch }],
    entities: [], builtin: [], header: { max_items: 6, builtin: [] } } as unknown as Inventory;
  useScreenStore().selected = "hall";
  const doc = useDocumentStore();
  doc.document = layout as any;
  doc.documentGrid = { columns: 2, rows: 3 } as any;
  return mount(LockCard);
}

beforeEach(() => {
  calls.length = 0;
  answers = (path, body) => ({ lock: path.endsWith("/code") ? { code: body.code !== null, screen: false, pages: [] } : { code: true, ...body.lock } });
  vi.stubGlobal("fetch", vi.fn(async (url: string, init: any) => {
    const path = String(url).replace(/^.*api\//, ""), body = JSON.parse(init.body);
    calls.push({ path, body });
    const said = answers(path, body);
    return said instanceof Error ? new Response(JSON.stringify({ error: said.message }), { status: 400 }) : new Response(JSON.stringify(said), { status: 200 });
  }));
});

const type = async (wrapper: ReturnType<typeof open>, code: string) => {
  for (const [i, digit] of [...code].entries()) await wrapper.findAll(".code-box")[i].setValue(digit);
};

describe("the code", () => {
  it("is four digits, goes to the screen once, and is not in the editor afterwards", async () => {
    const wrapper = open();
    expect(wrapper.find("#lock-screen").exists()).toBe(false);
    await type(wrapper, "147");
    expect(wrapper.find("#lock-code-save").attributes("disabled")).toBeDefined();
    await type(wrapper, "1470");
    await wrapper.find("form").trigger("submit");
    await flushPromises();
    expect(calls).toEqual([{ path: "screens/hall/lock/code", body: { code: "1470" } }]);
    expect(wrapper.html()).not.toContain("1470");
    expect(JSON.stringify(useScreenStore().currentScreen)).not.toContain("1470");
    // Nothing locks by itself: it asks what should.
    expect(wrapper.find("#lock-choose").exists()).toBe(true);
    expect(wrapper.text()).toContain("After 10 min without a touch");
  });
  it("takes digits alone, and a pasted code over its boxes", async () => {
    const wrapper = open();
    await wrapper.findAll(".code-box")[0].setValue("x");
    expect(wrapper.findAll<HTMLInputElement>(".code-box")[0].element.value).toBe("");
    await wrapper.findAll(".code-box")[0].setValue("2580");
    expect(wrapper.findAll<HTMLInputElement>(".code-box").map((box) => box.element.value)).toEqual(["2", "5", "8", "0"]);
  });
  it("stays what it was when the screen did not take it", async () => {
    const wrapper = open({ code: true, screen: true });
    answers = () => new Error("gone");
    await wrapper.find("#lock-code-change").trigger("click");
    await type(wrapper, "9999");
    await wrapper.find("form").trigger("submit");
    await flushPromises();
    expect(useLockStore().wholeScreen).toBe(true);
    expect(wrapper.find("form").exists()).toBe(true);
  });
  it("goes only after a yes that names what opens", async () => {
    const wrapper = open({ code: true, screen: true, pages: [OFFICE.id] });
    await wrapper.find("#lock-code-remove").trigger("click");
    expect((question.value as any).detail).toContain("Whole screen, Office");
    answer(false);
    await flushPromises();
    expect(calls).toEqual([]);
    await wrapper.find("#lock-code-remove").trigger("click");
    answer(true);
    await flushPromises();
    expect(calls).toEqual([{ path: "screens/hall/lock/code", body: { code: null } }]);
    expect(useLockStore().summary).toBe("Off");
  });
});

describe("what it locks", () => {
  it("applies at once, by the page's id, and not in the layout", async () => {
    const wrapper = open({ code: true });
    await wrapper.find(`#lock-page-${OFFICE.id}`).trigger("click");
    await wrapper.find("#lock-screen").trigger("click");
    await flushPromises();
    expect(calls.map((call) => call.body.lock)).toEqual([{ screen: false, pages: [OFFICE.id] }, { screen: true, pages: [OFFICE.id] }]);
    expect(useLockStore().summary).toBe("Whole screen · Office");
    expect(JSON.stringify(useDocumentStore().document)).not.toContain("\"lock\"");
  });
  it("goes back when the add-on refuses", async () => {
    const wrapper = open({ code: true });
    answers = () => new Error("no");
    await wrapper.find("#lock-screen").trigger("click");
    await flushPromises();
    expect(useLockStore().wholeScreen).toBe(false);
  });
  it("locks the copy of a page that locks, and no empty page made from it", async () => {
    open({ code: true, pages: [OFFICE.id] });
    expect(duplicateEditorPage(OFFICE.id, false)).toBe(true);
    await flushPromises();
    const copy = useDocumentStore().document!.pages[2];
    expect(useLockStore().lock!.pages).toEqual([OFFICE.id, copy.id]);
    calls.length = 0;
    expect(duplicateEditorPage(OFFICE.id, true)).toBe(true);
    await flushPromises();
    expect(calls).toEqual([]);
  });

  it("tells the drawn screen which pages lock, so its Dock marks them as the screen does", () => {
    open({ code: true });
    const screen = useScreenStore().currentScreen!;
    const marked = () => lockedPages(screen);
    screen.lock = { code: true, screen: false, pages: [OFFICE.id], ready: true };
    expect(marked()).toEqual([OFFICE.id]);
    expect(useLockStore().locked(OFFICE.id)).toBe(true);
    screen.lock = { ...screen.lock, code: false };
    expect(marked()).toEqual([]);
  });
});

describe("a screen that cannot take a code now", () => {
  it("says so offline, and still lets you choose what locks", async () => {
    const wrapper = open({ code: true }, { online: false });
    expect(wrapper.find(".lock-notice").text()).toContain("offline");
    expect(wrapper.find(".lock-code").attributes("inert")).toBeDefined();
    await wrapper.find("#lock-screen").trigger("click");
    await flushPromises();
    expect(calls).toHaveLength(1);
  });
  it("asks for the update first on older firmware", () => {
    const wrapper = open({ ready: false });
    expect(wrapper.find(".lock-notice").text()).toContain("Update this screen first");
  });
});
