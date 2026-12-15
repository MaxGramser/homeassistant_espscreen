// The firmware's pixels on a canvas of the editor, without another canvas in between. The frame stands in the firmware's
// own memory (ImageData over it), and a piece of it is written straight where it is kept.
//
// Never draw one canvas from another that is written again at once: Safari queues the drawing and writes the pixels
// first, so a card got the pixels of the page after it (an iPhone, 2026-12-13: 894 of 900 pieces, none in Chrome). These
// canvases are kept in memory the processor reads (`willReadFrequently`), where each write is done when it returns; they
// are many and small, and no work for the graphics card.

import { letGo } from "./canvas-room";

/** A canvas's pen for writing pixels. */
export const pen = (canvas: HTMLCanvasElement) => canvas.getContext("2d", { willReadFrequently: true });

export type Rect = { x: number; y: number; w: number; h: number };
/** A piece of the frame onto a canvas, made its size. */
export function cut(frame: ImageData, { x, y, w, h }: Rect, canvas: HTMLCanvasElement) {
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== h) canvas.height = h;
  pen(canvas)?.putImageData(frame, -x, -y, x, y, w, h);
  return canvas;
}
/** The frame with the places of its cards filled with the colour beside each: the page they stand on. */
export function without(frame: ImageData, cards: Rect[]): ImageData {
  const { width, height } = frame, bare = new ImageData(new Uint8ClampedArray(frame.data), width, height);
  const pixels = new Uint32Array(bare.data.buffer);
  for (const { x, y, w, h } of cards) {
    const ground = pixels[Math.min(height - 1, y + (h >> 1)) * width + Math.max(0, x - 1)]!;
    for (let row = Math.max(0, y); row < Math.min(height, y + h); row++) pixels.fill(ground, row * width + Math.max(0, x), row * width + Math.min(width, x + w));
  }
  return bare;
}
/** A picture that was kept (model/face-cache.ts) on a canvas of its own; null for one that no longer reads. */
export async function unfold({ blob, width, height }: { blob: Blob; width: number; height: number }): Promise<HTMLCanvasElement | null> {
  const picture = await createImageBitmap(blob).catch(() => null);
  if (!picture) return null;
  const canvas = document.createElement("canvas");
  canvas.width = width; canvas.height = height;
  pen(canvas)?.drawImage(picture, 0, 0);
  picture.close?.();
  return canvas;
}
/** The pixels of a PNG the app drew (base64, components/AppPreview.vue). */
export async function pixelsOf(png: string): Promise<ImageData> {
  const picture = new Image(), canvas = document.createElement("canvas");
  try {
    picture.src = `data:image/png;base64,${png}`;
    await picture.decode();
    canvas.width = picture.naturalWidth; canvas.height = picture.naturalHeight;
    const draw = pen(canvas)!;
    draw.drawImage(picture, 0, 0);
    return draw.getImageData(0, 0, canvas.width, canvas.height);
  } finally { letGo(canvas); }
}
