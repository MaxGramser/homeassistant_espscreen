#pragma once
// The energy card (firmware 0.47.0): Home Assistant's energy distribution card, live, as power-flow-card-plus draws
// it. Solar on top, the grid at the left, the house at the right, the battery below, the house's devices in a column
// beside the house; a 1 px line between every pair that can exchange power, a dot running along each line that
// carries it (faster for more power), and a ring round the house in the shares of what feeds it. On a tall, narrow
// card the same picture turns a quarter (the grid on top, the house below), the words upright.
//
// Where everything goes, and in which of the board's fonts. Pure arithmetic, free of LVGL and ESPHome, so
// tests/test_energy_card.cpp checks every board shape on a PC; energy_view.cpp measures the text and paints the
// Scene this builds. The numbers come from the add-on, which splits the moment as Home Assistant's own live view does
// (screen_manager/app/energy_flow.py).
//
// The card takes the richest form its room holds, giving up one thing at a time (docs/ENERGY.md):
//   0. everything: names, both directions of the grid and the battery with their arrows;
//   1. only the direction that flows;  2. without the arrows (the colour says the direction);
//   3. without names (the icon says what it is);  5. one line per circle;
//   6. compact: the icon alone in a smaller circle, the number where the name was, no devices;
//   7. one line per circle and 8. compact, both without the battery's charge (its glyph still shows it).
// The battery's charge stands beside its glyph, as Home Assistant's energy distribution card puts it; in the compact
// form, whose circles hold their icon alone, it stands before the battery's number under the circle.
// Fonts come from the board's fixed set, the largest step that fits; a name is never cut: it takes two lines, or the
// card shows one device fewer. The lines and the circles' middles sit on the pixel grid LVGL draws on (a line of odd
// width at y covers the row around y + 0.5, an even one is centred on y), and a turn is a true quarter circle (LVGL
// draws arcs exactly, slanted lines up to half a pixel off), so a dot always runs in the middle of its line.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "ui_scale.h"

namespace energy_card {
constexpr float PI = 3.14159265358979f;

// ---- What the add-on sends, in W.
struct Device {
  std::string name, entity;
  uint32_t icon = 0;
  float w = 0;
  bool rest = false;  // Other or Untracked consumption: grey, as Home Assistant's sankey paints them
};

// A sensor behind a circle as Home Assistant states it, for the history card a tap opens.
struct Reading {
  std::string entity, state, unit;
};

struct Data {
  bool solar = false, grid = false, battery = false;
  float solar_w = 0, from_grid = 0, to_grid = 0, from_battery = 0, to_battery = 0, home = 0;
  // The split of the moment: source_to_sink.
  float s2h = 0, s2g = 0, s2b = 0, g2h = 0, g2b = 0, b2h = 0, b2g = 0;
  int soc = -1;  // the batteries' charge, -1 without one
  // The sensor behind each source's circle, for a tap (empty where Home Assistant has several or none).
  std::string solar_entity, grid_entity, battery_entity;
  std::vector<Reading> readings;  // those sensors' and the devices' own state and unit
  std::vector<Device> devices;    // drawing power now, in the order of Home Assistant's Energy settings
  std::string home_name;          // the home's name in Home Assistant, for the house's circle
  float rest = 0;                 // devices drawing power beyond the ones sent
  bool any() const { return solar || grid || battery; }
};

// ---- Glyphs (Material Design Icons) and words.
constexpr uint32_t ICON_HOME = 0xF02DC, ICON_SOLAR = 0xF0A72, ICON_GRID = 0xF0D3E, ICON_OTHER = 0xF01D8,
                   ICON_FLASH = 0xF0241;
constexpr uint32_t ICON_UNTRACKED = 0xF06A1;  // home-outline: the rest of the house
constexpr uint32_t ARROW_LEFT = 0xF004D, ARROW_RIGHT = 0xF0054, ARROW_UP = 0xF005D, ARROW_DOWN = 0xF0045;
// Home Assistant's battery icon by its charge: outline, battery-10 .. battery-90, battery.
inline uint32_t battery_glyph(int soc) {
  if (soc < 0) return 0xF0079;
  const int step = (soc + 5) / 10;
  if (step <= 0) return 0xF008E;
  if (step >= 10) return 0xF0079;
  return 0xF007A + uint32_t(step - 1);
}

inline std::string utf8(uint32_t c) {
  std::string s;
  if (c < 0x80) s += char(c);
  else if (c < 0x800) {
    s += char(0xC0 | (c >> 6));
    s += char(0x80 | (c & 0x3F));
  } else if (c < 0x10000) {
    s += char(0xE0 | (c >> 12));
    s += char(0x80 | ((c >> 6) & 0x3F));
    s += char(0x80 | (c & 0x3F));
  } else {
    s += char(0xF0 | (c >> 18));
    s += char(0x80 | ((c >> 12) & 0x3F));
    s += char(0x80 | ((c >> 6) & 0x3F));
    s += char(0x80 | (c & 0x3F));
  }
  return s;
}

// The card's own words in the screen's language (screen_text): the draw step fills them.
struct Words {
  std::string solar, grid, battery, home, other, untracked;  // the screen's own words (screen.energy.*)
  // How the screen writes numbers (screen_text.h, Home Assistant's own rule for the language and region): the decimal
  // mark, and what follows a number for a percentage ("%" or " %").
  char decimal = '.';
  std::string percent = " %";
};

// power-flow-card-plus's numbers: W below 1000 without decimals, kW with one, a trailing ".0" dropped ("1 kW"),
// rounded half up as JavaScript's toFixed reads them.
inline std::string power(float w, char decimal = '.') {
  char b[24];
  w = std::fabs(w);
  if (std::round(w) < 1000) {
    snprintf(b, sizeof b, "%.0f W", std::round(w));
    return b;
  }
  snprintf(b, sizeof b, "%.1f", std::round(w / 100) / 10);
  std::string v = b;
  if (v.size() > 2 && v.compare(v.size() - 2, 2, ".0") == 0) v.erase(v.size() - 2);
  for (auto &c : v)
    if (c == '.') c = decimal;
  return v + " kW";
}

// The seconds a dot takes to run its line: power-flow-card-plus's flow-rate model, 6 s for almost nothing, 0.75 s
// from 2 kW.
inline float duration(float w) { return w > 2000 ? 0.75f : (w - 0.01f) * (0.75f - 6.f) / (2000.f - 0.01f) + 6.f; }

// ---- Colours by role; the draw step asks the theme for them (theme.h, energy section).
enum class Paint : uint8_t {
  SOLAR,
  GRID_IN,
  GRID_OUT,
  BATTERY_OUT,
  BATTERY_IN,
  DEVICE0,
  DEVICE1,
  DEVICE2,
  DEVICE3,
  REST,
  INK,
  MUTED,
  IDLE,
  ACCENT
};

// ---- The board's faces the card may use (its fixed font set) and what the caller measured of them.
enum Face : uint8_t { WATCH_VALUE, HEADLINE, CONTROL, SMALL, ICON, ICON_MINI, ICON_WATCH, FACES };
struct Measure {
  std::array<int, FACES> line{};                        // line heights, 0 where the board lacks the face
  std::function<int(Face, const std::string &)> width;  // a string's width in a face
};

// ---- Geometry.
struct P {
  float x = 0, y = 0;
};

// A line a -> b, or an arc round c from angle t0 to t1 (radians, screen coordinates: 0 points right, pi/2 down).
struct Seg {
  bool arc = false;
  P a, b, c;
  float r = 0, t0 = 0, t1 = 0;
  float length() const { return arc ? std::fabs(t1 - t0) * r : std::hypot(b.x - a.x, b.y - a.y); }
  P at(float u) const {
    if (arc) {
      const float t = t0 + (t1 - t0) * u;
      return {c.x + r * std::cos(t), c.y + r * std::sin(t)};
    }
    return {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u};
  }
};

using Path = std::vector<Seg>;
// Paced along the path, as SVG's calcMode="paced" moves power-flow-card-plus's dots.
inline P along(const Path &v, float t) {
  float total = 0;
  for (auto &s : v) total += s.length();
  float want = t * total;
  for (auto &s : v) {
    const float l = s.length();
    if (want <= l && l > 0) return s.at(want / l);
    want -= l;
  }
  return v.empty() ? P{} : v.back().at(1);
}

// What the card paints: circles, the house's ring, the lines and the dots on them, and every word and glyph.
struct Circle {
  P c;
  int d = 0, border = 0;
  Paint paint = Paint::INK;
  std::string entity;  // a tap opens this sensor (none for the house and Other, as in Home Assistant)
};

struct Arc {  // a ring segment of the house, or a turn of a line: centre, outer radius and width, angles in degrees
  P c;
  int radius = 0, width = 0;
  float a0 = 0, a1 = 0;
  Paint paint = Paint::INK;
};

struct Line {
  P a, b;
  int width = 1;
  Paint paint = Paint::INK;
};  // pixel coordinates as LVGL takes them
struct Flow {
  Path path;  // the centre line, from where the power comes to where it goes
  Paint paint = Paint::INK;
  float w = 0, seconds = 6;
};

// An arrow in the middle of a line that carries power (the card drawn with lines instead of dots): its tip points the
// way the power goes.
struct Arrow {
  P tip, left, right;
  Paint paint = Paint::INK;
};

struct Text {
  std::string s;
  Face face = SMALL;
  int x = 0, y = 0, w = 0;
  bool centre = false;
  Paint paint = Paint::INK;
};

struct Scene {
  bool ok = false;  // false: the card is too small for the diagram (the draw step shows the house's use alone)
  bool vertical = false;
  int d = 0, lw = 1, step = 0, pass = 0, devices = 0;
  bool cut = false;  // device names cut to their width (no device fit whole)
  float dot_r = 0;
  std::vector<Circle> circles;
  std::vector<Arc> arcs;  // the turns of the lines, under the circles
  std::vector<Arc> ring;  // the house's ring, over its circle
  std::vector<Line> lines;
  std::vector<Flow> flows;    // the lines a dot runs along (none where the card draws lines instead)
  std::vector<Arrow> arrows;  // the arrows of a card drawn with lines
  std::vector<Text> texts;
};

inline bool same(const P &a, const P &b) { return std::fabs(a.x - b.x) < 0.5f && std::fabs(a.y - b.y) < 0.5f; }
inline bool same(const Arc &a, const Arc &b) {
  return same(a.c, b.c) && a.radius == b.radius && a.width == b.width && a.a0 == b.a0 && a.a1 == b.a1 &&
         a.paint == b.paint;
}

inline bool same(const Arrow &a, const Arrow &b) {
  return same(a.tip, b.tip) && same(a.left, b.left) && same(a.right, b.right) && a.paint == b.paint;
}

inline bool same(const Circle &a, const Circle &b) {
  return same(a.c, b.c) && a.d == b.d && a.border == b.border && a.paint == b.paint;
}

inline bool same(const Line &a, const Line &b) {
  return same(a.a, b.a) && same(a.b, b.b) && a.width == b.width && a.paint == b.paint;
}

// Two lines a dot runs along from the same place to the same place, whatever their pace.
inline bool same_way(const Path &a, const Path &b) {
  return !a.empty() && !b.empty() && same(a.front().at(0), b.front().at(0)) && same(a.back().at(1), b.back().at(1));
}

inline bool same(const Flow &a, const Flow &b) { return a.paint == b.paint && same_way(a.path, b.path); }
// The place of a word, whatever it says.
inline bool same(const Text &a, const Text &b) {
  return a.face == b.face && a.x == b.x && a.y == b.y && a.w == b.w && a.centre == b.centre;
}

template <typename T>
bool same(const std::vector<T> &a, const std::vector<T> &b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const T &x, const T &y) { return same(x, y); });
}

// Two moments of one drawing: every circle, line and turn stands where it was, and only words and the house's ring say
// something else.
inline bool same_drawing(const Scene &a, const Scene &b) {
  return a.ok && b.ok && a.dot_r == b.dot_r && same(a.arcs, b.arcs) && same(a.arrows, b.arrows) &&
         same(a.circles, b.circles) && same(a.lines, b.lines) && same(a.flows, b.flows) && same(a.texts, b.texts);
}

// How the card shows power going along a line: power-flow-card-plus's running dots (the default), or a calm card whose
// lines grow thicker with the power and carry an arrow the way it goes (the tile's `flow`, catalogue/screen.yaml).
enum class Style : uint8_t { DOTS, LINES };
// A line's width by its power in the calm card: its width at rest, then two steps up to 2 kW, the power at which a dot
// runs its fastest (duration() above). Each step adds the same even number of pixels, so the line stays centred on the
// pixel grid the circles and turns are built on, and no line grows past a quarter of the room between two neighbours
// (`spacing` is half that room, the lines' distance from their middle).
inline int flow_width(float watts, int lw, float spacing) {
  if (watts <= 0) return lw;
  const int step = std::max(1, lw / 2) * 2;
  const int widest = std::max(lw, lw + int(std::floor((spacing * 0.5f - lw) / step)) * step);
  const int k = watts >= 2000 * 2 / 3.f ? 2 : watts >= 2000 / 3.f ? 1 : 0;
  return std::min(widest, lw + k * step);
}

// ---- The fit: the richest form and the largest fonts the room holds.
struct Steps {
  Face value, arrow, icon, label;
};

struct Mode {
  bool both, labels, arrows, one, compact, charge;
};

constexpr Mode MODES[] = {{true, true, true, false, false, true},    {false, true, true, false, false, true},
                          {false, true, false, false, false, true},  {false, false, true, false, false, true},
                          {false, false, false, false, false, true}, {false, false, false, true, false, true},
                          {false, true, true, false, true, true},    {false, false, false, true, false, false},
                          {false, true, true, false, true, false}};
constexpr int PASSES = sizeof(MODES) / sizeof(MODES[0]);
constexpr Steps LADDER[] = {{WATCH_VALUE, ICON_MINI, ICON, CONTROL}, {HEADLINE, ICON_MINI, ICON, CONTROL},
                            {CONTROL, ICON_WATCH, ICON, SMALL},      {CONTROL, ICON_WATCH, ICON_MINI, SMALL},
                            {SMALL, ICON_WATCH, ICON_MINI, SMALL},   {SMALL, ICON_WATCH, ICON_WATCH, SMALL}};

// Lying: top/bottom rows and three or four columns. Standing: rows for the grid, the sources, the house and the
// devices under it, three columns.
struct Shape {
  bool top = false, bottom = false;
  int cols = 3;
  int lines = 1;  // the most lines of text a circle holds besides its icon (both directions of the grid or the battery)
  bool charge = false;  // the battery's charge beside its glyph
  bool vertical = false, grid_row = true, source_row = true, device_row = false;
  int label_lines = 1;
};

struct Fit {
  int d = 0, pass = 99, step = 0, label_h = 0, label_lines = 1, cols = 3, rows = 3;
  Mode mode{};
  float x[4]{}, y_top = 0, y_mid = 0, y_bottom = 0;
  bool vertical = false;
  float y_grid = 0, y_sources = 0, y_home = 0, y_devices = 0;
  Steps steps() const { return LADDER[step]; }
};

// The smallest circle whose rows of text all fit inside the ring: each row's half width against the half chord at
// its outer edge, with the border and a pixel of air taken off the radius.
struct Row {
  int h, w;
};

inline int smallest(const std::vector<Row> &rows) {
  int total = 0;
  for (auto &r : rows) total += r.h;
  for (int d = 8; d < 1000; ++d) {
    const float r_in = d / 2.f - std::max(2.f, d / 40.f) - ui::px(1);
    float y = -total / 2.f;
    bool ok = true;
    for (auto &r : rows) {
      const float edge = std::max(std::fabs(y), std::fabs(y + r.h));
      y += r.h;
      if (edge >= r_in || r.w / 2.f > std::sqrt(r_in * r_in - edge * edge)) {
        ok = false;
        break;
      }
    }
    if (ok) return d;
  }
  return 1000;
}

// One try of a fit: a form of the card (what its circles carry) in one step of its faces.
struct Try {
  const Measure &m;
  const int w, h;
  const Shape &sh;
  const Mode &md;
  Steps st;
  const int rows;
  int value_w = 0, arrowed = 0, charge_w = 0;  // the widest number, with its arrow, and the charge before a number
  int d_text = 0;                              // the smallest circle that holds the words
  int lab = 0, above = 0, below = 0;           // the names' room, over the top row and under the lowest

  float gap_f() const { return this->md.one || this->md.compact ? 0.25f : 0.375f; }
  // The three columns of a standing card keep the lying rows' pitch.
  float across() const {
    return this->sh.vertical ? this->w / (3 + 2 * this->gap_f())
                             : this->w / (this->sh.cols + 0.45f * (this->sh.cols - 1));
  }
  void weigh_words(const std::vector<std::string> &values);
  void weigh_names();
  float down() const;
  int room() const;
  bool numbers_fit() const;
  void stand(Fit &r) const;
  void lie(Fit &r) const;
};

// The rows of text in the fullest circle this card has, and the circle that holds them.
inline void Try::weigh_words(const std::vector<std::string> &values) {
  const auto &m = this->m;
  const auto &md = this->md;
  const int vh = m.line[this->st.value], ih = m.line[this->st.icon];
  // Room for the widest number on the card, at least "8.8 kW".
  this->value_w = m.width(this->st.value, "8.8 kW");
  for (auto &v : values) this->value_w = std::max(this->value_w, m.width(this->st.value, v));
  this->arrowed = md.arrows ? this->value_w + m.width(this->st.arrow, utf8(ARROW_LEFT)) + ui::px(2) : this->value_w;
  // The glyph's row: the battery's glyph and its charge side by side where the card shows it.
  const bool charge = this->sh.charge && md.charge;
  const int full_w = m.width(this->st.value, "100 %");
  this->charge_w = charge ? full_w + ui::px(6) : 0;
  const Row bare{ih, ih}, number{vh, this->value_w}, moving{vh, this->arrowed};
  const Row glyph = charge && !md.compact
                        ? Row{std::max(ih, vh), m.width(this->st.icon, utf8(battery_glyph(100))) + ui::px(2) + full_w}
                        : bare;
  if (md.compact) {
    this->d_text = int(std::ceil(smallest({glyph}) * 1.15f));
    return;
  }
  std::vector<Row> worst;
  if (md.one) worst = {glyph, number};
  else if (this->sh.lines < 2) worst = {bare, number};
  else if (md.both) worst = {glyph, moving, moving};
  else worst = {glyph, moving};
  this->d_text = std::max(smallest(worst), smallest({bare, number}));
}

// Names over the top row and under the lowest; between rows a gap of 30/80 of a circle (Home Assistant's 110 px pitch
// at 80 px circles) that also holds the names under the middle row.
inline void Try::weigh_names() {
  if (!this->md.labels) return;
  this->lab = this->m.line[this->st.label] * (this->md.compact ? 1 : this->sh.label_lines) + ui::px(2);
  this->above = (this->sh.vertical ? this->sh.grid_row : this->sh.top) ? this->lab : 0;
  this->below = this->lab;
}

// The circle the height has room for. Standing, the rows stretch like the lying columns: at least 0.45 of a circle that
// also holds the names under each row.
inline float Try::down() const {
  const float room = this->h - this->above - this->below;
  const int gaps = this->rows - 1;
  if (this->sh.vertical) {
    const float d = room / (this->rows + 0.45f * gaps);
    return this->md.labels && 0.45f * d < this->lab + 0.2f * d ? (room - gaps * this->lab) / (this->rows + 0.2f * gaps)
                                                               : d;
  }
  const float d = room / (this->rows + this->gap_f() * gaps);
  return this->md.labels && gaps > 0 && this->gap_f() * d < this->lab ? (room - gaps * this->lab) / float(this->rows)
                                                                      : d;
}

inline int Try::room() const {
  const int room = int(std::floor(std::min(this->down(), this->across())));
  if (room >= this->d_text || !this->md.labels || this->sh.vertical || this->rows <= 1) return room;
  // Lying with names, the rows may close up to a line of names apart before the card gives up names or devices: a car
  // charging at 11 kW makes every circle wider, and Home Assistant's own pitch is a look, not a rule.
  const float closed = (this->h - this->above - this->below - (this->rows - 1) * this->lab) / float(this->rows);
  return int(std::floor(std::min<float>(closed, this->across())));
}

// The compact form writes its numbers beside its circles. Lying, the battery's number stands alone under the bottom row
// (the compact form shows no devices): the charge before it may take the card's width.
inline bool Try::numbers_fit() const {
  if (!this->md.compact) return true;
  const int plain = this->arrowed + ui::px(4), charged = this->arrowed + this->charge_w + ui::px(4);
  if (this->sh.vertical) return charged <= (1 + this->gap_f()) * this->across() * 0.95f;
  return plain <= this->w / float(this->sh.cols - 1) * 0.9f && charged <= this->w * 0.95f;
}

// Standing: a row for the grid, one for the sources, the house, and the devices under it.
inline void Try::stand(Fit &r) const {
  const int gaps = this->rows - 1, names = this->above + this->below;
  const float pitch = r.d * (1 + this->gap_f()),
              gap = std::max(0.45f * r.d, this->md.labels ? this->lab + 0.2f * r.d : 0.f);
  r.cols = 3;
  for (int i = 0; i < 3; ++i) r.x[i] = this->w / 2.f + (i - 1) * pitch;
  const float length = std::min<float>(this->h - names, std::max(r.d * 5.875f, this->rows * r.d + gaps * gap)),
              stride = gaps > 0 ? (length - r.d) / gaps : 0;
  float y = (this->h - this->above - length - this->below) / 2.f + this->above + r.d / 2.f;
  auto row = [&](float &at) {
    at = y;
    y += stride;
  };
  if (this->sh.grid_row) row(r.y_grid);
  if (this->sh.source_row) row(r.y_sources);
  row(r.y_home);
  if (this->sh.device_row) row(r.y_devices);
}

// Lying: a middle row with one above and one below it where the card has them.
inline void Try::lie(Fit &r) const {
  const int gaps = this->rows - 1, names = this->above + this->below, circles = this->rows * r.d;
  r.cols = this->sh.cols;
  const int gap =
      gaps > 0 ? std::max(this->lab, std::min(int(this->gap_f() * r.d), (this->h - names - circles) / gaps)) : 0;
  const float width = std::min<float>(this->w, r.d * 5.875f);  // the card's max-width of 470 px at 80 px circles
  const float x0 = (this->w - width) / 2;
  for (int i = 0; i < r.cols; ++i) r.x[i] = x0 + r.d / 2.f + i * (width - r.d) / (r.cols - 1);
  float y = (this->h - (names + circles + gaps * gap)) / 2.f + this->above;
  auto row = [&](float &at) {
    at = y + r.d / 2.f;
    y += r.d + gap;
  };
  if (this->sh.top) row(r.y_top);
  row(r.y_mid);
  if (this->sh.bottom) row(r.y_bottom);
}

// The richest form in the largest step whose circles hold their words in this room; none (`d` 0) where no form does.
inline Fit fit(const Measure &m, int w, int h, const Shape &sh, const std::vector<std::string> &values) {
  const int rows = sh.vertical ? sh.grid_row + sh.source_row + 1 + sh.device_row : 1 + sh.top + sh.bottom;
  for (int pass = 0; pass < PASSES; ++pass)
    for (int step = 0; step < int(sizeof(LADDER) / sizeof(LADDER[0])); ++step) {
      const Mode &md = MODES[pass];
      Steps st = LADDER[step];
      if (!m.line[st.value] || !m.line[st.icon] || !m.line[st.arrow]) continue;
      if (md.compact) st.label = st.value;  // the numbers take the names' place, in the value's size
      Try it{m, w, h, sh, md, st, rows};
      it.weigh_words(values);
      it.weigh_names();
      const int room = it.room();
      if (room < it.d_text || !it.numbers_fit()) continue;
      Fit r;
      r.mode = md;
      r.pass = pass;
      r.step = step;
      r.vertical = sh.vertical;
      r.rows = rows;
      r.label_h = it.lab;
      r.label_lines = md.compact ? 1 : sh.label_lines;
      // Not much bigger than its text: in Home Assistant's card the text fills 45 to 75 % of a circle.
      r.d = std::min(room, int(it.d_text * (md.compact ? 1.15f : 1.4f)));
      if (sh.vertical) it.stand(r);
      else it.lie(r);
      return r;
    }
  return Fit{};
}

// A circle's diameter on the grid: odd lines, odd circles, so both are centred on a pixel's middle.
inline int line_width(int d) { return std::max(1, int(std::lround(d / 80.f))); }
inline int on_grid(int d) {
  const int lw = line_width(d);
  return d % 2 == lw % 2 ? d : d - 1;
}

// The width a name may take: its column's pitch less some air, so neighbouring names never touch.
inline int name_width(const Fit &x, int w) {
  return int(std::min<float>(x.cols > 1 ? (x.x[1] - x.x[0]) - ui::px(14) : w, on_grid(x.d) * 1.9f));
}

// A name on one line, or broken at the space that keeps both lines shortest; empty when two lines do not hold it.
inline std::vector<std::string> wrap2(const std::string &s, const Measure &m, Face f, int w) {
  if (m.width(f, s) <= w) return {s};
  std::vector<std::string> best;
  int best_w = 1 << 30;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != ' ') continue;
    const std::string a = s.substr(0, i), b = s.substr(i + 1);
    const int wide = std::max(m.width(f, a), m.width(f, b));
    if (wide <= w && wide < best_w) {
      best_w = wide;
      best = {a, b};
    }
  }
  return best;
}

// A name cut to `w` with three dots, as power-flow-card-plus cuts a long one: only where no device fits whole.
inline std::string ellipsize(std::string s, const Measure &m, Face f, int w) {
  if (m.width(f, s) <= w) return s;
  while (!s.empty() && m.width(f, s + "...") > w) {
    size_t cut = s.size() - 1;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // a whole UTF-8 character
    s.erase(cut);
    while (!s.empty() && s.back() == ' ') s.pop_back();
  }
  return s + "...";
}

// The devices the card shows: as many as their names fit for, the last place summing the rest ("Other", as Home
// Assistant's sankey folds its smallest devices) when there are more than places. Names stay whole where any device
// fits whole; only where none does, they are cut as power-flow-card-plus cuts them, rather than no device at all.
struct Choice {
  Fit fit;
  std::vector<Device> shown;
  bool cut = false;
};

// The search below tries every form, font step, number of devices and both directions: some 300 ms on an ESP32-S3,
// which held the whole screen at every new value. What it decides follows from the card's shape (its size, which
// sources it has, the devices' names), and from the numbers only through the room the widest one takes. A card keeps
// its last choice and asks again only when the shape changes or a number outgrows the room it was given, as
// docs/CARD_PARTS.md has every card build once and paint its values in place.
struct ChoiceCache {
  std::string shape;  // what the choice was made for
  Fit fit;
  int places = 0, room = 0;  // the devices' places it chose, and the widest number it made room for
  bool cut = false;
};

// What a choice weighs: the house's numbers as words, its devices, and what no device measures, as Home Assistant's
// sankey draws it: the house less every device and Other, from 1 W (untrackedFloor). A house without a measured device
// keeps that in its own number: it would only repeat the house.
struct Weighing {
  const Data &data;
  const Measure &m;
  const int w, h;
  const Words &words;
  float untracked = 0;
  bool tracks = false;
  std::vector<std::string> values;

  Weighing(const Data &data, const Measure &m, int w, int h, const Words &words, const std::string &widest);
  // The devices that ask for a place, Other among them.
  int own() const { return int(this->data.devices.size()) + (this->data.rest > 0 ? 1 : 0); }
  std::string shape() const;
  int room(const Fit &x) const;
  std::vector<Device> biggest(int n) const;
  std::vector<Device> shown(int n) const;
  bool names_fit(const Fit &x, const std::vector<Device> &shown) const;
  Fit better(int n, int lines, const std::vector<Device> &shown, bool cut) const;
};

inline Weighing::Weighing(const Data &data, const Measure &m, int w, int h, const Words &words,
                          const std::string &widest)
    : data(data), m(m), w(w), h(h), words(words) {
  for (float v : {data.solar_w, data.from_grid, data.to_grid, data.from_battery, data.to_battery, data.home})
    this->values.push_back(power(v, words.decimal));
  float measured = data.rest;
  for (auto &dv : data.devices) {
    this->values.push_back(power(dv.w, words.decimal));
    measured += dv.w;
  }
  if (!widest.empty()) this->values.push_back(widest);
  this->untracked = data.home - measured;
  this->tracks = measured > 0 && this->untracked > 1;
  if (this->tracks) this->values.push_back(power(this->untracked, words.decimal));
}

// All a choice follows from but the numbers.
inline std::string Weighing::shape() const {
  const auto &d = this->data;
  const auto &wd = this->words;
  std::string shape = std::to_string(this->w) + 'x' + std::to_string(this->h) + char('0' + d.solar) +
                      char('0' + d.grid) + char('0' + d.battery) + char(d.soc >= 0 ? 's' : '-') +
                      char(d.rest > 0 ? 'o' : '-') + char(this->tracks ? 'u' : '-') + wd.decimal;
  for (auto *word : {&wd.solar, &wd.grid, &wd.battery, &wd.home, &wd.other, &wd.untracked}) shape += '\n' + *word;
  for (auto &dv : d.devices) shape += '\n' + dv.name;
  return shape;
}

// The room a fit gives its numbers: the widest of them in the value's face, at least "8.8 kW" (Try::weigh_words).
inline int Weighing::room(const Fit &x) const {
  const Face f = x.steps().value;
  int room = this->m.width(f, "8.8 kW");
  for (auto &v : this->values) room = std::max(room, this->m.width(f, v));
  return room;
}

// The devices on `n` places. The biggest keep a place, in the order they came (Home Assistant's): the smallest share
// the last as Other, at least two of them, as Home Assistant groups its smallest devices. One place alone goes to the
// biggest.
inline std::vector<Device> Weighing::biggest(int n) const {
  const auto &all = this->data.devices;
  const int total = int(all.size());
  std::vector<Device> out;
  if (n <= 0) return out;
  Device other{this->words.other, "", ICON_OTHER, this->data.rest, true};
  if (this->own() <= n || total == 0) {
    out.assign(all.begin(), all.end());
    if (this->data.rest > 0) out.push_back(other);
    return out;
  }
  std::vector<int> by_size(total);
  for (int i = 0; i < total; ++i) by_size[i] = i;
  std::stable_sort(by_size.begin(), by_size.end(), [&](int a, int b) { return all[a].w > all[b].w; });
  if (n == 1) return {all[by_size.front()]};
  std::vector<int> kept(by_size.begin(), by_size.begin() + std::min(n - 1, total));
  std::sort(kept.begin(), kept.end());
  for (int i : kept) out.push_back(all[i]);
  for (int k = n - 1; k < total; ++k) other.w += all[by_size[k]].w;
  out.push_back(other);
  return out;
}

// Untracked consumption keeps the last place, as Home Assistant's sankey puts it after every device; the devices share
// the places before it, where they all fit or with Other for the rest. Two places for more devices than one stay the
// biggest and Other: the devices would otherwise go missing from a sum that is meant to add up.
inline std::vector<Device> Weighing::shown(int n) const {
  if (!this->tracks || n < 2 || (n < 3 && this->own() > n - 1)) return this->biggest(n);
  auto out = this->biggest(n - 1);
  out.push_back({this->words.untracked, "", ICON_UNTRACKED, this->untracked, true});
  return out;
}

inline bool Weighing::names_fit(const Fit &x, const std::vector<Device> &shown) const {
  if (shown.empty() || x.mode.compact || !x.mode.labels) return true;
  const Face face = x.steps().label;
  const int width = name_width(x, this->w);
  return std::all_of(shown.begin(), shown.end(), [&](const Device &dv) {
    return this->m.width(face, dv.name) <= width ||
           (x.label_lines == 2 && !wrap2(dv.name, this->m, face, width).empty());
  });
}

// Lying or standing with `n` devices: the richer form, and of two alike the one whose circles are clearly larger. A
// name is cut only once `cut` allows it. Without devices some form always stands, however small.
inline Fit Weighing::better(int n, int lines, const std::vector<Device> &shown, bool cut) const {
  const auto &d = this->data;
  Shape lying;
  lying.lines = d.battery || d.grid ? 2 : 1;
  lying.charge = d.battery && d.soc >= 0;
  lying.cols = n >= 3 ? 4 : 3;
  lying.top = d.solar || n >= 1;
  lying.bottom = d.battery || n >= 2;
  lying.label_lines = lines;
  Shape standing = lying;
  standing.vertical = true;
  standing.grid_row = d.grid;
  standing.source_row = d.solar || d.battery;
  standing.device_row = n >= 3;
  const Fit fl = fit(this->m, this->w, this->h, lying, this->values),
            fs = fit(this->m, this->w, this->h, standing, this->values);
  const bool lies = fl.d > 0 && (cut || this->names_fit(fl, shown)),
             stands = fs.d > 0 && (cut || this->names_fit(fs, shown));
  if (!lies && !stands) return n ? Fit{} : fl.d ? fl : fs;
  if (!lies || !stands) return lies ? fl : fs;
  return fs.pass < fl.pass || (fs.pass == fl.pass && fs.d > fl.d * 1.1f) ? fs : fl;
}

inline Choice choose(const Data &data, const Measure &m, int w, int h, const Words &words,
                     const std::string &widest = "", ChoiceCache *cache = nullptr) {
  const Weighing it(data, m, w, h, words, widest);
  const std::string shape = cache ? it.shape() : "";
  if (cache && cache->fit.d > 0 && cache->shape == shape && it.room(cache->fit) <= cache->room)
    return {cache->fit, it.shown(cache->places), cache->cut};
  auto keep = [&](const Choice &c, int places) {
    if (cache && c.fit.d > 0) *cache = {shape, c.fit, places, it.room(c.fit), c.cut};
    return c;
  };
  // As many devices as there are places, each with its whole name; then again with names cut, down to none at all.
  const int listed = it.own() + (it.tracks ? 1 : 0);
  for (const bool cut : {false, true})
    for (int n = std::min(4, listed); n >= (cut ? 0 : 1); --n) {
      const auto shown = it.shown(n);
      for (int lines = 1; lines <= (n > 0 ? 2 : 1); ++lines) {
        const Fit best = it.better(n, lines, shown, cut);
        if (n == 0) return keep({best, {}, false}, 0);
        if (best.d > 0 && best.mode.labels && !best.mode.compact) return keep({best, shown, cut}, n);
      }
    }
  return {};
}

// ---- The scene: everything placed.
struct Grid {
  int lw = 1;
  float snap(float v) const { return lw % 2 ? std::floor(v) + 0.5f : std::round(v); }
  int pix(float v) const { return int(std::lround(lw % 2 ? v - 0.5f : v)); }  // centre line -> the point LVGL takes
};

// From (x, y0) straight along x, a quarter turn of centre radius r, then straight along y to x1. x and y are centre
// lines on the grid; the radius is chosen so the turn's box is whole pixels.
inline Path elbow(const Grid &g, float x, float y0, float y, float x1, float r) {
  const float vy = y > y0 ? 1 : -1, hx = x1 > x ? 1 : -1;
  const int n = std::max(2, int(std::lround(r + g.lw / 2.f)));
  const float rc = n - g.lw / 2.f;
  const P c{x + hx * rc, y - vy * rc};
  const float t0 = std::atan2(0.f, -hx), t1 = std::atan2(vy, 0.f);
  float d = t1 - t0;
  while (d > PI) d -= 2 * PI;
  while (d < -PI) d += 2 * PI;
  Seg a, b, e;
  a.a = {x, y0};
  a.b = {x, c.y};
  b.arc = true;
  b.c = c;
  b.r = rc;
  b.t0 = t0;
  b.t1 = t0 + d;
  e.a = {c.x, y};
  e.b = {x1, y};
  return {a, b, e};
}

inline Path reversed(Path v) {
  std::reverse(v.begin(), v.end());
  for (auto &s : v) {
    if (s.arc) std::swap(s.t0, s.t1);
    else std::swap(s.a, s.b);
  }
  return v;
}

// The least room the diagram takes, in millimetres of the card's content: from here up it fits on every board, both
// looks, with every house tests/test_energy_card.cpp knows (seven devices, a car at 11 kW). The editor offers the card
// only where it fits (web/src/model/ui-scale.ts energyFits, the same numbers); a lower card shows the house's use
// alone.
constexpr int MIN_WIDTH_MM = 30, MIN_HEIGHT_MM_COMPACT = 25, MIN_HEIGHT_MM_STANDARD = 32;
inline bool offered(int w, int h) {
  return w >= ui::mm(MIN_WIDTH_MM) && h >= ui::mm(ui::large() ? MIN_HEIGHT_MM_STANDARD : MIN_HEIGHT_MM_COMPACT);
}

// A number inside a circle or in a name's place: its arrow and itself, in the flow's colour.
struct Value {
  std::string arrow, text;
  Paint paint;
};

// Places everything of one card in a Scene: the lines and what runs along them (lines()), then the circles with their
// words (circles()). build() below is the way in.
struct SceneMaker {
  const Data &data;
  const Measure &m;
  const int w;  // the width of the card's content
  const Words &words;
  const Choice &ch;
  const Style style;
  Scene sc;

  const Fit &ft = ch.fit;
  const int lw = line_width(ft.d), d = on_grid(ft.d);
  const Grid g{lw};
  const float rr = d / 2.f;
  const int border = std::max(2, int(std::lround(d / 40.f)));
  const float dot_r = std::max(2.5f, d * 0.05f);  // power-flow-card-plus: about 4 px at 80 px circles
  // The lines' spacing; devices at the side enter closer to the middle. A turn in Home Assistant spans about 42 of 80
  // px.
  const float spacing = 0.175f * d, device_spacing = 0.11f * d, turn = 0.55f * d;
  const Steps st = faces();
  const int name_w = name_width(ft, w), gap = ui::px(2);
  P grid{}, solar{}, battery{}, home{}, slot[4]{};

  Steps faces() const {
    Steps s = ft.steps();
    if (ft.mode.compact) s.label = s.value;
    return s;
  }

  // ---- Where the circles stand

  P at(float x, float y) const { return P{g.snap(x), g.snap(y)}; }
  void stand_circles() {
    const float *x = ft.x;
    if (!ft.vertical) {
      grid = at(x[0], ft.y_mid);
      solar = at(x[1], ft.y_top);
      battery = at(x[1], ft.y_bottom);
      home = at(x[2], ft.y_mid);
      for (int i = 0; i < 4; ++i) slot[i] = at(x[2 + i / 2], i % 2 ? ft.y_bottom : ft.y_top);
    } else {
      grid = at(x[1], ft.y_grid);
      solar = at(x[0], ft.y_sources);
      battery = at(x[2], ft.y_sources);
      home = at(x[1], ft.y_home);
      for (int i = 0; i < 4; ++i) slot[i] = at(x[i % 2 ? 2 : 0], i / 2 ? ft.y_devices : ft.y_home);
    }
  }
  // Standing, the lines are built lying on the mirror image over the diagonal and mirrored back: one set of turns
  // serves both, a quarter turn of the picture with the words upright.
  P lie(P q) const { return ft.vertical ? P{q.y, q.x} : q; }
  Path stand(Path v) const {
    if (!ft.vertical) return v;
    for (auto &s : v) {
      std::swap(s.a.x, s.a.y);
      std::swap(s.b.x, s.b.y);
      std::swap(s.c.x, s.c.y);
      s.t0 = PI / 2 - s.t0;
      s.t1 = PI / 2 - s.t1;
    }
    return v;
  }

  // ---- The lines

  // Where a centre line at `off` from a circle's middle meets its edge, less the dot: there the dot slips under the
  // circle, as power-flow-card-plus's line box clips it.
  float edge(float off) const { return std::sqrt(std::max(0.f, rr * rr - off * off)) - dot_r - 1; }

  static Path straight(P a, P b) {
    Seg s;
    s.a = a;
    s.b = b;
    return {s};
  }
  // From a circle above or below the middle row: down (or up) at x, a turn into the row at y, on to the circle at `to`.
  Path bend(P from, float x, float y, P to) const {
    const float vy = y > from.y ? 1 : -1, hx = to.x > x ? 1 : -1;
    const float y0 = from.y + vy * edge(x - from.x), x1 = to.x - hx * edge(y - to.y);
    const float room_v = std::fabs(y - (from.y + vy * rr)), room_h = std::fabs((to.x - hx * rr) - x);
    return elbow(g, x, y0, y, x1, std::min({turn, room_v, room_h * 0.9f}));
  }

  void line_of(const Path &path, int width, Paint paint) {
    for (size_t i = 0; i < path.size(); ++i) {
      const Seg &s = path[i];
      if (s.arc) {
        const int radius = int(std::lround(s.r + width / 2.f));
        float a0 = s.t0 * 180 / PI, a1 = s.t1 * 180 / PI;
        if (a1 < a0) std::swap(a0, a1);
        sc.arcs.push_back({s.c, radius, width, std::fmod(a0 + 360, 360.f), std::fmod(a1 + 360, 360.f), paint});
        continue;
      }
      const float l = s.length();
      if (l < 0.5f) continue;
      // A straight piece runs a pixel on under a neighbouring turn: its square end would leave a pale seam.
      P a = s.a, b = s.b;
      const float ux = (b.x - a.x) / l, uy = (b.y - a.y) / l;
      if (i > 0 && path[i - 1].arc) {
        a.x -= ux;
        a.y -= uy;
      }
      if (i + 1 < path.size() && path[i + 1].arc) {
        b.x += ux;
        b.y += uy;
      }
      sc.lines.push_back(
          {{float(g.pix(a.x)), float(g.pix(a.y))}, {float(g.pix(b.x)), float(g.pix(b.y))}, width, paint});
    }
  }

  // Halfway along the line, an arrow the way the power goes: as long as a dot is wide and a half, and wide enough to
  // stand out of the thickest line, but within the half of the line that shows between two close circles (a line runs
  // on under a circle for a dot's width at each end).
  void arrow_on(const Path &path, int width, Paint paint) {
    const P mid = along(path, 0.5f), ahead = along(path, 0.52f), behind = along(path, 0.48f);
    float ux = ahead.x - behind.x, uy = ahead.y - behind.y;
    const float len = std::hypot(ux, uy);
    if (len <= 0) return;
    ux /= len;
    uy /= len;
    float total = 0;
    for (auto &s : path) total += s.length();
    const float shown = total - 2 * (dot_r + 1);
    const float lng = std::min(std::max(3.f * dot_r, width * 2.f), 0.5f * shown);
    if (lng < 3) return;
    const float half = lng * std::max(0.53f, width * 0.6f / lng);
    const P tip{mid.x + ux * lng / 2, mid.y + uy * lng / 2}, back{mid.x - ux * lng / 2, mid.y - uy * lng / 2};
    sc.arrows.push_back(
        {tip, {back.x - uy * half, back.y + ux * half}, {back.x + uy * half, back.y - ux * half}, paint});
  }

  // A line between two circles, and what says that power goes along it. `reverse`: against the way it is drawn.
  void flow(Path path, Paint paint, float watts, bool reverse = false) {
    path = stand(path);
    // Lines drawn calm grow with their power; with dots every line keeps its width.
    const int width = style == Style::LINES ? flow_width(watts, lw, spacing) : lw;
    line_of(path, width, paint);
    if (watts <= 0) return;
    if (reverse) path = reversed(path);
    if (style == Style::DOTS) sc.flows.push_back({path, paint, watts, duration(watts)});
    else arrow_on(path, width, paint);
  }

  // A device takes the colour of its place; Other and Untracked consumption are grey, as in Home Assistant's sankey.
  Paint paint_of(size_t i) const {
    constexpr Paint PLACES[4] = {Paint::DEVICE0, Paint::DEVICE1, Paint::DEVICE2, Paint::DEVICE3};
    return ch.shown[i].rest ? Paint::REST : PLACES[i];
  }

  void lines() {
    const P from_grid = lie(grid), sun = lie(solar), store = lie(battery), house = lie(home);
    const float up = g.snap(house.y - spacing), down = g.snap(house.y + spacing);
    if (data.solar && data.grid) flow(bend(sun, g.snap(sun.x - spacing), up, from_grid), Paint::GRID_OUT, data.s2g);
    if (data.solar) flow(bend(sun, g.snap(sun.x + spacing), up, house), Paint::SOLAR, data.s2h);
    if (data.solar && data.battery)
      flow(straight({sun.x, sun.y + edge(0)}, {store.x, store.y - edge(0)}), Paint::BATTERY_IN, data.s2b);
    if (data.grid)
      flow(straight({from_grid.x + edge(0), house.y}, {house.x - edge(0), house.y}), Paint::GRID_IN, data.g2h);
    if (data.battery) flow(bend(store, g.snap(store.x + spacing), down, house), Paint::BATTERY_OUT, data.b2h);
    if (data.battery && data.grid) {
      const Path path = bend(store, g.snap(store.x - spacing), down, from_grid);
      if (data.g2b > data.b2g) flow(path, Paint::GRID_IN, data.g2b, true);
      else flow(path, data.b2g > 0 ? Paint::GRID_OUT : Paint::GRID_IN, data.b2g);
    }
    for (size_t i = 0; i < ch.shown.size(); ++i) {
      const P s = lie(slot[i]);
      const float watts = ch.shown[i].w;
      if (i == 0) flow(straight({house.x, house.y - edge(0)}, {s.x, s.y + edge(0)}), paint_of(i), watts);
      else if (i == 1) flow(straight({house.x, house.y + edge(0)}, {s.x, s.y - edge(0)}), paint_of(i), watts);
      else
        flow(bend(s, s.x, g.snap(house.y + (i == 2 ? -device_spacing : device_spacing)), house), paint_of(i), watts,
             true);
    }
  }

  // ---- The words in and at a circle

  // The left edge of a line `width` wide centred on a circle, pushed in only as far as the card's edge asks.
  int centred(float middle, int width) const {
    return std::max(0, std::min(w - width - 2, int(std::lround(middle - width / 2.f))));
  }
  int value_width(const Value &v) const {
    return (v.arrow.empty() ? 0 : m.width(st.arrow, v.arrow) + gap) + m.width(st.value, v.text);
  }
  void value(const Value &v, int x, int y) {
    const int arrow = v.arrow.empty() ? 0 : m.width(st.arrow, v.arrow) + gap;
    if (arrow)
      sc.texts.push_back({v.arrow, st.arrow, x, y + (m.line[st.value] - m.line[st.arrow]) / 2, arrow, false, v.paint});
    sc.texts.push_back({v.text, st.value, x + arrow, y, m.width(st.value, v.text) + 2, false, v.paint});
  }

  std::vector<std::string> name_lines(const std::string &s) const {
    auto v = ft.label_lines == 2 ? wrap2(s, m, st.label, name_w) : std::vector<std::string>{s};
    if (v.empty()) v = {s};
    if (ch.cut)
      for (auto &line : v) line = ellipsize(line, m, st.label, name_w);
    return v;
  }
  // Each line centred under its own circle: a box of the name's whole room, pushed off the card's edge, carried the
  // names of the circles at the sides up to half a circle off their middle.
  void name(const std::string &s, P c, bool top) {
    if (!ft.mode.labels) return;
    const auto v = name_lines(s);
    const int lh = m.line[st.label];
    int y = top ? int(c.y - rr) - ft.label_h + (ft.label_lines - int(v.size())) * lh : int(c.y + rr) + gap;
    for (auto &line : v) {
      const int width = m.width(st.label, line);
      sc.texts.push_back({line, st.label, centred(c.x, width), y, width + 2, false, Paint::MUTED});
      y += lh;
    }
  }
  // A number in a name's place (the compact step), after the battery's charge.
  void value_label(P c, bool top, const Value &v, const std::string &charge) {
    const int before = charge.empty() ? 0 : m.width(st.value, charge) + ui::px(6);
    const int x = centred(c.x, before + value_width(v)), y = top ? int(c.y - rr) - ft.label_h : int(c.y + rr) + gap;
    if (before) sc.texts.push_back({charge, st.value, x, y, before - ui::px(6) + 2, false, Paint::INK});
    value(v, x + before, y);
  }
  // A circle's inside: the icon and the lines, centred as one block (the card's flex column). The battery's charge
  // stands beside its glyph in one row, as Home Assistant's energy distribution card shows it (.battery-soc).
  void inside(P c, const std::string &icon, Paint paint, const std::vector<Value> &rows, const std::string &charge) {
    // An icon alone in its circle takes the largest size that stands inside the ring: the smallest one is a speck
    // there on a CYD. An MDI icon draws in 20 of its 24 units, so the square to keep inside is that much smaller.
    Face glyph = st.icon;
    if (rows.empty() && charge.empty())
      for (Face f : {ICON_MINI, ICON})
        if (m.line[f] > m.line[glyph] && m.line[f] * 1.42f * 20 / 24 <= d - 2 * ui::px(4)) glyph = f;
    const int vh = m.line[st.value], ih = m.line[glyph];
    const int head = charge.empty() ? ih : std::max(ih, vh);
    int y = int(std::lround(c.y - (head + int(rows.size()) * vh) / 2.f));
    if (charge.empty()) {
      sc.texts.push_back({icon, glyph, int(std::lround(c.x - rr)) + 1, y, d - 2, true, paint});
    } else {
      const int iw = m.width(st.icon, icon), cw = m.width(st.value, charge);
      const int x = int(std::lround(c.x - (iw + gap + cw) / 2.f));
      sc.texts.push_back({icon, st.icon, x, y + (head - ih) / 2, iw + 2, false, paint});
      sc.texts.push_back({charge, st.value, x + iw + gap, y + (head - vh) / 2, cw + 2, false, Paint::INK});
    }
    y += head;
    for (auto &row : rows) {
      value(row, int(std::lround(c.x - value_width(row) / 2.f)), y);
      y += vh;
    }
  }
  // What stands in a circle and at it: `top`, its name over it instead of under it.
  void fill(P c, const std::string &icon, Paint paint, const std::vector<Value> &rows, const std::string &label,
            bool top, const std::string &charge = "") {
    if (ft.mode.compact) {
      inside(c, icon, paint, {}, "");
      if (!rows.empty()) value_label(c, top, rows.front(), charge);
      return;
    }
    inside(c, icon, paint, rows, charge);
    if (!label.empty()) name(label, c, top);
  }

  // ---- The circles

  void circle(P c, int width, Paint paint, const std::string &entity) {
    sc.circles.push_back({c, d, width, paint, entity});
  }
  Value watts(float w, Paint paint = Paint::INK, uint32_t arrow = 0) const {
    return {arrow && ft.mode.arrows && !ft.mode.one ? utf8(arrow) : "", power(w, words.decimal), paint};
  }

  void solar_circle() {
    circle(solar, border, Paint::SOLAR, data.solar_entity);
    fill(solar, utf8(ICON_SOLAR), Paint::INK, {watts(data.solar_w)}, words.solar, !ft.vertical);
  }

  void grid_circle() {
    const bool exports = data.to_grid > data.from_grid;
    circle(grid, border, exports ? Paint::GRID_OUT : Paint::GRID_IN, data.grid_entity);
    std::vector<Value> rows;
    if (ft.mode.both || data.to_grid > 0) rows.push_back(watts(data.to_grid, Paint::GRID_OUT, ARROW_LEFT));
    if (ft.mode.both || data.from_grid > 0 || data.to_grid <= 0)
      rows.push_back(watts(data.from_grid, Paint::GRID_IN, ARROW_RIGHT));
    if ((ft.mode.one || ft.mode.compact) && rows.size() > 1) rows.erase(rows.begin() + (exports ? 1 : 0));
    fill(grid, utf8(ICON_GRID), Paint::INK, rows, words.grid, ft.vertical);
  }

  void battery_circle() {
    const bool charging = data.to_battery > data.from_battery;
    circle(battery, border, charging ? Paint::BATTERY_IN : Paint::BATTERY_OUT, data.battery_entity);
    std::vector<Value> rows;
    if (ft.mode.both || data.to_battery > 0) rows.push_back(watts(data.to_battery, Paint::BATTERY_IN, ARROW_DOWN));
    if (ft.mode.both || data.from_battery > 0) rows.push_back(watts(data.from_battery, Paint::BATTERY_OUT, ARROW_UP));
    const std::string soc = data.soc >= 0 ? std::to_string(data.soc) + words.percent : "";
    const std::string charge = ft.mode.charge ? soc : "";
    // At rest: "0 W"; the charge alone in the number's place where the form has no room for it beside the glyph.
    if (rows.empty()) rows.push_back(charge.empty() && !soc.empty() ? Value{"", soc, Paint::INK} : watts(0));
    fill(battery, utf8(battery_glyph(data.soc)), Paint::INK, rows, words.battery, false, charge);
  }

  // The house: a ring in its sources' shares instead of a border; with no sun, Home Assistant's plain border.
  void home_circle() {
    const float total = data.g2h + data.s2h + data.b2h;
    const bool shares = data.solar && total > 0;
    circle(home, shares ? 0 : border, data.solar && !shares ? Paint::IDLE : Paint::ACCENT, "");
    if (shares) home_ring(total);
    fill(home, utf8(ICON_HOME), Paint::INK, {watts(data.home)}, ch.shown.size() <= 1 ? words.home : "", false);
  }
  // Clockwise from three o'clock: the grid, the battery, the sun (energy-distribution-home-circle.ts).
  void home_ring(float total) {
    const struct {
      float w;
      Paint paint;
    } shares[] = {
        {total - data.s2h - data.b2h, Paint::GRID_IN}, {data.b2h, Paint::BATTERY_OUT}, {data.s2h, Paint::SOLAR}};
    float a = 0;
    for (auto &share : shares) {
      if (share.w <= 0) continue;
      const float span = 360.f * share.w / total;
      // An arc's centre is a pixel corner (LVGL's arc box is even), the circle's may be a pixel's middle: the ring
      // keeps the circle's outer edge within half a pixel, and its colour hides the difference.
      sc.ring.push_back(
          {{std::round(home.x), std::round(home.y)}, int(std::floor(rr)), 2 * border, a, a + span, share.paint});
      a += span;
    }
  }

  void device_circle(size_t i) {
    const Device &device = ch.shown[i];
    circle(slot[i], border, paint_of(i), device.entity);
    fill(slot[i], utf8(device.icon ? device.icon : ICON_FLASH), paint_of(i), {watts(device.w)}, device.name,
         !ft.vertical && (i == 0 || i == 2));
  }

  void circles() {
    if (data.solar) solar_circle();
    if (data.grid) grid_circle();
    if (data.battery) battery_circle();
    home_circle();
    for (size_t i = 0; i < ch.shown.size(); ++i) device_circle(i);
  }

  Scene make() {
    sc.ok = true;
    sc.vertical = ft.vertical;
    sc.pass = ft.pass;
    sc.step = ft.step;
    sc.devices = int(ch.shown.size());
    sc.cut = ch.cut;
    sc.d = d;
    sc.lw = lw;
    sc.dot_r = dot_r;
    stand_circles();
    lines();
    circles();
    return std::move(sc);
  }
};

inline Scene build(const Data &data, const Measure &m, int w, int h, const Words &words, const std::string &widest = "",
                   ChoiceCache *cache = nullptr, Style style = Style::DOTS) {
  const Choice choice = choose(data, m, w, h, words, widest, cache);
  if (choice.fit.d == 0) return {};
  return SceneMaker{data, m, w, words, choice, style, {}}.make();
}

// The circle under a finger, with a touch area of at least `touch` across (docs/RESPONSIVE.md, 7 mm).
inline const Circle *hit(const Scene &sc, float x, float y, int touch) {
  const Circle *best = nullptr;
  float best_d = 1e9f;
  for (auto &c : sc.circles) {
    const float reach = std::max(c.d, touch) / 2.f, dist = std::hypot(x - c.c.x, y - c.c.y);
    if (dist <= reach && dist < best_d) {
      best = &c;
      best_d = dist;
    }
  }
  return best;
}
}  // namespace energy_card
