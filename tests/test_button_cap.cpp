// A button's key on a lit glass, run: theme_lit.h `cap` (docs/BUTTON.md). Soft, the default: ink words and the icon in
// the colour on a pastel of it, readable. Bold: the words on a coloured key read at 3:1 at
// least (WCAG's rule for large and bold words): white on a colour that takes it, on the colour made up to two steps
// deeper where that is enough, dark on a colour too light for white. The editor's model/button-cap.ts answers the same
// for the same colours (web/tests/button-cap.spec.ts).
#define GLASS_NEVER_INK
#define THEME_TEST
#include "../components/smart_display/theme.h"
#include "../components/smart_display/theme_lit.h"
#include "../components/smart_display/theme_parts.h"
#include <cassert>
#include <cstdio>

int main() {
  // Home Assistant's theme colours (the add-on's meter.COLORS), each with the ink it must get.
  struct Case { const char *name; uint32_t color; uint32_t ink; };
  const Case cases[] = {
      {"red", 0xF44336, 0xFFFFFF},    {"deep-orange", 0xFF6F22, 0xFFFFFF}, {"green", 0x4CAF50, 0xFFFFFF},
      {"blue", 0x2196F3, 0xFFFFFF},   {"indigo", 0x3F51B5, 0xFFFFFF},      {"purple", 0x926BC7, 0xFFFFFF},
      {"teal", 0x009688, 0xFFFFFF},   {"amber", 0xFFC107, 0x1C1C1C},       {"yellow", 0xFFEB3B, 0x1C1C1C},
      {"lime", 0xCDDC39, 0x1C1C1C},   {"orange", 0xFF9800, 0x1C1C1C},      {"light-blue", 0x03A9F4, 0xFFFFFF},
  };
  for (const bool dark : {false, true}) {
    theme::TestLook::set(dark, dark);
    for (const auto &c : cases) {
      const theme::Cap cap = theme::cap(int32_t(c.color), false, true);
      if (cap.ink != c.ink) { std::printf("%s: ink %06X, wanted %06X\n", c.name, cap.ink, c.ink); return 1; }
      assert(theme::contrast(cap.ink, cap.face) >= 3.0f);
      // A face is the colour or at most two steps of 18/255 deeper: the colour chosen stays the colour seen.
      assert(theme::lightness(cap.face) * 100 >= theme::lightness(c.color) * 75);
      // The foot is deeper than the face, and the face under a finger a shade deeper too.
      assert(theme::lightness(cap.foot) < theme::lightness(cap.face));
      assert(theme::lightness(theme::cap(int32_t(c.color), true, true).face) < theme::lightness(cap.face));
      assert(cap.sinks);
      // Soft, the default: a pastel of the colour with ink words and the icon in the colour, both readable on it.
      const theme::Cap soft = theme::cap(int32_t(c.color), false, false);
      if (theme::contrast(soft.ink, soft.face) < 4.5f || theme::contrast(soft.icon, soft.face) < 3.0f) {
        std::printf("%s soft (%s): words %.2f, icon %.2f\n", c.name, dark ? "dark" : "light", theme::contrast(soft.ink, soft.face),
                    theme::contrast(soft.icon, soft.face));
        return 1;
      }
      assert(soft.foot != soft.face);
    }
    // Every colour a button can have (meter.COLORS), both ways: readable.
    for (const uint32_t color : {0xF44336u, 0xE91E63u, 0x926BC7u, 0x6E41ABu, 0x3F51B5u, 0x2196F3u, 0x03A9F4u, 0x00BCD4u, 0x009688u, 0x4CAF50u,
                                 0x8BC34Au, 0xCDDC39u, 0xFFEB3Bu, 0xFFC107u, 0xFF9800u, 0xFF6F22u, 0x795548u, 0x9E9E9Eu, 0x607D8Bu}) {
      const theme::Cap bold = theme::cap(int32_t(color), false, true), soft = theme::cap(int32_t(color), false, false);
      if (theme::contrast(bold.ink, bold.face) < 3.0f || theme::contrast(soft.ink, soft.face) < 4.5f || theme::contrast(soft.icon, soft.face) < 3.0f) {
        std::printf("%06X (%s) does not read\n", color, dark ? "dark" : "light");
        return 1;
      }
    }
    // The neutral key: ink on the stepper's key, readable in both looks.
    // Pure white and pure black are themselves, soft or bold, with words that read and a foot apart from the face.
    for (const int32_t pure : {0xFFFFFF, 0x000000}) {
      for (const bool bold : {false, true}) {
        const theme::Cap p = theme::cap(pure, false, bold);
        assert(p.face == uint32_t(pure));
        assert(theme::contrast(p.ink, p.face) >= 7.0f && p.icon == p.ink);
        assert(p.foot != p.face);
      }
    }
    // Every key has a card's hairline, and it shows where the key would melt into the page: white by day, black at
    // night (docs/BUTTON.md).
    for (const int32_t key : {int32_t(theme::NEUTRAL), 0xFFFFFF, 0x000000, 0xF44336, 0xFFEB3B}) {
      for (const bool bold : {false, true}) assert(theme::cap(key, false, bold).rim == 1);
    }
    const uint32_t page = theme::hex(theme::PAGE);
    if (!dark) assert(theme::cap(0xFFFFFF, false, false).line != 0xFFFFFF && theme::cap(0xFFFFFF, false, false).line != page);
    else assert(theme::cap(0x000000, false, false).line != 0x000000 && theme::cap(0x000000, false, false).line != page);
    const theme::Cap n = theme::cap(theme::NEUTRAL, false);
    assert(n.face == theme::hex(theme::STEPPER_KEY));
    assert(theme::contrast(n.ink, n.face) >= 4.5f);
  }
  std::puts("PASS: button caps read in every colour, light and dark");
  return 0;
}
