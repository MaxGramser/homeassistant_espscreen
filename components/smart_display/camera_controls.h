#pragma once
// A camera's controls (module camera_controls, tier full; docs/CAMERA.md, "Controls"): what the app found on the
// camera's device to steer and switch it with (camera_card.py, the `cc` block of its state message), and where the
// panel of its full view puts each part. Plain C++ without LVGL: module_camera_controls.cpp draws it, and
// tests/test_camera_controls.cpp proves the plan on every shape of glass.
//
// What it knows nothing of: Home Assistant's integrations (the app names every entity), the picture and its stream
// (the full view's, which asks area() for its room and never lays anything of LVGL over it: live_view.h).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace camera_controls {

// A switch of the camera: the role the app found it in decides its icon and how a finger works it.
enum class Kind : uint8_t { SWITCH = 0, SIREN = 1, PRIVACY = 2, LIGHT = 3 };
struct Switch {
  std::string entity, role, name;
  bool on = false;
  Kind kind = Kind::SWITCH;
};
struct Choice {
  std::string value, word;  // what Home Assistant is sent, what the screen shows
};
constexpr size_t MOST_SWITCHES = 8, MOST_CHOICES = 8;

struct Data {
  std::array<std::string, 4> move;  // up, down, left, right; "" where the camera has none
  std::string stop, home;           // with a stop a direction turns while held; the guard point in the pad's middle
  std::string zoom;                 // a number: min, max, step and where it stands
  float zoom_min = 0, zoom_max = 0, zoom_step = 1, zoom_value = 0;
  std::string zoom_in, zoom_out;    // or two keys held to zoom
  std::string presets, presets_name;  // a select of saved positions, and its name
  int preset = -1;
  std::vector<Choice> preset_list;
  std::string mode, mode_name;       // the day and night mode (a select), and its name
  int mode_chosen = -1;
  std::vector<Choice> modes;
  std::vector<Switch> switches;
  bool privacy = false;             // the privacy mode is on: the camera shows nothing
  bool panel = true;                // the panel beside the full view's picture
  uint8_t tile_keys = 0;            // 1 the directions on the tile, 2 with privacy

  bool can_move() const { return !move[0].empty() || !move[1].empty() || !move[2].empty() || !move[3].empty(); }
  bool held() const { return !stop.empty(); }  // a direction turns until the stop; without one a press is a step
  bool can_zoom() const { return (!zoom.empty() && zoom_max > zoom_min) || (!zoom_in.empty() && !zoom_out.empty()); }
  bool has_privacy() const {
    return std::any_of(switches.begin(), switches.end(), [](const Switch &s) { return s.kind == Kind::PRIVACY; });
  }
  bool any() const { return can_move() || can_zoom() || !modes.empty() || !preset_list.empty() || !switches.empty() || !home.empty(); }
};

// The four directions in the order the block names them, and the glyph each key carries.
enum Direction { UP = 0, DOWN = 1, LEFT = 2, RIGHT = 3 };

// A zoom key's next value: a step from where it stands, within the number's range.
inline float zoom_next(const Data &d, int sign) {
  const float step = d.zoom_step > 0 ? d.zoom_step : 1;
  return std::clamp(d.zoom_value + sign * step, d.zoom_min, d.zoom_max);
}
// A value from a place along the bar (0 to 1000), on the number's steps.
inline float zoom_at(const Data &d, int permille) {
  const float step = d.zoom_step > 0 ? d.zoom_step : 1, span = d.zoom_max - d.zoom_min;
  if (span <= 0) return d.zoom_min;
  const float raw = d.zoom_min + span * std::clamp(permille, 0, 1000) / 1000.0f;
  return std::clamp(d.zoom_min + step * static_cast<float>(static_cast<long>((raw - d.zoom_min) / step + 0.5f)), d.zoom_min, d.zoom_max);
}
// How a number is said: without decimals where its step has none.
inline std::string number_text(float value, float step) {
  char out[16];
  if (step >= 1 || step <= 0) std::snprintf(out, sizeof out, "%ld", static_cast<long>(value + (value < 0 ? -0.5f : 0.5f)));
  else std::snprintf(out, sizeof out, "%.1f", value);
  return out;
}

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return w <= 0 || h <= 0; }
};
// The sizes the plan works with, from ui_scale.h and detail_bar.h at run time (and fixed numbers in the test).
struct Metrics {
  int width, height;  // the glass
  int top;            // where the room under the top bar starts
  int margin, gap;    // the view's edge and the space between two parts
  int touch;          // the least a finger needs (ui::touch_min)
  int row;            // a row of the list: a switch, the zoom, the mode
  int mm40, mm56;     // the panel's narrowest and widest column, lying down
  int pad_least;      // the least pad
};
// The rows on the panel itself under or beside its pad: the zoom and the privacy mode (the rest is a page of its own).
inline int main_rows(const Data &d) { return (d.can_zoom() ? 1 : 0) + (d.has_privacy() ? 1 : 0); }
// Where every part of the view stands. The picture's room is never under one of them.
struct Plan {
  Rect picture, panel;       // the panel: a card on the view's dark page
  Rect pad;                  // the directions (a square), inside the panel
  Rect list;                 // the rows under or beside the pad, paged when they are more than fit
  Rect zoom;                 // the zoom's keys standing beside the pad, where the panel is too low for its row
  bool beside = false;       // the panel at the right of the picture (glass lying down), else under it
  bool fits = false;         // the glass has room for a pad a finger can work and a row beside it
};
// The panel's plan for a camera with `d`'s parts on glass of `m`. Lying down (wider than 13:10): the picture at the
// left, as large as the glass leaves a column of 40 to 56 mm (half the glass at most), the pad at the column's top and
// the rows under it. Square and upright: the picture across the top, as high as leaves the panel its pad, and the pad
// at the left of the panel with the rows beside it. Without directions the rows take the whole panel. Glass too small
// for a pad of three finger-wide parts and a row says so (`fits`): its view keeps the picture alone.
inline Plan plan(const Metrics &m, const Data &d) {
  Plan p;
  const int W = m.width - 2 * m.margin, H = m.height - m.top - m.margin;
  if (W <= 0 || H <= 0) return p;
  const bool move = d.can_move();
  const int least_pad = m.touch * 12 / 5, in = m.gap;  // four quarters and a middle: a quarter is wider than a third
  p.beside = m.width * 10 > m.height * 13;
  if (p.beside) {
    // The column as narrow as lets the picture stand at 16:9 over the glass's height, within 40 to 56 mm.
    const int fits = W - m.gap - H * 16 / 9;
    const int column = std::clamp(fits, std::min(m.mm40, W / 2), std::min(m.mm56, W / 2));
    const int pw = W - column - m.gap;
    p.picture = {m.margin, m.top, pw, H};
    p.panel = {m.margin + pw + m.gap, m.top, column, H};
    const int iw = column - 2 * in;
    if (move) {
      // The pad as large as leaves the panel's own rows (the zoom, the privacy mode) whole under it.
      int rows = std::max(1, main_rows(d));
      const auto side_for = [&](int n, int w) { return std::min({w, std::max(m.pad_least, (H - 2 * in) / 2), H - (2 + n) * in - n * m.row}); };
      int side = side_for(rows, iw);
      // Too low for the pad and the zoom's row: the zoom stands beside the pad, + over -, if the column is wide enough.
      if (side < least_pad && d.can_zoom() && rows > 1) {
        const int beside = side_for(rows - 1, iw - in - m.touch);
        if (beside >= least_pad && beside >= 2 * m.touch + in) {
          side = beside;
          rows -= 1;
          const int x = p.panel.x + in + (iw - side - in - m.touch) / 2;
          p.pad = {x, p.panel.y + in, side, side};
          p.zoom = {x + side + in, p.panel.y + in, m.touch, side};
        }
      }
      if (p.zoom.empty()) p.pad = {p.panel.x + in + (iw - side) / 2, p.panel.y + in, side, side};
      p.list = {p.panel.x + in, p.pad.y + side + in, iw, p.panel.y + p.panel.h - in - (p.pad.y + side + in)};
      p.fits = side >= least_pad && p.list.h >= rows * m.row + (rows - 1) * in;
    } else {
      p.list = {p.panel.x + in, p.panel.y + in, iw, H - 2 * in};
      p.fits = p.list.h >= m.row && iw >= m.mm40 * 3 / 4;
    }
    return p;
  }
  // Under the picture: the panel keeps its pad (a third of the width at most, at least pad_least) or two rows.
  const int least = move ? std::max(m.pad_least, std::min(W / 3, m.pad_least * 3 / 2)) + 2 * in : 2 * m.row + 3 * in;
  const int ph = std::clamp(W * 9 / 16, H / 3, std::max(H / 3, H - m.gap - least));
  p.picture = {m.margin, m.top, W, ph};
  p.panel = {m.margin, m.top + ph + m.gap, W, H - ph - m.gap};
  const int inner_h = p.panel.h - 2 * in;
  if (move) {
    const int side = std::max(0, std::min({inner_h, W / 2, std::max(m.pad_least, W / 3)}));
    p.pad = {p.panel.x + in, p.panel.y + in + (inner_h - side) / 2, side, side};
    p.list = {p.pad.x + side + in, p.panel.y + in, p.panel.x + W - in - (p.pad.x + side + in), inner_h};
    p.fits = side >= least_pad && p.list.h >= m.row && p.list.w >= m.mm40 * 5 / 8;
  } else {
    p.list = {p.panel.x + in, p.panel.y + in, W - 2 * in, inner_h};
    p.fits = p.list.h >= m.row;
  }
  return p;
}
// How many rows the list has: the zoom, the mode, the positions and each switch.
inline int rows_of(const Data &d) {
  return (d.can_zoom() ? 1 : 0) + (d.modes.empty() ? 0 : 1) + (d.preset_list.empty() ? 0 : 1) + static_cast<int>(d.switches.size());
}

}  // namespace camera_controls
