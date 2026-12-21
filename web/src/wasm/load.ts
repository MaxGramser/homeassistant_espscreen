import type { FirmwarePreviewModule } from "./firmware_preview.js";
import { firmware, fonts } from "virtual:firmware-preview-files";
import { arriving } from "../model/arrival";
import { profileOf, type GlassKind, type GlassTheme } from "../model/preview";
import { outNow } from "../api";
import { noAnswer } from "../model/within";

// A plugin's own code for the preview (docs/EMULATOR_ARCHITECTURE.md, "Plugins"): a module the add-on checked and
// handed over (stores/plugin-code.ts), built for this preview (web/wasm/build_plugin.py).
export type PluginCode = { id: string; bytes: Uint8Array };

// The files as the build ships them, gzipped (vite.config.ts packedFirmware), unpacked here; as they are when they are
// not (npm run dev, the tests). Told by the first bytes: gzip starts 1f 8b, WebAssembly 00 61 73 6d.
export async function unpack(bytes: ArrayBuffer): Promise<ArrayBuffer> {
  const head = new Uint8Array(bytes, 0, Math.min(2, bytes.byteLength));
  if (head[0] !== 0x1f || head[1] !== 0x8b) return bytes;
  if (typeof DecompressionStream === "undefined") throw new Error("This browser cannot unpack the preview's firmware (it has no DecompressionStream).");
  return new Response(new Response(bytes).body!.pipeThrough(new DecompressionStream("gzip"))).arrayBuffer();
}

// A file as it comes in, each piece told (model/arrival.ts).
async function received(response: Response, came: (bytes: number) => void): Promise<ArrayBuffer> {
  const reader = response.body?.getReader?.();
  if (!reader) return response.arrayBuffer();
  const pieces: Uint8Array[] = [];
  for (let next = await reader.read(); !next.done; next = await reader.read()) { pieces.push(next.value); came(next.value.byteLength); }
  const whole = new Uint8Array(pieces.reduce((sum, piece) => sum + piece.byteLength, 0));
  let at = 0;
  for (const piece of pieces) { whole.set(piece, at); at += piece.byteLength; }
  return whole.buffer;
}
// A download of which nothing came in for this long will not come: it failed, and is asked again by the next. One that comes
// in slowly takes as long as it takes.
const STALLED = 15000;
// One download for every preview on the page, kept for the next one; one that failed is asked again by the next.
const kept = new Map<string, Promise<unknown>>();
function once<T>({ url, size }: { url: string; size: number }, made: (bytes: ArrayBuffer) => Promise<T> | T): Promise<T> {
  let found = kept.get(url) as Promise<T> | undefined;
  if (!found) {
    const { came, done, lost } = arriving(size);
    found = (async () => {
      const stop = new AbortController(), still = () => setTimeout(() => stop.abort(noAnswer()), STALLED);
      let timer = still(), file: ArrayBuffer, got = 0;
      try {
        const response = await fetch(url, { signal: stop.signal });
        if (!response.ok) throw new Error(`The preview's firmware did not load (${response.status} ${response.statusText}).`);
        file = await received(response, (bytes) => { clearTimeout(timer); timer = still(); got += bytes; came(bytes); });
      } catch (e) {
        // Given up here, and said in our words with what else was out (api.ts): a browser says only that it was ended.
        if (!stop.signal.aborted) throw e;
        console.warn(`load: ${url.split("/").pop()} stood still for ${STALLED / 1000} s at ${got} of ${size} bytes; out with it: ${outNow() || "nothing"}`);
        throw stop.signal.reason;
      } finally { clearTimeout(timer); }
      return made(await unpack(file));
    })();
    found.then(done, () => { lost(); kept.delete(url); });
    kept.set(url, found);
  }
  return found;
}
// A screen's tier of the firmware, as its own chip has it: a board with 4 MB of flash runs the lite one, whose cards
// differ (docs/MODULES.md). Each is its own binary with the script Emscripten wrote for it, which comes with the first
// preview and not with the editor: a main module that plugins link against brings all of Emscripten's runtime.
const SCRIPTS = { full: () => import("./firmware_preview.js"), lite: () => import("./firmware_preview_lite.js") };
type Tier = keyof typeof SCRIPTS;
// The binary compiled once: every screen of the overview runs a firmware of its own, and each is only a new memory.
const binaryOf = (tier: Tier) => once(firmware[tier], (bytes) => WebAssembly.compile(bytes));
// The glyphs and pictures of the one kind of glass that is drawn (web/wasm/preview_profiles.py): nine tenths of what the
// preview holds for every board together, and a screen needs its own alone.
const fontsOf = (profile: string) => once(fonts[profile] ?? { url: "", size: 0 }, (bytes) => new Uint8Array(bytes));

/** The files on their way before a preview asks for them: the editor knows it will need them while the add-on still says
 * which plugins' code goes with them. A download that fails is the preview's to say, not this one's. */
export function warmFirmware(glass: GlassKind) {
  const profile = profileOf(glass);
  if (profile) for (const file of [binaryOf(profile.tier as Tier), fontsOf(profile.key)]) file.catch(() => {});
}

// The letters of a screen's theme for one kind of glass, drawn by the app (theme_letters.py); nothing for a theme with the
// standard letters, and for an app that cannot draw them: then the theme stands in the standard letters.
const lettersOf = async (theme: GlassTheme | null | undefined, profile: string): Promise<Uint8Array | null> => {
  if (!theme?.letters) return null;
  const asked = new URLSearchParams({ screen: theme.screen, profile, key: theme.key });
  return once({ url: `api/plugins/theme-letters?${asked}`, size: 0 }, (bytes) => new Uint8Array(bytes)).catch(() => null);
};

/** The theme goes in before the glass is made: every style and widget is made from it once (web/wasm/firmware_preview.cpp). */
function wear(module: FirmwarePreviewModule, theme: GlassTheme | null | undefined, letters: Uint8Array | null) {
  if (!theme || !module._preview_theme_fonts) return;
  module.ccall("preview_theme", "number", ["string"], [JSON.stringify(theme.live)]);
  const room = letters?.length ? module._preview_theme_fonts(letters.length) : 0;
  if (room) module.HEAPU8.set(letters!, room);
}

// The firmware for a kind of glass, its fonts and its theme in place and the plugins' own code loaded into it: each plugin's module is
// written into the preview's own file system and linked from there. A module that does not link leaves a preview that
// cannot be trusted, so the firmware is made anew without that plugin, whose tiles then show as on a screen that lacks it.
export async function loadFirmware(glass: GlassKind, plugins: PluginCode[] = []): Promise<FirmwarePreviewModule> {
  const profile = profileOf(glass);
  if (!profile) throw new Error(`The preview knows no glass of ${glass.dpi} dpi (${glass.look}).`);
  const tier = profile.tier as Tier;
  const [compiled, pack, letters, { default: createModule }] = await Promise.all([binaryOf(tier), fontsOf(profile.key), lettersOf(glass.theme, profile.key), SCRIPTS[tier]()]);
  const module = await new Promise<FirmwarePreviewModule>((ready, fail) => {
    createModule({
      instantiateWasm(imports: WebAssembly.Imports, take: (instance: WebAssembly.Instance, module: WebAssembly.Module) => void) {
        WebAssembly.instantiate(compiled, imports).then((instance) => take(instance, compiled)).catch(fail);
        return {};
      },
    }).then(ready, fail);
  });
  const room = module.ccall("preview_fonts", "number", ["string", "number"], [profile.key, pack.length]) as number;
  if (!room) throw new Error(`The preview's fonts for ${profile.key} are not this firmware's.`);
  module.HEAPU8.set(pack, room);
  wear(module, glass.theme, letters);
  module.plugins = [];
  if (!module.FS || !module.loadDynamicLibrary) return module;
  for (const plugin of plugins) {
    const path = `/plugin-${plugin.id}.wasm`;
    try {
      module.FS.writeFile(path, plugin.bytes);
      await module.loadDynamicLibrary(path, { loadAsync: true, global: true, nodelete: true });
      module.plugins.push({ id: plugin.id, path });
    } catch {
      return loadFirmware(glass, plugins.filter((other) => other !== plugin));
    }
  }
  return module;
}

// Each plugin's setup(), as the screen's boot runs it: after _preview_init and before the first frame, so the plugins
// hear on_ready together. `language`: the screens' language, which picks the plugin's own texts.
export function startPlugins(module: FirmwarePreviewModule, language: string) {
  for (const plugin of module.plugins ?? []) module.ccall("preview_plugin", "number", ["string", "string", "string"], [plugin.path, plugin.id, language]);
}

/** The firmware this editor's preview runs, as one word: the name of its file, which a build names after its contents.
 * They hold the fingerprint of everything both tiers and their fonts are made from. A card the firmware drew is kept
 * by it (stores/faces.ts faceKey), so a new firmware never shows a card an earlier one drew. The name alone, never the
 * address it is fetched from: that differs between a home's own address, its address from outside and the phone app,
 * and a card one of them drew is kept for all of them (model/shared-faces.ts). */
export const firmwareMark = (address: string) => address.split(/[?#]/)[0]!.split("/").pop()!;
export const FIRMWARE_MARK: string = firmwareMark(firmware.full.url);
