// A large cover tile's parts (media_large.h): on every size from the threshold up nothing overlaps or leaves the card.
#include <cassert>
#include <cstdio>
#include <vector>
#include "components/smart_display/media_large.h"
using media_large::Layout; using media_large::Metrics; using media_card::Rect;
static bool apart(const Rect &a, const Rect &b) { return a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0 || a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y; }
int main() {
  assert(media_large::shown(590, 324, 588, 324) && !media_large::shown(587, 400, 588, 324) && !media_large::shown(900, 323, 588, 324));
  int checked = 0;
  for (int dpi : {118, 133, 149, 170, 189, 210, 217, 294}) {
    const auto mm = [dpi](int n) { return (dpi * n + 12) / 25; };
    const auto px = [dpi](int n) { return n * dpi / 170; };
    const int pad = px(12) + 1;
    for (int w = mm(100); w <= mm(220); w += mm(15)) for (int h = mm(55); h <= mm(130); h += mm(15))
      for (int keys : {0, 1, 3}) for (bool volume : {false, true}) for (bool line : {false, true}) for (int lines : {1, 2}) {
        Metrics m;
        m.width = w - 2 * pad; m.height = h - 2 * pad; m.margin = std::max(0, mm(4) - pad); m.gap = px(14); m.space = mm(3);
        m.key = px(66); m.play = px(84); m.bar = px(6); m.icon = px(26); m.name_h = px(25); m.line_h = line ? px(19) : 0;
        m.title_h = px(63); m.artist_h = px(32); m.keys = keys; m.primary = keys == 3 ? 1 : keys - 1; m.volume = volume;
        const Layout l = media_large::layout(m, lines, true);
        const std::vector<Rect> parts{l.icon, l.name, l.line, l.title, l.artist, l.bar, l.minus, l.plus, l.keys[0], l.keys[1], l.keys[2]};
        for (size_t i = 0; i < parts.size(); ++i) {
          const auto &a = parts[i];
          if (a.w <= 0 || a.h <= 0) continue;
          assert(a.x >= 0 && a.y >= 0 && a.right() <= m.width && a.bottom() <= m.height);
          for (size_t j = i + 1; j < parts.size(); ++j) assert(apart(a, parts[j]));
        }
        assert(l.words_w >= mm(20));
        ++checked;
      }
  }
  std::printf("media_large: %d layouts\n", checked);
}
