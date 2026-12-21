import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import type { Plugin } from "vite";

type Look = { light: number; dark: number };
const grey = (value: number) => value << 16 | value << 8 | value;
const lightness = (color: number) => Math.floor(((color >> 16 & 255) * 299 + (color >> 8 & 255) * 587 + (color & 255) * 114) / 1000);

/** The roles as a glass of ink shows them (docs/PAPER.md, "The theme's ink table"), by the inks it prints with: theme.h's
 *  own rules read (the tone a role takes, the page's ground, the tone nearest a colour), each in the grey a panel puts it
 *  (paper_ink.h seen()). In two inks a tone is a raster of dots: the grey its dots come to. */
export function inkedRoles(theme: string, panel: string, roles: Record<string, Look>): Record<2 | 4, Record<string, Look>> {
  const body = theme.split("constexpr uint32_t ink_value(")[1]?.split("\n}")[0] ?? "", tones: Record<string, Look> = {};
  for (const [, name, dark, light] of body.matchAll(/case Ink::(\w+): return in_dark \? 0x([0-9A-F]{6}) : 0x([0-9A-F]{6})/g)) tones[name!] = { light: parseInt(light!, 16), dark: parseInt(dark!, 16) };
  const rest = /default: return in_dark \? 0x([0-9A-F]{6}) : 0x([0-9A-F]{6})/.exec(body);
  const own = Object.fromEntries([...(theme.split("InkOf INKS[] = {")[1]?.split("\n};")[0] ?? "").matchAll(/\{(\w+), Ink::(\w+)\}/g)].map((m) => [m[1], m[2]!]));
  const ground = /if \(([^)]*role == PAGE[^)]*)\) return ink_value\(greys\(\) \? Ink::(\w+) : Ink::(\w+), in_dark\)/.exec(theme);
  const near = [...(theme.split("constexpr uint32_t nearest_ink(")[1]?.split("\n}")[0] ?? "").matchAll(/l >= (\d+) \? 0x([0-9A-F]{6})/g)].map((m) => [Number(m[1]), parseInt(m[2]!, 16)] as const);
  const shown = /lvl == 0 \? (\d+) : lvl == 1 \? (\d+) : lvl == 2 \? (\d+) : (\d+)/.exec(panel.split("constexpr uint8_t seen(")[1] ?? "")?.slice(1).map(Number);
  const bands = /g >= (\d+) \? 3 : g >= (\d+) \? 2 : g >= (\d+) \? 1 : 0/.exec(panel)?.slice(1).map(Number);
  if (!tones.PAPER || !tones.SOFT || !rest || !own.LINE || !ground || near.length !== 3 || !shown || !bands) throw new Error("The firmware's ink table changed; update the editor theme reader");
  tones.FIRM = { dark: parseInt(rest[1]!, 16), light: parseInt(rest[2]!, 16) };
  const pages = new Set([...ground[1]!.matchAll(/role == (\w+)/g)].map((m) => m[1]));
  const nearest = (color: number) => near.find(([from]) => lightness(color) >= from)?.[1] ?? 0;
  const seen = (tone: number, inks: 2 | 4) => { const l = lightness(tone); return grey(inks === 2 ? l : shown[3 - bands.findIndex((from) => l >= from)] ?? shown[0]!); };
  const toned = (role: string, look: "light" | "dark", inks: 2 | 4) => {
    const ink = pages.has(role) ? ground[inks === 4 ? 2 : 3] : own[role];
    return ink ? tones[ink]![look] : nearest(roles[role]![look]);
  };
  const of = (inks: 2 | 4) => Object.fromEntries(Object.keys(roles).map((role) => [role, { light: seen(toned(role, "light", inks), inks), dark: seen(toned(role, "dark", inks), inks) }]));
  return { 2: of(2), 4: of(4) };
}

/** Read the firmware's one color table at build time; no second palette to maintain. The table is theme.h; how a
 *  tile's icon takes its state's colour on a glass that is lit is the lit stylesheet's (theme_lit.h, the firmware's
 *  docs/GLASS_KINDS.md). */
export function firmwareTheme(): Plugin {
  const id = "virtual:esp-screens-theme", path = fileURLToPath(new URL("../components/smart_display/theme.h", import.meta.url));
  const lit = fileURLToPath(new URL("../components/smart_display/theme_lit.h", import.meta.url));
  const panel = fileURLToPath(new URL("../components/paper_glass/paper_ink.h", import.meta.url));
  return {
    name: "esp-screens-firmware-theme",
    resolveId: (source) => source === id ? `\0${id}` : null,
    load(source) {
      if (source !== `\0${id}`) return;
      this.addWatchFile(path);
      this.addWatchFile(lit);
      this.addWatchFile(panel);
      const text = readFileSync(path, "utf8"), block = text.split("namespace ha {")[1].split("}  // namespace ha")[0];
      const ha = Object.fromEntries([...block.matchAll(/\b([A-Z_]+) = state_color\(0x([0-9A-F]{6})\)/g)].map((m) => [m[1], parseInt(m[2], 16)]));
      const roles = Object.fromEntries([...text.matchAll(/\/\* (\w+) \*\/\s+\{0x([0-9A-F]{6}), 0x([0-9A-F]{6})\}/g)]
        .map((m) => [m[1], { light: parseInt(m[2], 16), dark: parseInt(m[3], 16) }]));
      // An alert button's key colours (KEY_SWATCHES): its name, the key and the words on it.
      const keyBlock = text.split("KEY_SWATCHES[] = {")[1]?.split("};")[0] || "";
      const keys = [...keyBlock.matchAll(/\{"(\w+)", 0x([0-9A-F]{6}), 0x([0-9A-F]{6})\}/g)].map((m) => ({ name: m[1], key: parseInt(m[2], 16), text: parseInt(m[3], 16) }));
      const icon = /inline uint32_t icon\([\s\S]*?: mix\(color, 0x([0-9A-F]{6}), (\d+)\)/.exec(readFileSync(lit, "utf8"));
      if (!ha.AMBER || !roles.CARD || !icon || !keys.length) throw new Error("The firmware theme changed; update the editor theme reader");
      return `export default ${JSON.stringify({ ha, roles, paper: inkedRoles(text, readFileSync(panel, "utf8"), roles), keys, iconBase: parseInt(icon[1], 16), iconWeight: Number(icon[2]) })};`;
    },
  };
}
