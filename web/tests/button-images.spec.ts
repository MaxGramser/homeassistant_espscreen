import { describe, expect, it } from "vitest";
import { buttonImageUrl, cssUrl } from "../src/stores/buttonImages";

describe("a button's photo in the editor (docs/BUTTON.md, A picture)", () => {
  it("is asked for relative to the page, and handed to CSS whole, so a built stylesheet in assets/ finds it", () => {
    const url = buttonImageUrl("0ac5637cc8dedd10", { width: 488, height: 128, align: "left" });
    expect(url).toBe("api/button-images/0ac5637cc8dedd10?w=488&h=128&align=left");
    // Behind Home Assistant's ingress the page has a path of its own: the photo keeps it.
    expect(cssUrl(url, "https://ha.example/api/hassio_ingress/abc123/")).toBe(
      'url("https://ha.example/api/hassio_ingress/abc123/api/button-images/0ac5637cc8dedd10?w=488&h=128&align=left")');
    expect(cssUrl(url)).toBe(`url("${new URL(url, document.baseURI).href}")`);
  });
});
