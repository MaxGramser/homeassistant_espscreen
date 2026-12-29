#pragma once
// Where the choice of a thermostat's modes stands and how its keys are arranged (spot_modes.cpp draws it): a card that
// is whole on every glass, near the key that opened it. Round keys with their word under them where the glass has the
// height for that; on lower glass the word stands beside a smaller key, in as many columns as that takes. A key is
// never smaller than a finger needs. Free of LVGL and of thermostats; tests/test_mode_menu.cpp proves it on every size.
#include <algorithm>
#include <initializer_list>

#include "rect.h"
#include "ui_scale.h"

namespace mode_menu {
struct Ask {
  int keys = 0;               // how many there are
  int word = 0, line = 0;     // the longest word's width, and the height of a line of them
  int width = 0, height = 0;  // the glass
  int x = 0;                  // the middle of the key that opened it, and that key's top and bottom
  int top = 0, bottom = 0;
};

struct Menu {
  ui::Rect card;        // on the glass
  int disc = 0;         // how wide a round key is
  bool beside = false;  // the word stands beside its key, not under it
  int columns = 1, rows = 1, pad = 0, step_y = 0;
  ui::Rect cell{};  // the first key with its word, on the card

  // The place of key `i` of `keys`, on the card: what a finger hits. A last row of round keys that is not full stands
  // in the middle; words in columns keep to their columns.
  ui::Rect key(int i, int keys) const {
    const int row = i / columns, held = std::min(columns, keys - row * columns);
    const int in = beside ? 0 : (columns - held) * cell.w / 2;
    return {pad + in + (i % columns) * cell.w, pad + row * step_y, cell.w, cell.h};
  }
};

inline int edge() { return ui::px(12); }
inline int word_gap(bool beside) { return ui::px(beside ? 10 : 6); }

inline Menu arranged(const Ask &ask, bool beside, int disc, int columns) {
  Menu m;
  m.disc = disc;
  m.beside = beside;
  m.columns = columns;
  m.rows = (ask.keys + columns - 1) / columns;
  m.pad = ui::px(beside ? 12 : 18);
  m.cell.w = beside ? disc + word_gap(true) + ask.word + ui::px(12) : std::max(disc, ask.word) + ui::px(16);
  m.cell.h = beside ? std::max(disc, ask.line) : disc + word_gap(false) + ask.line;
  m.step_y = m.cell.h + ui::px(beside ? 6 : 16);
  m.card.w = columns * m.cell.w + 2 * m.pad;
  m.card.h = m.rows * m.step_y - (m.step_y - m.cell.h) + 2 * m.pad;
  return m;
}

// The first arrangement that is whole on the glass, the most comfortable one first; the fewest rows of round keys, and
// the fewest columns of words. Where not even the last is, its words give way (`cell.w`), never a key.
inline Menu fitted(const Ask &ask) {
  const int wide = ask.width - 2 * edge(), high = ask.height - 2 * edge();
  const auto fits = [&](const Menu &m) { return m.card.w <= wide && m.card.h <= high; };
  const int full = std::max(ui::mm(11), ui::px(48)), least = ui::touch_min();
  for (const int disc : {full, ui::mm(9)})
    for (int rows = 1; rows <= ask.keys; ++rows) {
      const Menu m = arranged(ask, false, disc, (ask.keys + rows - 1) / rows);
      if (fits(m)) return m;
    }
  for (const int disc : {ui::mm(9), least})
    for (int columns = 1; columns <= ask.keys; ++columns) {
      const Menu m = arranged(ask, true, disc, columns);
      if (fits(m)) return m;
    }
  int columns = 1;
  while (columns < ask.keys && arranged(ask, true, least, columns).card.h > high) ++columns;
  Menu m = arranged(ask, true, least, columns);
  m.cell.w = (std::min(m.card.w, wide) - 2 * m.pad) / columns;
  m.card.w = columns * m.cell.w + 2 * m.pad;
  return m;
}

// Under the key that opened it, over it where there is no room below, and always whole on the glass.
inline Menu menu(const Ask &ask) {
  Menu m = fitted(ask);
  const int air = ui::px(10), below = ask.bottom + air, above = ask.top - air - m.card.h;
  const bool under = below + m.card.h <= ask.height - edge();
  m.card.x = std::clamp(ask.x - m.card.w / 2, edge(), std::max(edge(), ask.width - edge() - m.card.w));
  m.card.y = under ? below : above >= edge() ? above : std::max(edge(), ask.height - edge() - m.card.h);
  return m;
}
}  // namespace mode_menu
