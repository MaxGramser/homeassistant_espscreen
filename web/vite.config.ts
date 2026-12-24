import VueI18n from "@intlify/unplugin-vue-i18n/vite";
import vue from "@vitejs/plugin-vue";
import { readdirSync, readFileSync } from "node:fs";
import { basename, join } from "node:path";
import { defineConfig, type Plugin } from "vite";
import { pageTexts, TRANSLATIONS } from "./translations";
import { firmwareTheme } from "./firmware-theme";
import { packFirmware } from "./packed-firmware";
import { previewAgePlugin } from "./preview-age";

// Before vue-i18n's plugin compiles a file into the page's messages: only its page part goes in. Every language's
// `_meta` (its name, plural rule, whether it is checked) comes with the page as virtual:esp-screens-languages, so the
// editor knows the languages before it loads one.
const LANGUAGES_ID = "virtual:esp-screens-languages";
export function editorTexts(): Plugin {
  return {
    name: "esp-screens-editor-texts",
    enforce: "pre",
    resolveId: (id) => (id === LANGUAGES_ID ? `\0${LANGUAGES_ID}` : null),
    load(id) {
      if (id !== `\0${LANGUAGES_ID}`) return null;
      const languages: Record<string, unknown> = {};
      for (const name of readdirSync(TRANSLATIONS).filter((file) => file.endsWith(".json")).sort()) {
        this.addWatchFile(join(TRANSLATIONS, name));
        languages[name.slice(0, -".json".length)] = JSON.parse(readFileSync(join(TRANSLATIONS, name), "utf8"))._meta;
      }
      return `export default ${JSON.stringify(languages)};`;
    },
    transform(code, id) {
      if (!/[\\/]screen_manager[\\/]translations[\\/][^\\/?]+\.json$/.test(id)) return null;
      return { code: JSON.stringify(pageTexts(JSON.parse(code))), map: null };
    },
  };
}
// The firmware preview's files (web/src/wasm): the binary, and the glyphs and pictures of each kind of glass, of which a
// screen needs its own alone (src/wasm/fonts). They ship packed: the build writes them gzipped, each as an asset of its
// own, and the editor unpacks them itself (src/wasm/load.ts), so the download does not depend on what Home Assistant's
// ingress compresses (it compresses no WebAssembly) and the bundle in Git and in the image carries a third of it. Not
// `.gz` and no Content-Encoding: no server or proxy on the way unpacks it before the editor does. `npm run dev` and the
// tests take the files as they are; the loader tells the two apart by their first bytes. Packed the same on every
// machine (packed-firmware.ts), so the bundle in Git is the one CI builds.
//
// The app draws with the very same files for a browser that cannot (screen_manager/app/drawer/draw.mjs). It finds them in
// `drawer.json`, beside the page: which file is which, and Emscripten's script for each tier, which the browser gets as a
// chunk of the bundle and Node as it was written.
const FIRMWARE_ID = "virtual:firmware-preview-files";
// The two tiers of the firmware (web/wasm/toolchain.py TIERS), each built with its own modules.
const FIRMWARE = { full: "firmware_preview", lite: "firmware_preview_lite" };
const WASM = join(import.meta.dirname, "src/wasm");
const FONTS = join(WASM, "fonts");
export function packedFirmware(): Plugin {
  let build = false;
  const sent = new Map<string, string>();
  return {
    name: "esp-screens-packed-firmware",
    enforce: "pre",
    configResolved(config) { build = config.command === "build"; },
    // Emscripten's script names its binary for when it is not handed one, which would ship the unpacked file beside the
    // packed one; the loader always hands it the bytes, so in a build that name is only a name.
    transform(code, id) {
      const script = build && /[\\/]src[\\/]wasm[\\/](firmware_preview(?:_lite)?)\.js$/.exec(id)?.[1];
      if (!script) return null;
      const named = `new URL("${script}.wasm",import.meta.url).href`;
      if (!code.includes(named)) this.error(`${script}.js no longer names its binary as packedFirmware expects: the build would ship it unpacked as well`);
      return { code: code.replace(named, `"${script}.wasm"`), map: null };
    },
    resolveId: (id) => (id === FIRMWARE_ID ? `\0${FIRMWARE_ID}` : null),
    load(id) {
      if (id !== `\0${FIRMWARE_ID}`) return null;
      const files = [...Object.entries(FIRMWARE).map(([tier, name]) => ({ kind: "firmware", key: tier, name, path: join(WASM, `${name}.wasm`) })),
        ...readdirSync(FONTS).filter((file) => file.endsWith(".bin")).sort().map((file) => ({ kind: "fonts", key: basename(file, ".bin"), name: `fonts-${basename(file, ".bin")}`, path: join(FONTS, file) }))];
      const imports = build ? [] : files.map(({ path }, at) => `import file${at} from ${JSON.stringify(`${path}?url`)};`);
      // Each file's size as it is sent, so the editor can say how far its download is whatever a proxy on the way leaves out.
      const sizes: number[] = [];
      const links = files.map(({ name, path }, at) => {
        const source = build ? packFirmware(readFileSync(path)) : readFileSync(path);
        sizes[at] = source.byteLength;
        if (!build) return `file${at}`;
        sent.set(name, this.emitFile({ type: "asset", name: `${name}.bin`, source }));
        return `import.meta.ROLLUP_FILE_URL_${sent.get(name)}`;
      });
      if (build) for (const name of Object.values(FIRMWARE)) sent.set(`${name}.js`, this.emitFile({ type: "asset", name: `${name}-script.bin`, source: packFirmware(readFileSync(join(WASM, `${name}.js`))) }));
      const table = (kind: string) => `{ ${files.map((file, at) => (file.kind === kind ? `${JSON.stringify(file.key)}: { url: ${links[at]}, size: ${sizes[at]} }, ` : "")).join("")} }`;
      return [...imports, `export const firmware = ${table("firmware")};`, `export const fonts = ${table("fonts")};`].join("\n");
    },
    generateBundle() {
      if (!sent.size) return;
      const { profiles, plugin_abi } = JSON.parse(readFileSync(join(WASM, "renderer.json"), "utf8")) as { profiles: { key: string; tier: string }[]; plugin_abi?: string };
      const file = (name: string) => this.getFileName(sent.get(name)!);
      this.emitFile({ type: "asset", fileName: "drawer.json", source: `${JSON.stringify({
        firmware: Object.fromEntries(Object.entries(FIRMWARE).map(([tier, name]) => [tier, { binary: file(name), script: file(`${name}.js`) }])),
        fonts: Object.fromEntries(profiles.map(({ key }) => [key, file(`fonts-${key}`)])),
        profiles: profiles.map(({ key, tier }) => ({ key, tier })),
        // The number a plugin's module carries to be loaded into this firmware (stores/plugin-code.ts PREVIEW_NUMBER).
        plugin_abi,
      }, null, 1)}\n` });
    },
  };
}

// vue-i18n compiles every text while building (app 0.2.90), so the page runs its runtime-only build without the message
// compiler, and no text is compiled in the browser. A text it can't read stops the build (tools/i18n.py check says so
// first). `runtimeOnly: false` for the tests, which add texts of their own.
export const translations = (runtimeOnly = true) =>
  VueI18n({ include: [join(TRANSLATIONS, "*.json")], runtimeOnly, compositionOnly: true, fullInstall: true, dropMessageCompiler: runtimeOnly });

// The add-on serves the built page from screen_manager/app/static behind Home Assistant ingress,
// which lives on a sub path with a token. Everything is relative so the page works there and on
// a bare http://127.0.0.1:8099 (SCREEN_DEV). The Python server keeps serving /api; only the static
// files change. `npm run dev` proxies /api to a running server (the demo home or SCREEN_DEV).
export default defineConfig({
  base: "./",
  plugins: [editorTexts(), packedFirmware(), firmwareTheme(), previewAgePlugin(), translations(), vue()],
  // No vue-i18n devtools in the build; its other switches come from the plugin above.
  define: { __INTLIFY_PROD_DEVTOOLS__: false },
  build: {
    outDir: "../screen_manager/app/static",
    emptyOutDir: false,
    // The oldest browser the editor starts in: the Safari of an iPad that gets no newer one (an iPad Air 2, iPadOS 15). It
    // cannot run the preview, so the app draws for it (docs/EMULATOR_ARCHITECTURE.md, "Who draws"). Naming Safari also
    // writes the prefixes it still wants (-webkit-user-select).
    target: ["es2022", "safari15.4"],
  },
  server: {
    port: 5173,
    proxy: { "/api": { target: "http://127.0.0.1:8099", changeOrigin: false } },
    // The translations live beside the add-on, outside web/.
    fs: { allow: [".", "../screen_manager/translations", "../screen_manager/app/drawer"] },
  },
});
