// The choice of a thermostat's modes on every glass that has a console (components/smart_display/mode_menu.h): the card is
// whole, its keys are on it, apart from each other and large enough, wherever the ring stands.
#include <cassert>
#include <cstdio>
#include <string>

#include "../components/smart_display/mode_menu.h"

namespace {
struct Glass {
  const char *name;
  int w, h, dpi;
  bool compact;
};
constexpr Glass GLASSES[] = {
    {"3.5 inch", 320, 480, 165, true},   {"4 inch", 480, 480, 170, false},     {"4 inch, sharp", 720, 720, 255, false},
    {"4.3 inch", 480, 800, 217, false},  {"5 inch", 800, 480, 187, false},     {"5 inch, sharp", 720, 1280, 294, false},
    {"3.97 inch", 800, 480, 235, false}, {"7 inch", 800, 480, 133, false},     {"7 inch, sharp", 1024, 600, 170, false},
    {"8 inch", 800, 1280, 189, false},   {"10.1 inch", 800, 1280, 149, false},
};

void check(const mode_menu::Ask &ask, const mode_menu::Menu &m) {
  const int edge = mode_menu::edge();
  assert(m.card.x >= edge && m.card.right() <= ask.width - edge);
  assert(m.card.y >= edge && m.card.bottom() <= ask.height - edge);
  assert(m.disc >= ui::touch_min());
  for (int i = 0; i < ask.keys; ++i) {
    const auto a = m.key(i, ask.keys);
    assert(a.x >= 0 && a.right() <= m.card.w && a.y >= 0 && a.bottom() <= m.card.h);
    assert(a.w >= m.disc && a.h >= m.disc);
    for (int j = 0; j < i; ++j) {
      const auto b = m.key(j, ask.keys);
      assert(a.x >= b.right() || b.x >= a.right() || a.y >= b.bottom() || b.y >= a.bottom());
    }
  }
}
}  // namespace

int main() {
  for (const auto &g : GLASSES)
    for (const bool turned : {false, true}) {
      const int w = turned ? g.h : g.w, h = turned ? g.w : g.h;
      ui::configure(g.dpi, g.compact ? "compact" : "standard", g.w, g.h);
      int cut = 0;
      for (int keys = 2; keys <= 9; ++keys)
        for (const int letters : {5, 10, 18})  // "Auto", "Ventilator", "Verwarmen / koelen"
          for (const int x : {0, ui::mm(12), w / 2, w - ui::mm(12), w})
            for (const int y : {0, h / 4, h / 2, h}) {
              const int line = ui::px(17), key = ui::mm(6);
              const mode_menu::Ask ask{keys, letters * line * 45 / 100, line, w, h, x, y - key / 2, y + key / 2};
              const auto m = mode_menu::menu(ask);
              check(ask, m);
              // No room below, but there is above: it never lies over the key it belongs to.
              if (ask.top - ui::px(10) - m.card.h >= mode_menu::edge())
                assert(m.card.bottom() <= ask.top || m.card.y >= ask.bottom);
              if (m.beside && m.cell.w < m.disc + mode_menu::word_gap(true) + ask.word) ++cut;
              if (keys == 7 && letters == 18 && x == 0 && !y)
                printf("%-14s %4d x %4d: %d x %d, %s, keys of %d px\n", g.name, w, h, m.columns, m.rows,
                       m.beside ? "words beside" : "words under", m.disc);
            }
      if (cut) printf("%-14s %4d x %4d: %d arrangements with a word in dots\n", g.name, w, h, cut);
    }
  puts("mode menu: ok");
}
