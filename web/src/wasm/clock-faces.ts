// The screensaver clock's faces of the clock library as the firmware draws them (docs/CLOCK_FACES.md): one preview of
// the firmware, made for the glass's shape, draws a face over the whole glass (firmware_preview.cpp preview_clock_face)
// and the editor shows those pixels as the face's picture. There is one drawing of every face, the screen's own: the
// editor draws none of the library's faces itself.
import type { FirmwarePreviewModule } from "./firmware_preview.js";
import { loadFirmware } from "./load";

export type FaceShape = { width: number; height: number; dpi: number; columns: number; rows: number };
/** 0 light, 1 dark, 2 the screen's own (SaverFace's look). */
export type FaceLook = 0 | 1 | 2;

// The preview that draws the faces: made again for another glass or another language, never more than one.
let drawer: { key: string; module: Promise<FirmwarePreviewModule | null> } | undefined;
// The pictures made so far, by glass, language, face, look and minute: a face changes only with the minute.
const pictures = new Map<string, string>();
// One face at a time: the preview has one glass.
let queue: Promise<unknown> = Promise.resolve();
// Fewer pixels than the glass: a picture stands small in the editor, the 10.1-inch's 1280 px would be four times more.
const LONGEST = 480;

function moduleFor(shape: FaceShape, language: string) {
  const key = `${shape.width}x${shape.height}@${shape.dpi}/${shape.columns}x${shape.rows}:${language}`;
  if (drawer?.key !== key) {
    drawer = {
      key,
      module: loadFirmware().then((module) => {
        if (!module._preview_clock_face || !module._preview_init(shape.width, shape.height, shape.dpi, shape.columns, shape.rows)) return null;
        module.ccall("preview_language", "number", ["string"], [language]);
        return module;
      }).catch(() => null),
    };
  }
  return drawer.module;
}

function picture(module: FirmwarePreviewModule, shape: FaceShape, face: string, look: FaceLook, at: Date): string | null {
  module._preview_time(Math.floor(performance.now()), Math.floor(at.getTime() / 1000), -at.getTimezoneOffset() * 60);
  module._preview_render();
  const pointer = module.ccall("preview_clock_face", "number", ["string", "number"], [face, look]);
  if (!pointer || typeof document === "undefined") return null;
  const glass = document.createElement("canvas");
  glass.width = shape.width; glass.height = shape.height;
  const pen = glass.getContext("2d");
  if (!pen) return null;
  const pixels = new Uint8ClampedArray(module.HEAPU8.buffer, pointer, shape.width * shape.height * 4).slice();
  pen.putImageData(new ImageData(pixels, shape.width, shape.height), 0, 0);
  const scale = Math.min(1, LONGEST / Math.max(shape.width, shape.height));
  if (scale === 1) return glass.toDataURL("image/png");
  const small = document.createElement("canvas");
  small.width = Math.round(shape.width * scale); small.height = Math.round(shape.height * scale);
  const brush = small.getContext("2d");
  if (!brush) return null;
  brush.imageSmoothingQuality = "high";
  brush.drawImage(glass, 0, 0, small.width, small.height);
  return small.toDataURL("image/png");
}

/** The face's picture as a data URL, drawn by the firmware for this glass and minute; null where the preview cannot
 * draw it (a browser without WebAssembly, a preview built before the export, the tests). */
export function clockFacePicture(shape: FaceShape, language: string, face: string, look: FaceLook, at: Date): Promise<string | null> {
  const key = `${shape.width}x${shape.height}@${shape.dpi}:${language}:${face}:${look}:${at.getHours()}:${at.getMinutes()}`;
  const known = pictures.get(key);
  if (known) return Promise.resolve(known);
  const made = queue.then(async () => {
    const module = await moduleFor(shape, language);
    if (!module) return null;
    try {
      const url = picture(module, shape, face, look, at);
      if (url) pictures.set(key, url);
      return url;
    } catch {
      return null;
    }
  });
  queue = made.catch(() => null);
  return made;
}
