#pragma once
// Where the lock's keypad stands (docs/LOCK.md): the sign, the dots, the line of words and the keys, on any glass.
//
// Three places. The whole glass, when the screen itself is locked. The page's own room, under its top bar and above its
// page bar, when a page is locked on a glass under 6.5 inches. And on a larger one a card over the dimmed page, as
// every dialog of the screen is: the sign, the page's name and the dots beside the keys, or above them on a glass that
// stands up. The first two are the alarm's keypad (alarm_panel::keypad_layout), with the sign above its dots where the
// glass has the room.
//
// Free of LVGL. tests/test_glass_lock.cpp lays every glass out and holds the keys to a finger's size.
#include <algorithm>
#include "alarm_panel.h"

namespace lock_layout {
using ui::Rect;
constexpr unsigned DOTS = 4;
constexpr int ERASE_KEY = 11, CLOSE_KEY = 9;  // beside the 0: what takes a digit back, and what leaves the keypad

struct Layout {
  Rect card;  // empty: the keypad stands on a ground of its own
  Rect sign;  // the room the lock's icon is centred in; empty: no room for it
  Rect name;  // the page's, on a card
  Rect dots, line;
  int dot = 16;
  Rect keys[12];
  int radius = 16;
};

// A card has the room from 6.5 inches on. No lite board (docs/MODULES.md) has such a glass, so there the compiler
// leaves out the card and the page under it.
inline bool on_card() {
#ifdef SD_TIER_LITE
  return false;
#else
  return ui::glass_tenths >= 65;
#endif
}

// On the glass from `top` to `bottom`, `width` wide.
inline Layout open(const alarm_panel::Metrics &m, int width, int top, int bottom) {
  Layout out;
  const int air = ui::px(m.large ? 14 : 6), g = m.gap();
  auto l = alarm_panel::keypad_layout(m, width, top + air, bottom - air, DOTS);
  int shift = 0;
  bool sign = true;
  if (l.beside) {
    shift = (m.icon_h + g) / 2;
  } else {
    // The sign, the dots and the keys as one block in the middle, where the keys leave the room for it.
    const int spare = l.dots.y - top - air + (bottom - air - l.keys[ERASE_KEY].bottom());
    sign = spare >= m.icon_h + g;
    if (sign) shift = (spare - m.icon_h - g) / 2 + top + air + m.icon_h + g - l.dots.y;
    for (auto &key : l.keys) key.y += shift;
  }
  l.dots.y += shift;
  l.line.y += shift;
  if (sign) out.sign = {l.dots.x, l.dots.y - g - m.icon_h, l.dots.w, m.icon_h};
  out.dots = l.dots;
  out.line = l.line;
  out.dot = l.dot;
  std::copy(std::begin(l.keys), std::end(l.keys), std::begin(out.keys));
  out.radius = std::min(m.radius(), l.keys[0].h / 3);
  return out;
}

// A card over the page, which is free down to `foot` (the Dock that stands there). `name_h`: the height of its name.
inline Layout card(const alarm_panel::Metrics &m, int width, int foot, int name_h) {
  Layout l;
  const int g = ui::px(12), pad = ui::px(26), air = ui::px(20), disc = ui::px(84);
  l.dot = ui::px(16);
  const bool beside = width > foot;
  const int head = disc + g + name_h + 2 * g + l.dot + g + m.text_h;
  const int room = foot - 2 * air - 2 * pad - (beside ? 0 : head + 2 * g);
  const int touch = m.least_key();
  const int kh = std::max(std::min(ui::mm(13), (room - 3 * g) / 4), touch);
  const int widest = (width - 2 * air - 2 * pad - 2 * g) / 3;
  const int kw = std::max(std::min({ui::mm(20), kh * 3 / 2, widest}), touch);
  const int keys_w = 3 * kw + 2 * g, keys_h = 4 * kh + 3 * g;
  const int side = beside ? std::max(keys_w * 8 / 10, ui::mm(38)) : keys_w;  // the column of the sign and the dots
  const int w = 2 * pad + keys_w + (beside ? side + pad : 0), h = 2 * pad + keys_h + (beside ? 0 : head + 2 * g);
  l.card = {(width - w) / 2, std::max(0, (foot - h) / 2), w, h};
  int y = beside ? (h - head) / 2 : pad;
  l.sign = {pad + (side - disc) / 2, y, disc, disc};
  y += disc + g;
  l.name = {pad, y, side, name_h};
  y += name_h + 2 * g;
  l.dots = {pad, y, side, l.dot};
  y += l.dot + g;
  l.line = {pad, y, side, beside ? 2 * m.text_h : m.text_h + g};
  const int x0 = beside ? w - pad - keys_w : pad, y0 = beside ? pad : pad + head + 2 * g;
  for (int i = 0; i < 12; ++i) l.keys[i] = {x0 + i % 3 * (kw + g), y0 + i / 3 * (kh + g), kw, kh};
  l.radius = std::min(ui::px(24), kh / 3);
  return l;
}
}  // namespace lock_layout
