#pragma once
// A thermostat tile of more than one row (firmware 0.3.3): where its controls go under its head. Pure arithmetic,
// free of LVGL, so tests/test_climate_tile.cpp checks every shape on a PC; runtime_tiles.h draws it.
//
// Two groups with a clear order of importance. The temperature it is set to is the first: the number between a -
// and a + key. The modes are the second: one bar with a segment per mode, the one it is in filled in its colour.
// Off is not a mode on the bar; the tile's circle switches the thermostat on and off, as on a Home Assistant tile.
//
// The form follows the room under the head:
//  - **big**: the number large in the middle with the keys at its sides, the bar under it over the card's width.
//  - **row**: one row of a finger's height: the - number + stepper at the left, the bar at the right; on a card too
//    narrow for both, the bar under the stepper.
//  - **none**: no room for a finger's row; the head alone, and a tap opens the card.
// What gives first when the big form is short: the "now" line under the number (the head says it too), then the
// number's size, and where the form itself would go, half the air over the bar before that. A segment is never narrower
// than a finger; the caller asks for as many modes as `room` holds.
//
// The - and + fill the room at the number's sides (wide_key), as the mode bar fills the width under them: from the edge
// to a little air off the widest number this thermostat can show (and its "now" line), so a key is as wide as a finger
// can use and stands still while the number changes. Both are as wide, their height is what it was, and the number gives
// nothing for them: its face is chosen between the round keys first. Where that room makes less than a pill of a quarter
// wider than it is high, a key stays round.
//
// A second page brings the page bar, which takes a few pixels of every row. A tile does not change for that: beside_bar()
// lays it out as it would stand without the bar, as near as the room allows. The air over the mode bar gives for it, then
// the circle in the head (head_icon), and only then the "now" line or the number's size.
#include <algorithm>
#include <array>

#include "ui_scale.h"

namespace climate_tile {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
  bool empty() const { return w <= 0 || h <= 0; }
};

enum class Form : unsigned char { none, row, big };
constexpr int FACES = 3;
constexpr int SEGMENTS = 6;

struct Metrics {
  bool large = true;
  int touch = 48;                        // ui::touch_min() or the look's key, whichever is larger
  int gap = 8;
  // The target in the faces a board carries for it, largest first (setpoint digits, watch value, the control text):
  // line height and width. A width of 0: the face lacks a glyph of it.
  std::array<int, FACES> face_h{75, 45, 25};
  std::array<int, FACES> face_w{0, 0, 0};
  // The widest the number gets in each face between this thermostat's ends, and its "now" line: what the - and + stay
  // clear of. Never under face_w; 0 counts as face_w.
  std::array<int, FACES> most_w{0, 0, 0};
  int caption_w = 0;
  int caption_h = 19;                    // "Now 20.5°" under the number, value font
  int max_width = 740;                   // ui::control_max_width(): the reach of one hand
  int inset() const { return std::max(2, ui::px(large ? 4 : 3)); }   // a key inside the stepper, a segment inside the bar
  int air() const { return 2 * gap; }    // between a wide key and the widest number
  int stepper_max() const { return ui::px(large ? 250 : 170); }
};

struct Layout {
  Form form = Form::none;
  int face = -1;
  bool caption = false;
  Rect stepper;        // the row form's pill; empty in the big form, whose keys stand on their own
  Rect minus, plus, number, caption_box;
  Rect bar;            // empty when there are no modes to show
  int room = 0;        // how many segments the bar holds
};

// How many modes a bar `reach` wide holds: a finger's width per segment inside the bar's inset, at most `modes`, and
// none for fewer than two (a device with one mode has no bar: its circle is all it needs). The one rule for every
// thermostat's mode bar, under its -/+ ("Temperature and mode") and on its own ("Mode", firmware 0.19.0).
inline int bar_room(const Metrics &m, int reach, int modes) {
  const int room = modes >= 2 ? std::min(modes, (reach - 2 * m.inset()) / m.touch) : 0;
  return room >= 2 ? room : 0;
}

// The width of a bar holding `room` segments: the whole reach when it `stretches` (a card's width, under a big number
// or on its own), or a finger's width per segment beside a stepper or a name.
inline int bar_width(const Metrics &m, int reach, int room, bool stretches) {
  return room >= 2 ? (stretches ? reach : std::min(reach, room * m.touch + 2 * m.inset())) : 0;
}

// The segments of a bar holding `count` of them, each the same width.
inline std::array<Rect, SEGMENTS> segments(const Metrics &m, Rect bar, int count) {
  std::array<Rect, SEGMENTS> out{};
  count = std::clamp(count, 0, SEGMENTS);
  if (count == 0 || bar.empty()) return out;
  const int in = m.inset(), w = (bar.w - 2 * in) / count;
  for (int i = 0; i < count; ++i) out[i] = {bar.x + in + i * w, bar.y + in, w, bar.h - 2 * in};
  return out;
}

// The width of a - or + `key` high, at the two ends of `reach` with a text of `text` wide in the middle: a pill up to the
// text's air, or round where that is hardly wider than high.
inline int wide_key(const Metrics &m, int reach, int key, int text) {
  const int w = (reach - text) / 2 - m.air();
  return w * 4 >= key * 5 ? w : key;
}

// The big form with one face: the number, with its "now" line or not, over the bar with `air` between them.
inline int big_key(const Metrics &m, int body, int bar_room, int air) {
  return std::clamp(std::min(body - (bar_room >= 2 ? m.touch + air : 0), m.touch * 115 / 100), m.touch, m.touch * 2);
}
inline bool big_fits(const Metrics &m, int reach, int body, int bar_room, int face, bool caption, int air) {
  const int zone = body - (bar_room >= 2 ? m.touch + air : 0);
  return zone >= m.touch && m.face_w[face] > 0 && m.face_w[face] <= reach - 2 * big_key(m, body, bar_room, air) - 2 * m.gap &&
         m.face_h[face] + (caption ? m.caption_h : 0) <= zone;
}
inline Layout big(const Metrics &m, int x0, int reach, int top, int bottom, int bar_room, int face, bool caption, int air) {
  Layout l;
  const int body = bottom - top, t = m.touch, g = m.gap, key = big_key(m, body, bar_room, air);
  l.form = Form::big;
  l.face = face;
  l.caption = caption;
  // The number and the bar are one group in the middle of the room: a tall card (a ten-inch standing up)
  // does not stand its number at the top and its bar at the bottom with a field of white between them.
  const int block = m.face_h[face] + (caption ? m.caption_h : 0), lead = std::max(block, key);
  const int group = lead + (bar_room >= 2 ? air + t : 0), first = top + std::max(0, (body - group) / 2);
  const int wide = wide_key(m, reach, key, std::max({m.face_w[face], m.most_w[face], caption ? m.caption_w : 0}));
  l.minus = {x0, first + (lead - key) / 2, wide, key};
  l.plus = {x0 + reach - wide, l.minus.y, wide, key};
  l.number = {l.minus.right() + g, first + (lead - block) / 2, reach - 2 * wide - 2 * g, m.face_h[face]};
  if (caption) l.caption_box = {l.number.x, l.number.bottom(), l.number.w, m.caption_h};
  if (bar_room >= 2) { l.bar = {x0, std::min(bottom - t, first + lead + air), reach, t}; l.room = bar_room; }
  return l;
}

// The controls in the card's content, `width` wide, between `top` (under the head) and `bottom`. `modes`: how many
// modes the bar would like to show (0 for a setpoint only). `close`: two rows of controls may stand at half their gap.
inline Layout layout(const Metrics &m, int width, int top, int bottom, int modes, bool close = false) {
  Layout l;
  const int body = bottom - top, t = m.touch, g = m.gap, in = m.inset();
  if (body < t || width < 2 * t + g) return l;
  const int reach = std::min(width, m.max_width), x0 = (width - reach) / 2;
  const int bar_room = climate_tile::bar_room(m, reach, modes);
  // Big: the number zone above the bar. The largest face wins, with the "now" line if it fits and without it if
  // only then the face fits; a smaller face with its line comes after.
  for (const int air : {2 * g, g}) {
    if (bar_room < 2 && air == g) break;
    // The largest face with its line, then without it, then the smaller faces with their line and last without.
    static constexpr int TRIES[][2] = {{0, 1}, {0, 0}, {1, 1}, {2, 1}, {1, 0}, {2, 0}};
    for (const auto &tr : TRIES) {
      if (!big_fits(m, reach, body, bar_room, tr[0], tr[1] == 1, air)) continue;
      // The big form is for a card that has more than one row of room: its number has to stand taller than a key.
      if (m.face_h[tr[0]] + (tr[1] ? m.caption_h : 0) >= t + g) return big(m, x0, reach, top, bottom, bar_room, tr[0], tr[1] == 1, air);
      break;
    }
  }
  // Row: the stepper at the left, the bar at the right, on one line in the middle of the room.
  int face = -1;
  for (int f = 0; f < FACES; ++f)
    if (m.face_w[f] > 0 && m.face_h[f] <= t + ui::px(m.large ? 6 : 4)) { face = f; break; }
  if (face < 0) return l;
  const int key_in = t - 2 * in;
  const int step_min = 2 * key_in + 2 * in + m.face_w[face] + ui::px(m.large ? 12 : 6);
  if (step_min > reach) {
    // The widest face does not fit between the keys: try the smaller ones.
    for (int f = face + 1; f < FACES; ++f)
      if (m.face_w[f] > 0 && 2 * key_in + 2 * in + m.face_w[f] + ui::px(m.large ? 12 : 6) <= reach) { face = f; break; }
  }
  const int need = 2 * key_in + 2 * in + m.face_w[face] + ui::px(m.large ? 12 : 6);
  if (need > reach) return l;
  int room = climate_tile::bar_room(m, reach - need - g, modes);
  // A narrow card (one column, two rows) with no room for the bar beside the stepper puts it under the stepper,
  // where the card has the height for a second finger's row.
  const int between = close && body < 2 * t + g ? g / 2 : g;
  const bool two_lines = room < 2 && body >= 2 * t + between && climate_tile::bar_room(m, reach, modes) >= 2;
  if (two_lines) room = climate_tile::bar_room(m, reach, modes);
  const int bar_w = bar_width(m, reach, room, two_lines);
  const int step_w = two_lines ? reach : std::min(bar_w ? reach - bar_w - g : reach, std::max(need, m.stepper_max()));
  const int y = top + (body - (two_lines ? 2 * t + between : t)) / 2;
  l.form = Form::row;
  l.face = face;
  l.stepper = {x0, y, std::max(need, step_w), t};
  const int wide = wide_key(m, l.stepper.w - 2 * in, key_in, std::max(m.face_w[face], m.most_w[face]));
  l.minus = {x0 + in, y + in, wide, key_in};
  l.plus = {l.stepper.right() - in - wide, y + in, wide, key_in};
  l.number = {l.minus.right(), y + (t - m.face_h[face]) / 2, l.plus.x - l.minus.right(), m.face_h[face]};
  if (room >= 2) { l.bar = two_lines ? Rect{x0, y + t + between, bar_w, t} : Rect{x0 + reach - bar_w, y, bar_w, t}; l.room = room; }
  return l;
}

// The same beside a page bar: `alone` is the tile as it would stand without one.
inline Layout beside_bar(const Metrics &m, int width, int top, int bottom, int modes, const Layout &alone) {
  const int body = bottom - top, t = m.touch, g = m.gap;
  if (alone.form == Form::big && body >= t && width >= 2 * t + g) {
    const int reach = std::min(width, m.max_width), x0 = (width - reach) / 2, bar_room = climate_tile::bar_room(m, reach, modes);
    // The same number with its line, then without the line, then the next face. A number about as tall as its keys still
    // reads as the large form, in one of the two large faces.
    for (int f = alone.face; f < FACES; ++f)
      for (const bool caption : {true, false})
        for (const int air : {2 * g, g}) {
          if (caption && f == alone.face && !alone.caption) continue;
          if (m.face_h[f] + (caption ? m.caption_h : 0) < t + g && (f == FACES - 1 || m.face_h[f] * 10 < t * 9)) continue;
          if (big_fits(m, reach, body, bar_room, f, caption, air)) return big(m, x0, reach, top, bottom, bar_room, f, caption, air);
        }
  }
  return layout(m, width, top, bottom, modes, true);
}
// How near a layout beside a page bar is to the one without: its form and its modes first, then its number, then its line.
inline int near(const Layout &l, const Layout &alone) {
  return (l.form == alone.form ? 8 : 0) + ((l.room >= 2) == (alone.room >= 2) ? 4 : 0) + (l.face == alone.face ? 2 : 0) + (l.caption == alone.caption ? 1 : 0);
}
// The height of the circle in the head beside a page bar: `icon`, or smaller by just what brings the controls nearer to
// what they are without the bar, never less than the two lines beside it (`lines`). `body_top` says where the room under
// the head starts for a circle that high (tall_tile::layout).
template <class F> inline int head_icon(const Metrics &m, int width, int bottom, int modes, const Layout &alone, int icon, int lines, F &&body_top) {
  auto at = [&](int size) { return near(beside_bar(m, width, body_top(size), bottom, modes, alone), alone); };
  int best = icon, score = at(icon);
  for (int size = icon - 1; size >= lines; --size) if (const int s = at(size); s > score) { best = size; score = s; }
  return best;
}

}  // namespace climate_tile
