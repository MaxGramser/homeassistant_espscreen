// A menu that closes gives the focus back to its button, unless an item of it put the focus in a field (Rename) or another
// menu took it (components/ui/menu-focus.ts): taking it back undid what the item was chosen for.
import { afterEach, describe, expect, it } from "vitest";
import { keepsFocus } from "../src/components/ui/menu-focus";

const closing = () => new Event("closeAutoFocus", { cancelable: true });
afterEach(() => { document.body.innerHTML = ""; });

describe("the focus after a menu closes", () => {
  it("goes back to the menu's button when nothing else took it", () => {
    document.body.innerHTML = "<button id='more'></button>";
    document.getElementById("more")!.focus();
    const event = closing();
    keepsFocus(event);
    expect(event.defaultPrevented).toBe(false);
  });
  it("stays in a field an item of the menu put it in", () => {
    document.body.innerHTML = "<button id='more'></button><input id='title' />";
    document.getElementById("title")!.focus();
    const event = closing();
    keepsFocus(event);
    expect(event.defaultPrevented).toBe(true);
  });
  it("stays in a menu opened meanwhile", () => {
    document.body.innerHTML = "<div role='menu'><button id='item'></button></div>";
    document.getElementById("item")!.focus();
    const event = closing();
    keepsFocus(event);
    expect(event.defaultPrevented).toBe(true);
  });
});
