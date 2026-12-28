// The screensaver as the firmware draws it, for the editor's pictures of it: one preview made for the open screen's
// glass, told what to show in the message the add-on sends a screen (screen_saver.py, op `saver`), and its glass copied.
// There is one drawing of every clock face, a plugin's too: the screen's own. (components/SaverPicture.vue shows them.)
import type { Glass } from "../composables/useScreenGlass";
import { cut } from "../model/pixels";
import type { FirmwarePreviewModule } from "./firmware_preview.js";
import { loadFirmware, startPlugins, type PluginCode } from "./load";
import { openSession, type Packet, type Session } from "./session";

export type SaverPacket = Packet & { op: "saver" };
export type SaverRoom = { glass: Glass; plugins: PluginCode[]; language: string };
type Drawer = { key: string; made: Promise<{ module: FirmwarePreviewModule; session: Session }>; told: string };

// A screen needs a layout before it takes any other message: a page with nothing on it.
const REVISION = "0000000000000001";
const EMPTY: Packet[] = [{ op: "begin", title: "", pages: 1, tiles: 0, home: 0, keepalive: 60 },
  { op: "page", p: 0, id: REVISION, title: "", home_control: false, excluded: false, items: [] }, { op: "commit" }];

// The preview that draws them, made again for another glass, language or set of plugins, and let go of a while after the
// last picture was asked for.
const KEEP_MS = 60000;
let drawer: Drawer | undefined;
let leaving: ReturnType<typeof setTimeout> | undefined;
const keyOf = ({ glass, plugins, language }: SaverRoom) =>
  [glass.board, glass.dpi, glass.look, glass.form ?? "", glass.width, glass.height, glass.inks, glass.dark, language, ...plugins.map((plugin) => plugin.id)].join("|");

function drawerFor(room: SaverRoom): Drawer {
  clearTimeout(leaving);
  leaving = setTimeout(() => { drawer = undefined; }, KEEP_MS);
  const key = keyOf(room);
  if (drawer?.key !== key) {
    const { glass, plugins, language } = room;
    drawer = { key, told: "", made: loadFirmware(glass, plugins).then((module) => {
      module._preview_inks?.(glass.inks);
      module._preview_shape?.(glass.form === "round" ? 1 : 0);
      if (!module._preview_init(glass.width, glass.height, glass.dpi, glass.columns, glass.rows)) throw new Error("no such glass");
      startPlugins(module, language);
      module.ccall("preview_language", "number", ["string"], [language]);
      module._preview_dark?.(glass.dark ? 1 : 0);
      const session = openSession(module);
      for (const packet of EMPTY) session.deliver(packet, REVISION);
      return { module, session };
    }) };
    drawer.made.catch(() => { drawer = undefined; });
  }
  return drawer;
}

// One picture at a time: the preview has one glass.
let queue: Promise<unknown> = Promise.resolve();
/** Draws what `packet` says onto `into` at the moment `at`; false where the preview cannot (no WebAssembly, no such glass). */
export function drawSaver(room: SaverRoom, packet: SaverPacket, at: Date, into: HTMLCanvasElement): Promise<boolean> {
  const drawn = queue.then(async () => {
    const mine = drawerFor(room), { module, session } = await mine.made, { width, height } = room.glass;
    module._preview_time(Math.floor(performance.now()), Math.floor(at.getTime() / 1000), -at.getTimezoneOffset() * 60);
    const said = JSON.stringify(packet);
    if (mine.told !== said) {
      module._preview_saver(0);
      session.deliver(packet, REVISION);
      mine.told = said;
    }
    if (!module._preview_saver(1)) return false;
    module._preview_render();
    cut(new ImageData(new Uint8ClampedArray(module.HEAPU8.buffer as ArrayBuffer, module._preview_frame(), width * height * 4), width, height), { x: 0, y: 0, w: width, h: height }, into);
    return true;
  });
  queue = drawn.catch(() => false);
  return queue as Promise<boolean>;
}
