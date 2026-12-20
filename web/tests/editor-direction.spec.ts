import { describe, expect, it } from "vitest";
import { addLanguage, editorDir, setEditorLanguage } from "../src/i18n";
import { editorDirection, labelDirection, paneWidth, paneWidthDelta } from "../src/model/editor-direction";

describe("editor direction", () => {
  it("recognises Hebrew without changing other languages", () => {
    expect(["he", "he-IL", "HE"].map(editorDirection)).toEqual(["rtl", "rtl", "rtl"]);
    expect(["en", "nl", "pt-BR", "zh-Hans"].map(editorDirection)).toEqual(["ltr", "ltr", "ltr", "ltr"]);
  });
  it("chooses each label direction from the first strong Hebrew or Latin character", () => {
    expect(["שלום עולם AC 2", "12:30 דוד", "(מזגן)", "₪ 120 מחיר", "\u200f123"].map(labelDirection)).toEqual(["rtl", "rtl", "rtl", "rtl", "rtl"]);
    expect(["AC 2 מזגן", "123", "", "12:30", "日本語", "\u200eשלום"].map(labelDirection)).toEqual(["ltr", "ltr", "ltr", "ltr", "ltr", "ltr"]);
  });
  it("updates document direction and restores LTR on fallback", async () => {
    addLanguage("he-IL", {}, { name: "Hebrew test", english: "Hebrew test", script: "hebrew", plural: "hebrew", checked: false });
    try {
      expect(await setEditorLanguage("he-IL")).toBe("he-IL");
      expect(editorDir()).toBe("rtl");
      expect(document.documentElement.dir).toBe("rtl");
      expect(document.documentElement.lang).toBe("he-IL");
      expect(await setEditorLanguage("not-a-language")).toBe("en");
      expect(editorDir()).toBe("ltr");
      expect(document.documentElement.dir).toBe("ltr");
    } finally {
      await setEditorLanguage("en");
    }
  });
  it("measures each panel from its fixed edge and mirrors physical arrows", () => {
    const bounds = { left: 100, right: 500 };
    expect(paneWidth("sidebar", "ltr", bounds, 250)).toBe(150);
    expect(paneWidth("sidebar", "rtl", bounds, 250)).toBe(250);
    expect(paneWidth("drawer", "ltr", bounds, 250)).toBe(250);
    expect(paneWidth("drawer", "rtl", bounds, 250)).toBe(150);
    for (const key of ["ArrowLeft", "ArrowRight"] as const) {
      const step = key === "ArrowRight" ? 16 : -16;
      expect(paneWidthDelta("sidebar", "ltr", key, 16)).toBe(step);
      expect(paneWidthDelta("sidebar", "rtl", key, 16)).toBe(-step);
      expect(paneWidthDelta("drawer", "ltr", key, 16)).toBe(-step);
      expect(paneWidthDelta("drawer", "rtl", key, 16)).toBe(step);
    }
  });
});
