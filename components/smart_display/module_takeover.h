// A tile that takes the page over (module takeover, tier full), a plugin's (docs/PLUGINS.md "Takeover") or a player's
// (docs/MEDIA_SHOW.md): a tile over the whole page whose drawing runs on behind the top bar, the page bar and the
// margins, to every edge of the glass.
//
// It is a picture, never a hand: the backdrop the plugin draws on lies behind everything of the page, and nothing in it
// takes a touch. The card stays where a full page tile's card is, without its ground, its line and its press, and a
// finger reaches the plugin through that card alone. So the top bar, the page keys, a swipe and Home work as on any
// page, by where things lie and not by a rule the plugin has to keep.
//
// The top bar and the page bar stand on whatever the plugin drew. The points behind their words are read off the
// drawing (read_ground) and bar_ink.h says which ink reads there. Only where neither does the drawing goes away into
// the dark towards that edge of the glass (lay_dusk), under light words. A player's cover comes with its dark at the
// head and the foot in it (docs/MEDIA_SHOW.md), so there the bars are always white, clock and page count too (whiten).
//
// What it knows: the page's object, the backdrop a card has (backdrop_of) and where the bars' words are.
// What it does not know: what a plugin draws, and what a page's sections are (a full page tile has none beside it).
#if defined(SD_MOD_TAKEOVER) && defined(SMART_DISPLAY_MODULE_SITE) && !defined(SMART_DISPLAY_MODULE_TAKEOVER)
#define SMART_DISPLAY_MODULE_TAKEOVER
namespace takeover {
using namespace runtime_tiles;

// A backdrop: `glass`, as large as the glass and behind all that is on the page, holds the room the plugin draws in,
// and over that a dusk under each bar, which is the core's. The room is what everyone else calls the backdrop.
inline lv_obj_t *shown = nullptr;  // the room of the backdrop on the glass
constexpr int TOP = 0, FOOT = 1;   // the two bars, the dusks' order after the room
// A dusk is darkest at the glass's edge, dark enough at the end of the words, and then eases out (a smoothstep in
// straight pieces): a gradient in one piece shows where it begins and ends.
constexpr int DUSK_PARTS = 5;
constexpr float DUSK_EASE[DUSK_PARTS] = {1, 0.84f, 0.5f, 0.16f, 0};
inline lv_obj_t *glass_of(lv_obj_t *room) { return lv_obj_get_parent(room); }

inline lv_obj_t *make() {
  lv_obj_t *page = lv_obj_get_parent(tile_grid);
  const int w = lv_obj_get_width(page), h = lv_obj_get_height(page);
  lv_obj_t *glass = kit::room(page, {0, 0, w, h});
  lv_obj_add_flag(glass, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_to_index(glass, 0);
  lv_obj_t *room = kit::room(glass, {0, 0, w, h});
  lv_obj_set_style_bg_opa(room, LV_OPA_COVER, 0);
  for (int bar = TOP; bar <= FOOT; ++bar) {
    auto *dusk = kit::room(glass, {0, 0, w, 1});
    for (int part = 0; part < DUSK_PARTS; ++part) {
      auto *band = kit::room(dusk, {0, 0, w, 1});
      lv_obj_set_style_bg_opa(band, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_grad_dir(band, LV_GRAD_DIR_VER, 0);
    }
    lv_obj_add_flag(dusk, LV_OBJ_FLAG_HIDDEN);
  }
  return room;
}

inline void drop(lv_obj_t *room) {
  if (shown == room) shown = nullptr;
  if (room && lv_obj_is_valid(room)) lv_obj_delete(glass_of(room));
}

// Scenery takes no finger, whatever a plugin made of it (ui::takes_taps): a key there could lie under the top bar.
inline void hands_off(lv_obj_t *part) {
  lv_obj_remove_flag(part, LV_OBJ_FLAG_CLICKABLE);
  for (uint32_t i = 0; i < lv_obj_get_child_count(part); ++i) hands_off(lv_obj_get_child(part, i));
}

// ---- What is behind a bar's words ----
// A few lines of the room, drawn once more off the glass as LVGL's own snapshot does (lv_snapshot.c, which not every
// board builds and which draws whole objects only): what is really there, whatever drew it. In LVGL's own RGB565, never
// the display's, which may have the two bytes of a pixel swapped (glass::Panel::swapped). The lines run through the
// middle of the words; only what lies behind one of them counts.
inline std::vector<bar_ink::Rgb> read_ground(lv_obj_t *room, const std::vector<lv_area_t> &words) {
  std::vector<bar_ink::Rgb> out;
  if (words.empty()) return out;
  constexpr int LINES = 4, STEP = 4;
#if LV_COLOR_DEPTH == 16
  constexpr lv_color_format_t FORMAT = LV_COLOR_FORMAT_RGB565;
#else
  constexpr lv_color_format_t FORMAT = LV_COLOR_FORMAT_XRGB8888;
#endif
  lv_area_t strip;
  lv_obj_get_coords(room, &strip);
  strip.y1 = std::clamp<int32_t>((words[0].y1 + words[0].y2) / 2 - LINES / 2, strip.y1, strip.y2 - LINES);
  strip.y2 = strip.y1 + LINES - 1;
  lv_draw_buf_t *lines = lv_draw_buf_create(lv_area_get_width(&strip), LINES, FORMAT, LV_STRIDE_AUTO);
  if (!lines) return out;
  lv_draw_buf_clear(lines, nullptr);
  lv_layer_t layer;
  lv_layer_init(&layer);
  layer.draw_buf = lines;
  layer.buf_area = layer._clip_area = layer.phy_clip_area = strip;
  layer.color_format = FORMAT;
  lv_draw_unit_send_event(nullptr, LV_EVENT_CHILD_CREATED, &layer);
  lv_display_t *display = lv_obj_get_display(room), *before = lv_refr_get_disp_refreshing();
  lv_layer_t *head = display->layer_head;
  display->layer_head = &layer;
  lv_refr_set_disp_refreshing(display);
  lv_obj_redraw(&layer, room);
  layer.all_tasks_added = true;
  while (layer.draw_task_head) {
    lv_draw_dispatch_wait_for_request();
    lv_draw_dispatch();
  }
  display->layer_head = head;
  lv_refr_set_disp_refreshing(before);
  lv_draw_unit_send_event(nullptr, LV_EVENT_SCREEN_LOAD_START, &layer);
  lv_draw_unit_send_event(nullptr, LV_EVENT_CHILD_DELETED, &layer);

  for (int y = 0; y < LINES; y += LINES / 2)
    for (const auto &word : words)
      for (int x = std::max(word.x1, strip.x1); x <= std::min(word.x2, strip.x2); x += STEP) {
        const void *at = lv_draw_buf_goto_xy(lines, x - strip.x1, y);
#if LV_COLOR_DEPTH == 16
        const uint16_t p = *static_cast<const uint16_t *>(at);
        out.push_back({uint8_t((p >> 11) * 255 / 31), uint8_t((p >> 5 & 63) * 255 / 63), uint8_t((p & 31) * 255 / 31)});
#else
        out.push_back(bar_ink::rgb(*static_cast<const uint32_t *>(at)));
#endif
      }
  lv_draw_buf_destroy(lines);
  return out;
}

inline void add_word(std::vector<lv_area_t> &words, lv_obj_t *obj) {
  if (!obj || !lv_obj_is_visible(obj)) return;
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  if (lv_area_get_width(&a) > 1) words.push_back(a);
}

inline std::vector<lv_area_t> words_of(int bar) {
  std::vector<lv_area_t> words;
  if (bar == TOP) {
    add_word(words, room_label);
    if (auto *root = header_renderer.root())
      for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) add_word(words, lv_obj_get_child(root, i));
  } else {
    for (lv_obj_t *key : {nav_prev, nav_next})
      if (key && lv_obj_is_visible(key)) add_word(words, page_bar::glyph(key));
    if (nav_number && lv_obj_is_visible(nav_number))
      for (uint32_t i = 0; i < lv_obj_get_child_count(nav_number); ++i)
        add_word(words, lv_obj_get_child(nav_number, i));
  }
  return words;
}

// ---- The bars on it ----
// What each bar has now, and the ground it was chosen for, so a ground that is still the same costs no more than
// reading it.
struct Bar {
  bar_ink::Choice now;
  uint32_t mark = 0;
  bar_ink::Ground ground;
};

inline std::array<Bar, 2> bars;

inline uint32_t mark_of(const std::vector<bar_ink::Rgb> &ground) {
  uint32_t mark = 2166136261u ^ uint32_t(ground.size());
  for (const auto &c : ground) mark = (mark ^ bar_ink::hex(c)) * 16777619u;
  return mark;
}

// The drawing gone into the dark behind a bar: to the edge of the glass from one and a half times the bar's own height.
inline void lay_dusk(lv_obj_t *room, int bar, bool on, const bar_ink::Ground &ground) {
  lv_obj_t *dusk = lv_obj_get_child(glass_of(room), 1 + bar);
  if (on) {
    const int glass = lv_obj_get_height(room), w = lv_obj_get_width(room);
    const int words = (bar == TOP ? int(lv_obj_get_y(tile_grid)) : page_bar::height()) * 3 / 4, ease = words * 3 / 8;
    const int tall = words + (DUSK_PARTS - 1) * ease;
    kit::place(dusk, {0, bar == TOP ? 0 : glass - tall, w, tall});
    const auto color = lv_color_hex(bar_ink::hex(ground.dusk));
    const float enough = ground.strength / 10.0f, edge = 1 - (1 - enough) * 0.3f;
    for (int part = 0; part < DUSK_PARTS; ++part) {
      auto *band = lv_obj_get_child(dusk, part);
      const int from = part ? words + (part - 1) * ease : 0, high = part ? ease : words;
      kit::place(band, {0, bar == TOP ? from : tall - from - high, w, high});
      set_color(band, LV_STYLE_BG_COLOR, color);
      set_color(band, LV_STYLE_BG_GRAD_COLOR, color);
      const auto outer = lv_opa_t(255 * (part ? enough * DUSK_EASE[part - 1] : edge));
      const auto inner = lv_opa_t(255 * enough * DUSK_EASE[part]);
      lv_obj_set_style_bg_main_opa(band, bar == TOP ? outer : inner, 0);
      lv_obj_set_style_bg_grad_opa(band, bar == TOP ? inner : outer, 0);
    }
  }
  set_hidden(dusk, !on);
}

// Both bars on the drawing as it is now.
inline void read_bars(lv_obj_t *room) {
  bool changed = false;
  for (int bar : {TOP, FOOT}) {
    const auto points = read_ground(room, words_of(bar));
    const uint32_t mark = mark_of(points);
    if (bars[bar].now.ink >= 0 && bars[bar].mark == mark) continue;
    bars[bar].mark = mark;
    const auto ink = [](bool dark) { return bar_ink::rgb(theme::hex_in(theme::INK, dark)); };
    bars[bar].ground = bar_ink::read(points, ink(false), ink(true));
    changed = true;
  }
  if (!changed) return;
  const auto next = bar_ink::choose(bars[TOP].ground, bars[FOOT].ground, {bars[TOP].now, bars[FOOT].now});
  for (int bar : {TOP, FOOT}) {
    auto &[now, mark, ground] = bars[bar];
    if (next[bar].ink != now.ink || next[bar].dusk != now.dusk) {
      ESP_LOGD("takeover", "%s bar: %s ink, %d tones off its ground%s", bar == TOP ? "top" : "page",
               next[bar].ink == bar_ink::LIGHT ? "light" : "dark", int(ground.stands[next[bar].ink]),
               next[bar].dusk ? ", over a dusk" : "");
    }
    now = next[bar];
    lay_dusk(room, bar, now.dusk, ground);
  }
}

// What the page bar paints itself, in the keys' look: Back's word and the dots.
inline void paint_page_bar(int page, bool other) {
  theme::LookScope look(other);
  if (nav_back_label) set_color(nav_back_label, LV_STYLE_TEXT_COLOR, theme::color(theme::INK));
  if (nav_number && !lv_obj_has_flag(nav_number, LV_OBJ_FLAG_HIDDEN))
    page_bar::dots(nav_number, model.page_data.ordinal(page), model.page_data.count());
}

// The backdrop a card that takes the page over has, whoever draws on it, and the colour under that drawing.
inline lv_obj_t *backdrop_of(const Widgets &w) {
  lv_obj_t *player = media_show_view::backdrop(w);
  return player ? player : plugin_host::backdrop(w);
}

inline uint32_t ground_of(const Widgets &w) {
  return media_show_view::backdrop(w) ? media_show_view::ground(w) : theme::surface(card_face(w));
}

// ---- The bars over a player's cover ----
inline lv_obj_t *white = nullptr;  // the top bar that is white now

inline void whiten_part(lv_obj_t *part, lv_style_t *style, bool on) {
  if (!part) return;
  if (on) lv_obj_add_style(part, style, 0);
  else lv_obj_remove_style(part, style, 0);
  for (uint32_t i = 0; i < lv_obj_get_child_count(part); ++i) whiten_part(lv_obj_get_child(part, i), style, on);
}

// Every word and sign of both bars in the stage's ink, as the player's own words are: also the clock, slate elsewhere,
// and the page count, grey elsewhere. An item's own colour (a state's, a plugin's) is the item's and stays.
inline void whiten(int page, bool on) {
  static lv_style_t style;
  static uint32_t is = UINT32_MAX;
  const uint32_t ink = theme::stage_ink();
  if (is == UINT32_MAX) lv_style_init(&style);
  if (on && is != ink) {
    is = ink;
    for (auto prop : {LV_STYLE_TEXT_COLOR, LV_STYLE_BORDER_COLOR, LV_STYLE_LINE_COLOR}) {
      lv_style_value_t value;
      value.color = lv_color_hex(ink);
      lv_style_set_prop(&style, prop, value);
    }
    lv_obj_report_style_change(&style);
  }
  lv_obj_t *bar = header_renderer.root();
  if (on != (white && white == bar)) {
    for (lv_obj_t *part : {bar, room_label, nav_prev ? page_bar::glyph(nav_prev) : nullptr,
                           nav_next ? page_bar::glyph(nav_next) : nullptr})
      whiten_part(part, &style, on);
    if (!on) paint_page_bar(page, false);
  }
  white = on ? bar : nullptr;
  if (!on || !nav_number) return;
  // Whoever drew the count or the dots last did so in the page's own tones; a dot that is not this page's stays faint.
  for (uint32_t i = 0; i < lv_obj_get_child_count(nav_number); ++i) {
    auto *part = lv_obj_get_child(nav_number, i);
    set_color(part, lv_obj_check_type(part, &lv_label_class) ? LV_STYLE_TEXT_COLOR : LV_STYLE_BG_COLOR,
              lv_color_hex(ink));
  }
}

// The backdrop of `page`, the page on the glass, and every other one off it; the bars in the look that reads on it.
// Called when a page is placed (`placed`: its card may be a kept one, with its backdrop, and the dots were just
// painted), when that card was drawn, when its pictures came, and once a second.
inline void show(int page, bool placed) {
  const Widgets &w = widgets[0];
  const bool wanted = w.tile && w.index < model.count && model.tiles[w.index].takeover;
  lv_obj_t *room = wanted ? backdrop_of(w) : nullptr;
  if (shown != room) {
    if (shown) lv_obj_add_flag(glass_of(shown), LV_OBJ_FLAG_HIDDEN);
    if (room) lv_obj_remove_flag(glass_of(room), LV_OBJ_FLAG_HIDDEN);
    shown = room;
    bars = {};
  }
  const bool cover = room && media_show_view::backdrop(w);
  if (!cover && white) whiten(page, false);
#ifdef SD_MOD_DOCK
  // Without a backdrop a Dock under the tiles is in the screen's own look, whichever bar the page before it turned.
  if (!room) dock::look_to(false);
#endif
  if (!room && !(nav_prev && lv_obj_has_flag(nav_prev, theme::OTHER_LOOK_FLAG))) return;
  bool other[2] = {false, false};
  if (room) {
    set_color(room, LV_STYLE_BG_COLOR, lv_color_hex(ground_of(w)));
    hands_off(room);
    lv_obj_update_layout(lv_obj_get_parent(glass_of(room)));
    if (!cover) read_bars(room);
    for (int bar : {TOP, FOOT})
      other[bar] = cover ? !theme::screen_dark
                         : bars[bar].now.ink >= 0 && (bars[bar].now.ink == bar_ink::LIGHT) != theme::screen_dark;
  }
#ifdef SD_MOD_DOCK
  // A Dock under the tiles stands on the drawing, in the look its top bar reads in.
  if (room) dock::look_to(other[TOP]);
#endif
#ifdef SD_MOD_SECTIONS
  // Without a backdrop the top bar is the page's own: sections::show placed it.
  if (room && header_other_look != other[TOP]) sections::look_to_bar(other[TOP], other[TOP]);
  if (!nav_prev || !nav_next) return;
  const bool was = lv_obj_has_flag(nav_prev, theme::OTHER_LOOK_FLAG);
  for (lv_obj_t *key : {nav_prev, nav_next}) sections::look_to(key, other[FOOT]);
  if (was != other[FOOT] || (placed && other[FOOT])) paint_page_bar(page, other[FOOT]);
#endif
  if (cover) whiten(page, true);
}

// The page on the glass once more: what was drawn of it changed.
inline void look() { show(applied_page, false); }
}  // namespace takeover
#endif
