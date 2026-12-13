import { describe, expect, it } from "vitest";
import { buttonImageUrl } from "../src/stores/buttonImages";

describe("a button's photo in the editor (docs/BUTTON.md, A picture)", () => {
  it("is asked for relative to the page, so it keeps the path of Home Assistant's ingress", () => {
    const url = buttonImageUrl("0ac5637cc8dedd10", { width: 488, height: 128, align: "left" });
    expect(url).toBe("api/button-images/0ac5637cc8dedd10?w=488&h=128&align=left");
  });
});
