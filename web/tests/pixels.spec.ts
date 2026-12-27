// The firmware's pixels on the editor's canvases (model/pixels.ts): a piece cut from the frame, and the page without its
// cards. Straight from the firmware's memory, never by way of a canvas that is written again: Safari mixes the two up.
import { readdirSync, readFileSync } from "node:fs";
import { describe, expect, it, vi } from "vitest";
import { cut, without } from "../src/model/pixels";

const image = (width: number, height: number, at: (x: number, y: number) => number) => {
  const data = new Uint8ClampedArray(width * height * 4), words = new Uint32Array(data.buffer);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) words[y * width + x] = at(x, y);
  return { data, width, height } as ImageData;
};
const words = (picture: ImageData) => [...new Uint32Array(picture.data.buffer)];

describe("the firmware's pixels", () => {
  it("cuts a card from where it stands in the frame, at its own size", () => {
    const putImageData = vi.fn(), getContext = vi.fn(() => ({ putImageData }));
    const canvas = { width: 1, height: 1, getContext } as unknown as HTMLCanvasElement, frame = image(8, 6, () => 1);
    expect(cut(frame, { x: 2, y: 1, w: 4, h: 3 }, canvas)).toBe(canvas);
    expect([canvas.width, canvas.height]).toEqual([4, 3]);
    expect(putImageData).toHaveBeenCalledWith(frame, -2, -1, 2, 1, 4, 3);
    // A canvas the processor keeps: each write is done when it returns.
    expect(getContext).toHaveBeenCalledWith("2d", { willReadFrequently: true });
  });

  it("leaves a page with the colour beside each card in the card's place, and the frame as it was", () => {
    vi.stubGlobal("ImageData", class { constructor(public data: Uint8ClampedArray, public width: number, public height: number) {} });
    const frame = image(5, 3, (x, y) => (x >= 1 && x <= 2 && y === 1 ? 9 : 10 + x)), before = words(frame);
    expect(words(without(frame, [{ x: 1, y: 1, w: 2, h: 1 }]))).toEqual([10, 11, 12, 13, 14, 10, 10, 10, 13, 14, 10, 11, 12, 13, 14]);
    expect(words(frame)).toEqual(before);
  });

  it("leaves the console its round corner and its foot where an instrument stood", () => {
    vi.stubGlobal("ImageData", class { constructor(public data: Uint8ClampedArray, public width: number, public height: number) {} });
    // A console (1) with a round corner on the page (0) and a softened foot (2); 7 is what the instrument draws.
    const rows = ["1111111", "1177711", "1171711", "1177711", "1177711", "0117111", "0011111", "0002222"];
    const bare = without(image(7, 8, (x, y) => Number(rows[y]![x])), [{ x: 0, y: 0, w: 7, h: 8, clear: true }]);
    expect(words(bare).join("").match(/.{7}/g)).toEqual(["1111111", "1111111", "1111111", "1111111", "1111111", "0111111", "0011111", "0002222"]);
  });

  it("is the one way a drawn glass reaches a canvas", () => {
    // A canvas drawn from another canvas is only ever the last step, onto what is looked at (CanvasPicture.vue), or the
    // copy under a drag.
    const files = [...readdirSync("src/components").map((file) => `components/${file}`), "stores/faces.ts", "wasm/saver.ts", "drag/ghost.ts"].filter((file) => /\.(vue|ts)$/.test(file));
    const drawing = files.filter((file) => /drawImage\(/.test(readFileSync(`src/${file}`, "utf8")));
    expect(drawing.sort()).toEqual(["components/CanvasPicture.vue", "drag/ghost.ts"]);
  });
});
