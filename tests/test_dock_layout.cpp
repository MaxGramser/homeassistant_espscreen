// The Dock in numbers, run: every rule of components/smart_display/dock_layout.h on every glass that has a Dock (the sizes
// and densities of boards.json, lying and stood up), for one to twenty pages, as it stands and as it lies over the page.
#include "components/smart_display/dock_layout.h"
#include <cassert>
#include <cmath>
#include <cstdio>

struct Panel {
  const char *name;
  int width, height, dpi, line;  // line: the height of a page's name in the board's small face
};
// One of each size and density that has a Dock (screen_manager/app/boards.json, modules with "dock").
static const Panel GLASSES[] = {
    {"3.5 inch stood up, 144 dpi", 320, 480, 144, 17},  {"3.5 inch stood up, 165 dpi", 320, 480, 165, 19},
    {"3.5 inch lying, 144 dpi", 480, 320, 144, 17},     {"3.5 inch lying, 165 dpi", 480, 320, 165, 19},
    {"4 inch square, 170 dpi", 480, 480, 170, 19},      {"4 inch square, 172 dpi", 480, 480, 172, 19},
    {"7.5 inch paper stood up", 480, 800, 124, 14},     {"7 inch stood up", 480, 800, 133, 16},
    {"5 inch stood up", 480, 800, 187, 22},             {"4.3 inch stood up", 480, 800, 217, 24},
    {"reTerminal Sticky stood up", 480, 800, 235, 26},  {"10.1 inch stood up, 118 dpi", 600, 1024, 118, 13},
    {"7 inch 1024 stood up", 600, 1024, 170, 19},       {"4 inch 720 square", 720, 720, 255, 29},
    {"7 inch 720 stood up", 720, 1280, 210, 24},        {"5 inch 720 stood up", 720, 1280, 294, 34},
    {"7.5 inch paper lying", 800, 480, 124, 14},        {"7 inch lying", 800, 480, 133, 16},
    {"5 inch lying", 800, 480, 187, 22},                {"4.3 inch lying", 800, 480, 217, 24},
    {"reTerminal Sticky lying", 800, 480, 235, 26},     {"10.1 inch stood up, 149 dpi", 800, 1280, 149, 17},
    {"8 inch stood up", 800, 1280, 189, 22},            {"10.1 inch lying, 118 dpi", 1024, 600, 118, 13},
    {"7 inch 1024 lying", 1024, 600, 170, 19},          {"7 inch 720 lying", 1280, 720, 210, 24},
    {"5 inch 720 lying", 1280, 720, 294, 34},           {"10.1 inch lying, 149 dpi", 1280, 800, 149, 17},
    {"8 inch lying", 1280, 800, 189, 22},
};


using dock_layout::Kind;

int main() {
  int cases = 0;
  for (const auto &g : GLASSES) {
    ui::configure(g.dpi, "standard", g.width, g.height);
    const int margin = std::min(16, 16 * g.dpi / 170), gap = std::min(12, 12 * g.dpi / 170);
    for (int columns = 1; columns <= 7; ++columns) {
      if ((g.width - 2 * margin - (columns - 1) * gap) / columns < ui::mm(20) && columns > 1) continue;
      const dock_layout::Glass glass{g.width, g.height, margin, gap, columns, 42 * g.dpi / 170, 26 * g.dpi / 170, g.line};
      const int tile = (g.width - 2 * margin - (columns - 1) * gap) / columns;
      for (auto kind : {Kind::STANDS, Kind::OVER, Kind::PAPER}) {
        if (kind == Kind::STANDS && !dock_layout::large_enough()) continue;
        for (int pages = 1; pages <= 20; ++pages) {
          const auto s = dock_layout::shelf(glass, pages, kind);
          ++cases;
          // In the middle of the glass, off its foot, a small part of it.
          assert(std::abs(s.x - (g.width - s.x - s.w)) <= 1 && s.x >= 0);
          assert(s.y + s.h < g.height && s.y > 0 && s.h * 100 <= g.height * 30);
          // A whole number of tiles wide (the last pixels of a division are the margins'), or what the arrows leave of it.
          bool whole = std::abs(s.w - (g.width - 2 * margin)) <= 1;
          for (int k = 1; k <= columns; ++k) whole = whole || std::abs(s.w - (k * tile + (k - 1) * gap)) <= 1;
          assert(whole || (kind == Kind::STANDS && s.more && s.key));
          // Every page has its width, the icon and the name fit on the shelf, and the pages stand inside it.
          assert(s.cell >= ui::mm(12) || s.pages == 1);
          assert(s.name_y + g.line < s.h && s.icon_y < s.name_y);
          assert(s.from >= s.pad && s.from + s.window <= s.w - s.pad);
          assert(s.more == (s.belt() > s.window));
          // A finger beside the shelf means none of its pages, and one on it, its round ends too, always one.
          assert(s.page_at(-1, 0) == -1 && s.page_at(s.w, 0) == -1);
          assert(s.page_at(0, 0) == 0 && s.page_at(s.w - 1, s.most()) == s.pages - 1);
          for (int i = 0; i < s.pages; ++i) {
            const int gone = std::min(i * s.cell, s.most());
            assert(s.page_at(s.from + i * s.cell - gone + s.cell / 2, gone) == i);
          }
          if (!s.more) {
            assert(s.key == 0 && s.most() == 0);
            continue;
          }
          assert(s.step >= 1 && s.step * s.cell <= s.window);
          // The moving pages lie clear of the round corners, a pixel around them too, or each step draws the page below.
          const int cx = s.corner - (s.from - 1), cy = s.corner - (s.pad - 1);
          assert(cx <= 0 || cx * cx + cy * cy <= s.corner * s.corner);
          // One page at a time is no Dock.
          if (kind == Kind::STANDS) assert(s.step >= 2);
          // What tells the eye that there is more: an arrow a finger can hit, or half a page.
          if (kind == Kind::OVER) assert(s.key == 0 && s.window % s.cell > s.cell / 4 && s.window % s.cell < s.cell * 3 / 4);
          else assert(s.key >= ui::touch_min() && s.window % s.cell == 0);
        }
      }
      if (!dock_layout::large_enough()) continue;
      // What it takes of the tiles stays small, with more air above it than below.
      const auto s = dock_layout::shelf(glass, 5, Kind::STANDS);
      const int band = dock_layout::band(glass);
      assert(band - (g.height - s.y) >= g.height - s.y - s.h && band * 100 <= g.height * 26);
      if (columns == 4) std::printf("%s: %d of %d px, %d tiles wide\n", g.name, band, g.height, (s.w + gap) / (tile + gap));
    }
  }
  std::printf("dock layout: %d cases ok\n", cases);
}
