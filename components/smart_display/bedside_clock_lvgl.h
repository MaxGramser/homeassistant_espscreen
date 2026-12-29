// The clock over a whole page with its keys: where the time, the keys and their names stand, and how it is drawn.
//
// It belongs to runtime_tiles.h's translation unit: it is included there in its place, after clock_tile_lvgl.h, whose
// digits it uses. ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_font_set.py, the self test (geometry_check_lvgl.h) and tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- The bedside clock (firmware 0.8.0+) ----
// A clock over the whole page: the time as large as the page allows, and up to three round keys, each a tile of its
// own (runtime_model.h, Tile::parent). The keys stand in a row under the time; on a card too low for that, in a
// column beside it; on a card too narrow, under the hours stacked over the minutes. The room above the time, between
// the time and the keys and below the keys is the same, and the middle stops growing at 14 mm, so on a large glass
// the group stays together in the middle. The board's digits (FONT_BEDSIDE_SIZE) are the largest one of these fits
// in both orientations, so the same font serves the glass lying down and standing up.
// The keys a bedside clock's page has cards for: the cells its clock covers but its own (place_page).
static_assert(CELLS_MAX > BEDSIDE_KEYS, "a bedside clock's keys take the cards of the cells its page leaves free");
inline unsigned bedside_key_room() {
  return std::min<unsigned>(BEDSIDE_KEYS, std::min<unsigned>(widgets.size(), grid.slots()) - 1);
}

struct BedsideLayout {
  enum Mode : uint8_t { ROW, COLUMN, STACK } mode = ROW;
  const lv_font_t *font = nullptr;
  int digits_y = 0, digits_x = 0, digits_w = 0, digit_h = 0, line_gap = 0;  // content coordinates of the card
  int key = 0;
  unsigned keys = 0;
  bool names = false, fits = true;
  int name_h = 0, name_gap = 0;
  std::array<int, BEDSIDE_KEYS> key_x{}, key_y{};  // each key's top-left corner, content coordinates
  std::array<int, BEDSIDE_KEYS> name_x{}, name_y{}, name_w{};
};

// `pad`: the card's own padding, so the room above the time counts from the card's edge as it looks.
inline BedsideLayout bedside_layout_at(int w, int h, int pad, const std::vector<std::string> &names_in,
                                       const lv_font_t *font) {
  BedsideLayout l;
  l.font = font;
  const lv_font_t *small = small_font ? small_font : font;
  int top;
  digit_box(font, top, l.digit_h);
  l.line_gap = l.digit_h / 6;
  l.keys = std::min<unsigned>(names_in.size(), BEDSIDE_KEYS);
  // Names under the keys in the standard look; the compact look (a CYD) keeps the keys alone, its smallest letters
  // would be under the size the owner reads in the dark.
  l.names = l.keys && ui::large() &&
            std::any_of(names_in.begin(), names_in.begin() + l.keys, [](const std::string &n) { return !n.empty(); });
  l.name_h = l.names ? lv_font_get_line_height(small) : 0;
  l.name_gap = l.names ? ui::px(8) : 0;
  int name_w = 0;
  if (l.names)
    for (unsigned i = 0; i < l.keys; ++i) name_w = std::max(name_w, text_width(names_in[i], small));
  // A long name ends in dots rather than push the keys apart: a third of the card, about five letters and a half of
  // the name's size (the looks size FONT_BEDSIDE_SIZE with the same limit).
  name_w = std::min({name_w, w / 3, (int) lv_font_get_line_height(small) * 47 / 10});
  const int card_h = h + 2 * pad, least = std::max(ui::px(8), card_h * 7 / 100), touch = ui::touch_min();
  const int time_w = text_width("00:00", font), pair_w = text_width("00", font);
  auto key_size = [&](int room) { return std::max(touch, std::min<int>(ui::mm(12), room * 28 / 100)); };
  // What each arrangement needs; the first that fits is taken.
  int d = key_size(h);
  int kg = std::max({ui::px(16), d / 2, l.names ? name_w - d + ui::px(12) : 0});
  if (l.keys && (int) l.keys * d + ((int) l.keys - 1) * kg > w)
    d = std::max(touch, (w - ((int) l.keys - 1) * kg) / (int) l.keys);
  const bool keys_fit = !l.keys || (int) l.keys * d + ((int) l.keys - 1) * kg <= w;
  const int band = l.keys ? d + l.name_gap + l.name_h : 0;
  const bool row = keys_fit && time_w <= w && l.digit_h + band + (l.keys ? 3 : 2) * least <= card_h;
  const int vg = ui::px(12), col_d = std::max(touch, std::min(d, (h - 2 * vg) / 3));
  const int col_w = col_d + (l.names ? ui::px(12) + name_w : 0);
  const bool column = !row && l.keys && l.digit_h <= h && time_w <= w - col_w - ui::px(28) &&
                      (int) l.keys * col_d + ((int) l.keys - 1) * vg <= h;
  const bool stack = !row && !column && keys_fit && pair_w <= w &&
                     2 * l.digit_h + l.line_gap + band + (l.keys ? 3 : 2) * least <= card_h;
  l.mode = row      ? BedsideLayout::ROW
           : column ? BedsideLayout::COLUMN
           : stack  ? BedsideLayout::STACK
                    : BedsideLayout::ROW;
  l.fits = row || column || stack;
  if (l.mode == BedsideLayout::COLUMN) {
    l.key = col_d;
    const int area = w - col_w - ui::px(28);
    l.digits_x = 0;
    l.digits_w = area;
    l.digits_y = (h - l.digit_h) / 2;
    const int y0 = (h - ((int) l.keys * col_d + ((int) l.keys - 1) * vg)) / 2, x = w - col_w;
    for (unsigned i = 0; i < l.keys; ++i) {
      l.key_x[i] = x;
      l.key_y[i] = y0 + i * (col_d + vg);
      l.name_x[i] = x + col_d + ui::px(12);
      l.name_y[i] = l.key_y[i] + (col_d - l.name_h) / 2;
      l.name_w[i] = std::max(1, w - l.name_x[i]);
    }
    return l;
  }
  l.key = d;
  const int tall = l.mode == BedsideLayout::STACK ? 2 * l.digit_h + l.line_gap : l.digit_h;
  // Equal room above, between and below, measured from the card's edge; the middle stops at 14 mm.
  const int free = card_h - tall - band;
  const int mid = l.keys ? std::min(free / 3, ui::mm(14)) : 0, edge = (free - mid) / 2;
  l.digits_x = 0;
  l.digits_w = w;
  l.digits_y = edge - pad;
  const int keys_y = l.digits_y + tall + mid, x0 = (w - ((int) l.keys * d + ((int) l.keys - 1) * kg)) / 2;
  for (unsigned i = 0; i < l.keys; ++i) {
    l.key_x[i] = x0 + i * (d + kg);
    l.key_y[i] = keys_y;
    // A name may be wider than its key, never wider than the card: the outer ones stay inside it.
    const int nw = std::min(w, d + kg - ui::px(4));
    l.name_x[i] = std::clamp(l.key_x[i] + d / 2 - nw / 2, 0, w - nw);
    l.name_y[i] = keys_y + d + l.name_gap;
    l.name_w[i] = nw;
  }
  return l;
}

inline BedsideLayout bedside_layout(int w, int h, int pad, const std::vector<std::string> &names) {
  auto l = bedside_layout_at(w, h, pad, names, bedside_digits());
  if (l.fits) return l;
  for (const auto *font : digit_steps()) {
    if (!font) continue;
    l = bedside_layout_at(w, h, pad, names, font);
    if (l.fits) return l;
  }
  return l;
}

// The names of a bedside clock's keys, in their order (the tiles that name `index` as their clock).
inline std::vector<std::string> bedside_names(size_t index) {
  std::vector<std::string> names;
  for (unsigned k = 0; k < bedside_key_room(); ++k)
    for (size_t i = 0; i < model.count; ++i) {
      const auto &t = model.tiles[i];
      // A key whose name is hidden (overlay "none", firmware 0.17.0+) keeps its place with an empty name.
      if (t.is_key() && (size_t) t.parent == index && t.key == k) {
        names.push_back(!t.overlay ? std::string() : t.name.empty() ? t.entity : t.name);
        break;
      }
    }
  return names;
}

// Parts: 0 the time (the hours when stacked), 1 the minutes when stacked, 2 AM/PM, 3-5 the keys' names.
inline void render_bedside(Widgets &w, const Tile &t, int width, int height) {
  begin_extra(w, Drawn::BEDSIDE, width, height);
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  const int pad = lv_obj_get_style_space_top(w.tile, LV_PART_MAIN);
  const auto names = bedside_names(w.index);
  const auto l = bedside_layout(width, height, pad, names);
  const lv_font_t *font = l.font, *small = small_font ? small_font : w.value_font;
  const std::string time = time_text(now), ampm = am_pm(now);
  const auto ink = theme::color(theme::BEDSIDE), muted = theme::color(theme::MUTED);
  if (l.mode == BedsideLayout::STACK) {
    const size_t colon = time.find(':');
    digit_label(w, 0, font, l.digits_x, l.digits_y, l.digits_w, LV_TEXT_ALIGN_CENTER, time.substr(0, colon));
    digit_label(w, 1, font, l.digits_x, l.digits_y + l.digit_h + l.line_gap, l.digits_w, LV_TEXT_ALIGN_CENTER,
                colon == std::string::npos ? "" : time.substr(colon + 1));
    set_hidden(w.parts[1], false);
  } else {
    digit_label(w, 0, font, l.digits_x, l.digits_y, l.digits_w, LV_TEXT_ALIGN_CENTER, time);
    if (w.parts[1]) set_hidden(w.parts[1], true);
  }
  set_color(w.parts[0], LV_STYLE_TEXT_COLOR, ink);
  if (w.parts[1]) set_color(w.parts[1], LV_STYLE_TEXT_COLOR, ink);
  // AM or PM under the end of the time when the screen shows 12 hours (firmware 0.17.0+): beside it, "10:08" already
  // fills the width the digits were sized for and the letters ran off the glass (GitHub #93).
  if (!ampm.empty()) {
    const int tw = text_width(l.mode == BedsideLayout::STACK ? time.substr(time.find(':') + 1) : time, font);
    const int last = l.mode == BedsideLayout::STACK ? l.digits_y + 2 * l.digit_h + l.line_gap : l.digits_y + l.digit_h;
    const int aw = text_width(ampm, small) + 2, end = l.digits_x + (l.digits_w + tw) / 2;
    auto *p = digit_label(w, 2, small, end - aw, last + ui::px(10), aw, LV_TEXT_ALIGN_LEFT, ampm);
    set_color(p, LV_STYLE_TEXT_COLOR, muted);
    set_hidden(p, false);
  } else if (w.parts[2]) set_hidden(w.parts[2], true);
  for (unsigned i = 0; i < BEDSIDE_KEYS; ++i) {
    if (i < l.keys && l.names && !names[i].empty()) {
      auto *p = part_label(w, 3 + i, small, l.name_x[i], l.name_y[i], l.name_w[i],
                           l.mode == BedsideLayout::COLUMN ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, names[i]);
      lv_label_set_long_mode(p, LV_LABEL_LONG_DOT);
      set_color(p, LV_STYLE_TEXT_COLOR, muted);
      set_hidden(p, false);
    } else if (w.parts[3 + i]) set_hidden(w.parts[3 + i], true);
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
