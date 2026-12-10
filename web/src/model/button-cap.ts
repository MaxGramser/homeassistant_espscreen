// A button's key (docs/BUTTON.md) as the glass paints it: theme_lit.h `cap`, ported for the mockup, which draws the light
// look. Neutral (no colour): the stepper's key on a grey foot, words in ink and the icon in the screen's blue. Soft (a
// colour, the default): a pastel of it, ink words that read at 4.5:1 and the icon in the colour at 3:1. Bold: white words where they read at 3:1 (WCAG's rule for large and bold words) on the colour or on it made up to
// two steps deeper, which the face then takes; dark words on a colour too light for that. Tested by
// tests/button-cap.spec.ts, against the same colours as the firmware's tests/test_button_cap.cpp.
import theme from "virtual:esp-screens-theme";
import rules from "./page-rules.json";

/** theme.h mix: `amount` of 255 of the first colour, the rest of the second, channel by channel. */
export const mix = (first: number, second: number, amount: number) => [16, 8, 0].reduce((out, shift) => {
  const a = (first >> shift) & 255, b = (second >> shift) & 255;
  return out | ((((a * amount + b * (255 - amount)) * 0x8081) >>> 23) << shift);
}, 0);
/** theme.h luminance and contrast: WCAG's, 1 to 21. */
export function luminance(color: number) {
  const weights = [0.2126, 0.7152, 0.0722];
  return weights.reduce((out, weight, i) => {
    const c = ((color >> (16 - 8 * i)) & 255) / 255;
    return out + weight * (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4);
  }, 0);
}
export const contrast = (a: number, b: number) => {
  const x = luminance(a), y = luminance(b);
  return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
};

export type Cap = { top: number; face: number; foot: number; ink: number; soft: number; icon: number; line: number; rim: number };
const WHITE = 0xffffff, BLACK = 0x000000, DARK_WORDS = 0x1c1c1c;

// theme_lit.h's tint and icon in the light look: the colour over white, and the colour a touch darker.
const tint = (color: number, amount: number) => mix(color, WHITE, amount);
const iconOf = (color: number) => mix(color, 0x333333, 205);

/** The neutral key: no colour of its own. */
export const NEUTRAL = -1;

/** A key of this colour (0xRRGGBB, or NEUTRAL), standing (`down` false) or under a finger; `bold`: the colour itself as
 * its face, else a pastel of it. Pure white and pure black are themselves. */
export function cap(color: number, down = false, bold = false): Cap {
  const role = (name: keyof typeof theme.roles) => theme.roles[name].light;
  const neutral = color < 0, white = color === WHITE, black = color === BLACK, pure = white || black;
  let face = role("STEPPER_KEY"), ink: number, soft: number, icon: number;
  if (neutral) { ink = role("INK"); soft = role("MUTED"); icon = role("ACCENT"); }
  else if (pure) { face = color; ink = soft = icon = white ? DARK_WORDS : WHITE; }
  else if (!bold) {
    ink = role("INK"); soft = role("MUTED"); icon = iconOf(color);
    let amount = 56;
    face = tint(color, amount);
    while (amount > 16 && contrast(ink, face) < 4.5) face = tint(color, (amount -= 8));
    for (let step = 0; step < 6 && contrast(icon, face) < 3; step++) icon = mix(BLACK, icon, 40);
  } else {
    let deeper = color;
    for (let step = 0; step < 2 && contrast(WHITE, deeper) < 3; step++) deeper = mix(BLACK, deeper, 18);
    face = color;
    if (contrast(WHITE, deeper) >= 3) { face = deeper; ink = WHITE; } else ink = DARK_WORDS;
    soft = icon = ink;
  }
  const strong = pure || (bold && !neutral);
  if (down) face = black ? mix(WHITE, face, 22) : mix(BLACK, face, 14);
  const top = down || pure ? face : mix(WHITE, face, strong ? 26 : 0);
  const foot = neutral ? mix(BLACK, face, 52) : black ? 0x404040 : white ? 0xbdbdbd : bold ? mix(BLACK, face, 92) : tint(color, 130);
  // The light look: a line round the neutral key and round white, where they would melt into the page.
  const lined = neutral || white;
  return { top, face, foot, ink, soft, icon, line: lined ? role("LINE") : foot, rim: lined ? 1 : 0 };
}

const PURE: Record<string, number> = { white: WHITE, black: BLACK };
/** A colour by its name (the add-on's button.COLORS), NEUTRAL for none. */
export const buttonColor = (name?: string) => {
  if (!name) return NEUTRAL;
  if (name in PURE) return PURE[name];
  const value = (rules.meter.colors as Record<string, string>)[name];
  return value ? parseInt(value.slice(1), 16) : NEUTRAL;
};
/** Pure white and pure black are always themselves: bold says nothing for them. */
export const pureColor = (name?: string) => Boolean(name && name in PURE);
export const hex = (color: number) => `#${color.toString(16).padStart(6, "0")}`;
