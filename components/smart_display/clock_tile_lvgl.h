// The clock on a tile: the words and digits every clock shares, and the doors to its faces.
//
// The faces themselves (digits, the dials, the flip clock, the library's) are drawn in clock_tile.cpp, compiled on its
// own; the clock over a whole page with its keys is bedside_clock_lvgl.h. What is here is what others use too: the
// screensaver writes the time with the same digits, the alarm's keypad takes its size from the same steps, and the tick
// moves the second hand.
//
// It belongs to runtime_tiles.h's translation unit: it is included there in its place and uses what stands before it
// there. ESPHome also includes every header of a component on its own (esphome.h): there this file is empty, which is
// what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_font_set.py, tests/test_screen_saver.py and the comparison of tools/compare_glass.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The parts of a clock that is drawn (Widgets::parts): a dial's twelve marks come first, a flip clock's two flaps,
// their digits, their line and AM or PM there; then these, on every face alike.
namespace clock_part {
constexpr unsigned MARKS = 12;  // 0 to 11, twelve o'clock first
constexpr unsigned HOUR_HAND = 12, MINUTE_HAND = 13, CENTRE = 14, TIME = 15, DATE = 16, AM_PM = 17, SECOND_HAND = 18,
                   DISC = 19;
constexpr unsigned WEEKDAY = TIME, MONTH = AM_PM;  // a dial with its date beside it has no digits
constexpr unsigned FLIP_DIGITS = 2, FLIP_SEAMS = 4, FLIP_AM_PM = 6, FLIP_PARTS = 7;
}  // namespace clock_part
inline std::string time_text(esphome::ESPTime now) {
  if (!now.is_valid()) return "--:--";
  if (screen_settings::current.clock_24h) return hhmm(now);
  char b[8];
  snprintf(b, sizeof(b), "%d:%02d", now.hour % 12 ? now.hour % 12 : 12, now.minute);
  return b;
}

// AM or PM in the screen's language ("p. m." in Spanish) when it shows 12 hours, else nothing.
inline std::string am_pm(const esphome::ESPTime &now) {
  if (screen_settings::current.clock_24h || !now.is_valid()) return "";
  return tr(now.hour < 12 ? txt::time_am : txt::time_pm);
}

// "13 Sep", in the language's own order.
inline std::string day_month(const esphome::ESPTime &now) {
  return fill(fill(txt::date_day_month, "day", now.is_valid() ? std::to_string(now.day_of_month) : "--"), "month",
              month_short(now));
}

// ---- Digits, placed by what is seen of them
// Digits are placed by the box their glyphs fill, not by the font's line box: a line box carries room above and
// below the digits, and centring that left the digits of the old wide clock visibly low.
inline void digit_box(const lv_font_t *font, int &top, int &height) {
  lv_font_glyph_dsc_t g;
  if (font && lv_font_get_glyph_dsc(font, &g, '0', 0) && g.box_h > 0) {
    height = g.box_h;
    top = lv_font_get_line_height(font) - font->base_line - g.box_h - g.ofs_y;
    return;
  }
  const int line = font ? lv_font_get_line_height(font) : 10;
  height = line * 7 / 10;
  top = (line - height) / 2;
}

// A label whose digits start at `digits_top`: its box is moved up by the room the font keeps above them.
inline lv_obj_t *digit_label(Widgets &w, unsigned i, const lv_font_t *font, int x, int digits_top, int width,
                             lv_text_align_t align, const std::string &text) {
  int top, h;
  digit_box(font, top, h);
  return part_label(w, i, font, x, digits_top - top, width, align, text);
}

// The digit steps, largest first (packages/looks/shared/digits.yaml): the display step, the setpoint's and the clock
// card's. A card takes the largest one that fits (largest_digits) and never brings a size of its own
// (tests/test_font_set.py).
inline std::array<const lv_font_t *, 3> digit_steps() { return {display_font, setpoint_font, clock_font}; }
// The largest digit step whose digits are at most `height` tall and whose `text` is at most `width` wide; null if none.
inline const lv_font_t *largest_digits(const char *text, int width, int height) {
  for (const lv_font_t *f : digit_steps()) {
    if (!f) continue;
    int top, h;
    digit_box(f, top, h);
    if (h <= height && text_width(text, f) <= width) return f;
  }
  return nullptr;
}

// The bedside clock's digits: its own step where the board has one (a page a fifth larger than the display step), else
// the display step; the 8 px place holder a board without its own step keeps is never drawn.
inline const lv_font_t *bedside_digits() {
  if (bedside_font && (!display_font || lv_font_get_line_height(bedside_font) > lv_font_get_line_height(display_font)))
    return bedside_font;
  return display_font ? display_font : setpoint_font ? setpoint_font : clock_font;
}

// ---- The second hand, which the tick moves
inline float hour_angle(float hour) { return hour * 3.14159265f / 6; }
inline float minute_angle(int minute) { return minute * 3.14159265f / 30; }
// The point at `radius` from a dial's middle, where a hand at this angle points.
inline lv_point_precise_t on_dial(int cx, int cy, float radius, float angle) {
  return {(lv_value_precise_t) (cx + radius * sinf(angle)), (lv_value_precise_t) (cy - radius * cosf(angle))};
}

inline void second_hand(Widgets &w, const esphome::ESPTime &now) {
  const float a = minute_angle(now.is_valid() ? now.second : 0);
  w.points[28] = on_dial(w.hand_cx, w.hand_cy, w.hand_r * -0.2f, a);  // its tail, past the middle
  w.points[29] = on_dial(w.hand_cx, w.hand_cy, w.hand_r * 0.92f, a);
  auto *p = part_line(w, clock_part::SECOND_HAND, w.points + 28, 2, w.hand_width);
  // A hand that steps each second is not for a still glass: its line is made, and stays hidden.
  set_hidden(p, !(awake() && now.is_valid() && !screen_motion::still()));
}

// ---- The faces (clock_tile.cpp)
// Compiled on their own: on Xtensa main.cpp's literal pool is at the edge of its reach (docs/RELEASING.md, "The Xtensa
// literal range"), and the flip clock stood nearest to it.
void render_clock(Widgets &w, const Tile &t, int width, int height);
void paint_dial(Widgets &w, lv_color_t ink, lv_color_t muted, lv_color_t hand);
void paint_face(Widgets &w, lv_color_t ink, lv_color_t muted, lv_color_t accent);
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
