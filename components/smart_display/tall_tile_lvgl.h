// A tile of two rows or more: its head, and under it what the type has for the room (keys, a slider, a dial, a cover).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the places themselves, which tall_tile.h and climate_tile.h work out.
// What proves it: tests/test_layout_audit.py, tests/test_climate_tile.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A player's volume standing at the right of its taller card (volume_playback on a card wider than high), beside its
// playback keys: one of the card's own parts, so it stays inside the card's content however the keys stand, with the
// tile slider's look (kit::slider) and colours (style_panel's: the fill in the accent over 20 % of it).
constexpr unsigned MEDIA_STANDING_PART = 34;
inline void media_standing(Widgets &w, const Tile &t, int x, int y, int width, int height) {
  auto *&s = w.parts[MEDIA_STANDING_PART];
  if (s && !lv_obj_check_type(s, &lv_slider_class)) {
    lv_obj_delete(s);
    s = nullptr;
  }
  const kit::Slider look{
      .at = {x, y, width, height}, .standing = true, .on_move = slider_event, .user = (void *) (uintptr_t) w.index};
  if (!s) s = kit::slider(w.extra, look);
  else kit::shape(s, look);
  const lv_color_t fill = t.muted ? theme::color(theme::OFF) : w.panel_accent, card = lv_color_hex(card_surface(w));
  set_color(s, LV_STYLE_BG_COLOR, lv_color_mix(fill, card, 51), LV_PART_MAIN);
  set_color(s, LV_STYLE_BG_COLOR, fill, LV_PART_INDICATOR);
  slider_follow(s, t);
  lv_obj_set_hidden(s, false);
}

// A light's presets on a card of one cell (module light_presets): its heading over a row of the keys, as a taller card
// has its controls under its name.
inline bool preset_cell(const Widgets &w, const Tile &t) {
#ifdef SD_MOD_LIGHT_PRESETS
  return !w.wide && !w.full && t.row_span() == 1 && t.domain() == Domain::LIGHT &&
         tile_controls::panel_kind(t) == "presets";
#else
  (void) w;
  (void) t;
  return false;
#endif
}

// The faces a thermostat's number can take on a taller card, the largest first.
inline std::array<const lv_font_t *, climate_tile::FACES> climate_tile_faces(const Widgets &w) {
  return {setpoint_font, watch_value_font, control_font ? control_font : w.title_font};
}

// What a thermostat's controls on a taller card are made of (climate_tile.h): its faces as its target needs them.
inline climate_tile::Metrics climate_tile_metrics(const Widgets &w, const Tile &t, int touch, int gap, int caption_h) {
  const float value = tile_controls::edit_target(t);
  // A range's chip carries an icon beside the number (two digits' room for it) and is measured by its widest
  // temperature.
  const std::string target = tile_controls::climate_range(t) ? tile_controls::widest_setpoint(t) + "88"
                             : std::isfinite(value) ? tile_controls::format_value(value, tile_controls::edit_step(t),
                                                                                  tile_controls::setpoint_suffix(t))
                                                    : std::string("--");
  climate_tile::Metrics cm;
  cm.large = ui::large();
  cm.touch = touch;
  cm.gap = gap;
  cm.max_width = ui::control_max_width();
  // What the - and + stay clear of (ui::wide_key): the widest number of this thermostat and the widest line
  // under it, so a step or a tenth of a degree in the room never moves a key.
  const std::string most = tile_controls::widest_setpoint(t);
  const std::string line = screen_text::fill(
      txt::climate_now, "value", tile_controls::reading_text(t, tile_controls::humidifier(t) ? 88.0f : 88.8f));
  cm.caption_w = text_width(line, w.value_font);
  const auto faces = climate_tile_faces(w);
  for (int f = 0; f < climate_tile::FACES; ++f) {
    const bool usable = faces[f] && face_covers(faces[f], target);
    cm.face_h[f] = usable ? lv_font_get_line_height(faces[f]) : 0;
    cm.face_w[f] = usable ? text_width(target, faces[f]) + 2 : 0;
    cm.most_w[f] = usable ? text_width(most, faces[f]) + 2 : 0;
  }
  cm.caption_h = caption_h;
  return cm;
}

// ---- What goes where on a taller card ----
// Worked out once per drawing (tall_plan), and then read by each part of the card below.
struct TallPlan {
  int width, height;  // the room the head, the words and the keys share
  int whole_width;    // the card's own, with a volume that stands at the right
  int touch, gap;
  int standing = 0;  // the standing volume's height, or VOLUME_NONE or VOLUME_BESIDE (layout_panel)
  bool selected;     // the controls the tile chose have a place
  tall_tile::Metrics m;
  tall_tile::Layout l;
  cover_tile::Layout cover;
  bool beside = false;         // a cover's controls stand at the right of its head
  climate_tile::Layout alone;  // a thermostat as it is without the page bar
  int bar_takes = 0;           // what the page bar takes of its height
};

// A player's volume beside its keys: on a card wider than high it stands at the right, the whole height of the card,
// and the heading, the track and the keys share the rest; on a narrower card it lies over the keys as a second row.
inline void plan_media_volume(TallPlan &plan, const Tile &t, int key) {
  const int lane = key, inner = plan.width - lane - plan.gap;
  auto beside = plan.m;
  beside.width = inner;
  // Between - and + it shares the keys' row, which is one row for the track to stand over, where the card has the
  // width.
  if (tile_controls::media_volume_steps(t)) {
    if (volume_beside_key(plan.width, plan.gap) >= ui::touch_min()) {
      plan.standing = VOLUME_BESIDE;
      return;
    }
  } else if (plan.width * 4 >= plan.height * 5 && inner >= 3 * key + 2 * plan.gap && tall_tile::layout(beside).fits) {
    plan.m = beside;
    plan.standing = plan.height;
    plan.width = inner;
    return;
  }
  auto both = plan.m;
  both.row_heights = {key + 2, key + 2};
  both.row_count = 2;
  if (tall_tile::layout(both).fits) plan.m = both;
  else plan.standing = VOLUME_NONE;
}

// A light's slider with its presets under it takes two rows, the second as high as the keys and the ring round one; the
// presets alone take that row, on a card of one cell and on a taller one.
inline void plan_light_presets(TallPlan &plan, const Tile &t) {
#ifdef SD_MOD_LIGHT_PRESETS
  const std::string kind = tile_controls::panel_kind(t);
  const int keys = light_presets::tile_key() + 2 * light_presets::ring();
  if (kind == "brightness_presets" && t.presets) {
    auto both = plan.m;
    both.row_heights = {plan.touch + 2, keys};
    both.row_count = 2;
    if (tall_tile::layout(both).fits) plan.m = both;
  }
  if (kind == "presets") plan.m.row_heights = {keys, 0};
#else
  (void) plan;
  (void) t;
#endif
}

// Where a cover's keys, bars or slats stand: under its head, or at the right of it.
inline void plan_cover(TallPlan &plan, const Widgets &w, const Tile &t) {
  auto m = plan.m;
  m.row_count = 0;
  const auto under = [&](const tall_tile::Metrics &head) {
    return cover_tile_layout(t, tall_tile::layout(head).body, plan.touch, plan.gap, plan.m.state_h);
  };
  plan.cover = under(m);
  // A cover keeps beside a page bar what it has without one, its keys or its slats: the circle beside its name gives
  // what they miss, as a thermostat's does (climate_tile::head_icon).
  if (const int takes = t.domain() == Domain::COVER ? page_bar_takes(t) : 0) {
    auto whole = m;
    whole.height += takes;
    const auto alone = under(whole);
    for (auto tight = m; plan.cover.tier < alone.tier && tight.icon > plan.m.name_h + plan.m.state_h;) {
      --tight.icon;
      const auto got = under(tight);
      if (got.tier > plan.cover.tier) {
        plan.cover = got;
        plan.m.icon = tight.icon;
      }
    }
  }
  // A card (not a full page) at least twice as wide as high puts its heading at the left and the controls at the right,
  // where that gives them a richer layout than under the heading (a CYD's 2x2: two bars instead of one and its swap
  // key). Only where the whole name fits the left half: a name cut short is worse than a poorer layout under it. One
  // row high a window stands there whatever the name, and so do the slats a tile chose on a card of more columns that
  // has no room for them under its name: the name rolls.
  const int half = plan.width / 2, circle = std::min(w.base_circle, plan.width / 6);
  const bool rolls = t.row_span() == 1 && (cover_windowed(t) || (t.column_span() > 1 && !plan.cover.fits));
  if (w.full || plan.width < 2 * plan.height) return;
  if (!rolls && text_width(lv_label_get_text(w.title), w.title_font) > half - circle - plan.gap) return;
  const auto side = cover_tile_layout(t, {half + plan.gap, 0, plan.width - half - plan.gap, plan.height}, plan.touch,
                                      plan.gap, plan.m.state_h);
  if (side.fits && (!plan.cover.fits || side.tier > plan.cover.tier)) {
    plan.cover = side;
    plan.beside = true;
  }
}

// A thermostat's modes on its card: the keys of the bar, or none where the tile chose no bar.
struct ClimateModes {
  std::array<tile_controls::Key, CLIMATE_MODE_PARTS> keys;
  int count = 0;
  explicit ClimateModes(const Tile &t) {
    if (tile_controls::climate_modes_selected(t)) count = (int) tile_controls::climate_bar_keys(t, keys);
  }
};

// A thermostat looks the same with and without a page bar (climate_tile.h): what it would be in the height the bar
// takes of it as well, and a circle beside its name that gives what the controls miss.
inline void plan_climate(TallPlan &plan, const Widgets &w, const Tile &t) {
  plan.bar_takes = page_bar_takes(t);
  if (!plan.bar_takes) return;
  auto &m = plan.m;
  const int modes = ClimateModes(t).count;
  const auto cm = climate_tile_metrics(w, t, plan.touch, plan.gap, m.state_h);
  const auto body_top = [&](int icon, int more) {
    auto head = m;
    head.icon = icon;
    head.height += more;
    return tall_tile::layout(head).body.y;
  };
  plan.alone =
      climate_tile::layout(cm, plan.width, body_top(m.icon, plan.bar_takes), plan.height + plan.bar_takes, modes);
  m.icon = climate_tile::head_icon(cm, plan.width, plan.height, modes, plan.alone, m.icon, m.name_h + m.state_h,
                                   [&](int icon) { return body_top(icon, 0); });
}

inline TallPlan tall_plan(const Widgets &w, const Tile &t, bool selected, int width, int height) {
  const int gap = ui::px(ui::large() ? 8 : 4);
  // On large glass the keys grow with the card (ui::grown_key); layout_panel gives a taller card's panel the same key.
  const int touch = ui::grown_key(kit::chip(), height, std::min(width, ui::control_max_width()), true);
  const int key = t.domain() == Domain::MEDIA_PLAYER ? media_tall_key(touch, height) : touch;
  selected = selected && tile_controls::panel_available(t);
  TallPlan plan{.width = width,
                .height = height,
                .whole_width = width,
                .touch = touch,
                .gap = gap,
                .selected = selected,
                .m = {width,
                      height,
                      (int) lv_font_get_line_height(w.title_font),
                      (int) lv_font_get_line_height(w.value_font),
                      w.base_circle,
                      gap,
                      ui::touch_min(),
                      ui::control_max_width(),
                      {key + 2, 0},
                      selected ? 1 : 0}};
  if (selected && !w.full && tile_controls::media_volume_selected(t) && tile_controls::media_volume_able(t))
    plan_media_volume(plan, t, key);
  if (selected) plan_light_presets(plan, t);
  plan_cover(plan, w, t);
  if (plan.cover.fits) {
    plan.selected = false;
    plan.m.row_count = 0;
  }
  if (plan.selected && tile_controls::thermostat(t)) plan_climate(plan, w, t);
  plan.l = tall_tile::layout(plan.m);
  // An unusual override can leave too little physical room for the selection: the head and its card stay, rather than
  // keys that are cut.
  if (!plan.l.fits) {
    plan.selected = false;
    plan.m.row_count = 0;
    plan.l = tall_tile::layout(plan.m);
  }
  return plan;
}

// ---- The head: the circle, the name and the state ----
// As one stack in the middle of the card (tall_tile::action).
inline void place_stack(Widgets &w, const tall_tile::ActionLayout &a, const lv_font_t *icon, const lv_font_t *name) {
  kit::place(w.circle, a.icon);
  set_font(w.icon, icon);
  center_icon(w.icon);
  set_font(w.title, name);
  set_text_align(w.title, LV_TEXT_ALIGN_CENTER);
  kit::place(w.title, a.title);
  set_font(w.value, w.value_font);
  set_text_align(w.value, LV_TEXT_ALIGN_CENTER);
  kit::place(w.value, {a.state.x, a.state.y, a.state.w, std::max(1, a.state.h)});
  set_hidden(w.value, a.state.empty());
}

// A smaller circle than the card's own takes the small icon.
inline const lv_font_t *stack_icon(const Widgets &w, const tall_tile::ActionLayout &a) {
  return a.icon.w >= w.base_circle || !mini_icon_font ? w.icon_font : mini_icon_font;
}

// A row: the circle at the left, the name and the state beside it, in the middle of `height`.
inline void place_head(Widgets &w, const Tile &t, const TallPlan &plan, int width, int height, int circle, bool state) {
  const lv_font_t *icon = heading_icon(w, circle, height, width);
  const int x = circle + plan.gap, wide = std::max(1, width - x);
  const int y = (height - plan.m.name_h - (state ? plan.m.state_h : 0)) / 2;
  kit::place(w.circle, {0, (height - circle) / 2, circle, circle});
  set_font(w.icon, icon);
  center_icon(w.icon);
  set_font(w.title, w.title_font);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  kit::place(w.title, {x, y, wide, plan.m.name_h});
  set_font(w.value, w.value_font);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  kit::place(w.value, {x, y + plan.m.name_h, wide, plan.m.state_h});
  set_hidden(w.value, !state);
  tile_picture_place(w, t, circle, 0, (height - circle) / 2);
}

// The settings, a page and a call have no controls: icon, name and state as one stack. False where that has no room.
inline bool built_in_stack(Widgets &w, const TallPlan &plan) {
  const auto a = tall_tile::action(plan.width, plan.height, w.base_circle, lv_font_get_line_height(w.icon_font),
                                   plan.m.name_h, lv_label_get_text(w.value)[0] ? plan.m.state_h : 0, plan.gap);
  if (!a.fits) return false;
  hide_panel(w);
  hide_extra(w);
  place_stack(w, a, stack_icon(w, a), w.title_font);
  return true;
}

// A card that only switches (a lamp, a switch, a fan) or only runs (a script, a scene, a button), with no other control
// chosen: two rows tall, one column or two, it is one big key (firmware 0.17.0+), as the same card over a whole page
// is.
inline bool big_key(const Tile &t) {
  const auto d = t.domain();
  return (d == Domain::LIGHT || d == Domain::SWITCH || d == Domain::INPUT_BOOLEAN || d == Domain::FAN ||
          d == Domain::SCRIPT || d == Domain::SCENE || d == Domain::BUTTON || d == Domain::INPUT_BUTTON) &&
         t.inline_control != "slider" &&
         (t.controls.empty() || t.controls == "toggle" || t.controls == "run" || t.controls == "none" ||
          t.controls == "auto");
}

// An on/off or run card two rows tall is one big key (firmware 0.17.0+, big_key): a large circle, the name in the
// page's headline size and the state under it, and no switch or run key: the whole card is what you tap. A low card
// takes the small icon, then the tile's own title size. False where even those have no room.
inline bool big_key_stack(Widgets &w, const Tile &t, const TallPlan &plan) {
  // The page's headline size for the name when the whole name fits the card, else the tile's own title size.
  const lv_font_t *name = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
  if (text_width(lv_label_get_text(w.title), name) > plan.width) name = w.title_font;
  const int circle = std::min(plan.width, plan.height) * 44 / 100;
  for (const auto *face : {name, w.title_font})
    for (const auto *icon : {w.icon_font, mini_icon_font}) {
      if (!icon) continue;
      const auto a = tall_tile::action(plan.width, plan.height, circle, lv_font_get_line_height(icon),
                                       lv_font_get_line_height(face), plan.l.state ? plan.m.state_h : 0, plan.gap);
      if (!a.fits) continue;
      hide_panel(w);
      hide_extra(w);
      const lv_font_t *const large = a.icon.w >= ui::px(96) ? large_icon_face(icon_for(t)) : nullptr;
      place_stack(w, a, large ? large : icon, face);
      tile_picture_place(w, t, a.icon.w, a.icon.x, a.icon.y);
      return true;
    }
  return false;
}

// An on/off card has no value for its body: icon, name, state and the switch stand as one stack in the middle, the way
// a built-in action card does, on every grid and glass. Too little room keeps the heading above the switch.
inline void switch_stack(Widgets &w, const Tile &t, const TallPlan &plan) {
  const int pw = lv_obj_get_style_width(w.panel, LV_PART_MAIN), ph = lv_obj_get_style_height(w.panel, LV_PART_MAIN);
  const auto a = tall_tile::action(plan.width, plan.height, w.base_circle, lv_font_get_line_height(w.icon_font),
                                   plan.m.name_h, plan.l.state ? plan.m.state_h : 0, plan.gap, pw, ph);
  if (!a.fits) return;
  place_stack(w, a, stack_icon(w, a), w.title_font);
  lv_obj_set_pos(w.panel, a.control.x, a.control.y);
  tile_picture_place(w, t, a.icon.w, a.icon.x, a.icon.y);
}

// ---- The controls ----
// The panel in its rows: one row, or the volume's and the keys' with the gap between them. False where it does not fit.
inline bool place_panel(Widgets &w, const Tile &t, const TallPlan &plan) {
  if (!plan.selected || !layout_panel(w, t, plan.width, plan.height, plan.standing)) return false;
  const auto &rows = plan.l.rows;
  const int pw = lv_obj_get_style_width(w.panel, LV_PART_MAIN), ph = lv_obj_get_style_height(w.panel, LV_PART_MAIN);
  const int top = rows[0].y, room = rows[plan.l.count > 1 ? 1 : 0].bottom() - top;
  if (pw > plan.width || ph > room) return false;
  // Beside a standing volume the keys start at the card's left, under the track and the name: one left edge for the
  // card's words and keys, the volume its counterweight at the right (centred in the room left, they looked off).
  lv_obj_set_pos(w.panel, plan.standing > 0 ? 0 : (plan.width - pw) / 2, top + (room - ph) / 2);
  return true;
}

// The line under a thermostat's number that says what the room is now. It lives in the pill beside the number (its
// fourth child), so the panel is one block.
inline void climate_now_line(Widgets &w, const Tile &t, bool shown, const climate_tile::Rect &at) {
  if (lv_obj_get_child_count(w.pill) < 4) {
    auto *made = lv_label_create(w.pill);
    lv_obj_set_clickable(made, false);
    lv_label_set_long_mode(made, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(made, LV_TEXT_ALIGN_CENTER, 0);
  }
  auto *line = lv_obj_get_child(w.pill, 3);
  shown = shown && std::isfinite(t.current);
  set_hidden(line, !shown);
  if (!shown) return;
  set_font(line, w.value_font);
  label(line, screen_text::fill(txt::climate_now, "value", tile_controls::reading_text(t, t.current)));
  set_color(line, LV_STYLE_TEXT_COLOR, theme::color(theme::MUTED));
  kit::place(line, at);
}

// Home Assistant's thermostat in two groups (firmware 0.3.3, climate_tile.h): the number between - and + is the first
// thing, the mode bar the second; the circle in the head switches it as well. The big form stands the number large in
// the middle with the bar under it, the row form puts a stepper and the bar on one finger's row. Which modes the bar
// shows is tile_controls::climate_bar_keys: off, heat and cool first, the current one always. False where neither form
// fits.
inline bool climate_controls(Widgets &w, const Tile &t, const TallPlan &plan) {
  using climate_tile::Form;
  const ClimateModes modes(t);
  const auto cm = climate_tile_metrics(w, t, plan.touch, plan.gap, plan.m.state_h);
  const int top = plan.l.body.y;
  const auto l = plan.bar_takes ? climate_tile::beside_bar(cm, plan.width, top, plan.height, modes.count, plan.alone)
                                : climate_tile::layout(cm, plan.width, top, plan.height, modes.count);
  if (l.form == Form::none) {
    w.hand_r = 0;
    hide_panel(w);
    return false;
  }
  const bool row = l.form == Form::row;
  w.hand_r = row ? 1 : 2;
  // The big form's number stands taller than its keys and has the "now" line under it: the panel holds all of them, or
  // the digits are cut at its edge and the line lies under the panel.
  const int from = std::min(l.minus.y, l.number.y);
  const int to = std::max({l.minus.bottom(), l.number.bottom(), l.caption ? l.caption_box.bottom() : 0});
  const auto area = row ? l.stepper : climate_tile::Rect{l.minus.x, from, l.plus.right() - l.minus.x, to - from};
  const auto inside = [&](const climate_tile::Rect &r) {
    return climate_tile::Rect{r.x - area.x, r.y - area.y, r.w, r.h};
  };
  kit::place(w.panel, area);
  lv_obj_set_size(w.pill, area.w, area.h);
  for (int n = 0; n < 2; ++n) {
    const auto key = inside(n ? l.plus : l.minus);
    kit::place(w.keys[n], key);
    lv_obj_set_style_bg_opa(w.keys[n], LV_OPA_COVER, 0);
    lv_obj_set_style_radius(w.keys[n], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_ext_click_area(w.keys[n], row ? cm.inset() : 0);
    key_icon(w.key_icons[n], key.w, key.h);
  }
  const lv_font_t *font = climate_tile_faces(w)[l.face];
  const auto number = inside(l.number);
  set_font(w.pill_value, font);
  kit::place(w.pill_value, number);
  range_chip(w, t, number.x, number.y, number.w, number.h, number.h, {font, watch_value_font, w.value_font});
  climate_now_line(w, t, l.caption, inside(l.caption_box));
  if (!l.bar.empty()) draw_mode_bar(w, t, w.extra, w.parts[2], &w.parts[4], l.bar, l.room, cm, ui::large());
  return true;
}

// ---- The body: what the tile says large ----
// A line of it, in part `i`. False where it has no words or no room.
inline bool tall_words(Widgets &w, const Tile &t, int i, const std::string &value, const lv_font_t *font,
                       const tall_tile::Rect &at, lv_text_align_t align) {
  if (value.empty() || at.h < (int) lv_font_get_line_height(font)) return false;
  auto *line = part_label(w, i, font, at.x, at.y, at.w, align, value);
  if (t.domain() == Domain::MEDIA_PLAYER && i == 0) marquee(line, true, tile_picture_marquee_ready(w, t));
  else if (lv_label_get_long_mode(line) != LV_LABEL_LONG_DOT) lv_label_set_long_mode(line, LV_LABEL_LONG_DOT);
  lv_obj_set_hidden(line, false);
  return true;
}

// One line in the middle of the body.
inline bool tall_value(Widgets &w, const Tile &t, const std::string &value, const lv_font_t *font,
                       const TallPlan &plan) {
  const auto &body = plan.l.body;
  const int y = body.y + std::max(0, (body.h - static_cast<int>(lv_font_get_line_height(font))) / 2);
  return tall_words(w, t, 0, value, font, {0, y, plan.width, body.h}, LV_TEXT_ALIGN_CENTER);
}

// The state goes and the name takes the middle of the head: the body says it.
inline void name_alone(Widgets &w, const TallPlan &plan) {
  set_hidden(w.value, true);
  lv_obj_set_y(w.title, (plan.l.header.h - plan.m.name_h) / 2);
}

// A card that shows its value large does not repeat it in small type under the name. A second line of the user's own
// (other words, another value) differs from the headline and stays.
inline void drop_repeat(Widgets &w, const TallPlan &plan, const std::string &headline) {
  if (headline.empty() || lv_obj_is_hidden(w.value)) return;
  const std::string state = lv_label_get_text(w.value);
  if (state == headline || state.rfind(headline + " ", 0) == 0) name_alone(w, plan);
}

// The track over its artist, in the largest step of the board's text fonts that fits (docs/RESPONSIVE.md, "One set of
// fonts"): on a large card the track in the large value's face with its artist in the top bar's, then the page headline
// over the small text, then the tile's name. The large face only where the whole title fits the width (a marquee that
// size reads badly) and leaves its artist line room; the artist gives way before the title steps down.
inline void media_body(Widgets &w, const Tile &t, const TallPlan &plan) {
  const auto &x = t.extra();
  const auto &body = plan.l.body;
  const std::string title = fresh() && t.available() && media_card::has_track(t.state) ? x.media_title : std::string();
  const std::string artist = media_card::subtitle(x.media_artist, x.media_album);
  struct Step {
    const lv_font_t *title, *artist;
    bool whole;  // only with the whole title
  };
  const lv_font_t *headline = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
  const Step steps[] = {{watch_value_font, control_font ? control_font : w.value_font, true},
                        {headline, w.value_font, false},
                        {w.title_font, w.value_font, false}};
  Step chosen = steps[2];
  bool two = false;
  for (const auto &step : steps) {
    if (!step.title || !face_covers(step.title, title)) continue;
    const int title_h = lv_font_get_line_height(step.title), artist_h = lv_font_get_line_height(step.artist);
    if (title_h > body.h || (step.whole && (title.empty() || text_width(title, step.title) > plan.width))) continue;
    const bool both = !artist.empty() && body.h >= title_h + artist_h + plan.gap / 2;
    if (step.whole && !artist.empty() && !both) continue;
    chosen = step;
    two = both;
    break;
  }
  const int title_h = lv_font_get_line_height(chosen.title), artist_h = lv_font_get_line_height(chosen.artist);
  // No room between the head and the controls (a narrow card on a CYD): the line under the name keeps the track.
  if (title_h > body.h + plan.gap) return;
  const int y = body.y + std::max(0, (body.h - title_h - (two ? artist_h + plan.gap / 2 : 0)) / 2);
  if (tall_words(w, t, 0, title, chosen.title, {0, y, plan.width, title_h}, LV_TEXT_ALIGN_LEFT))
    drop_repeat(w, plan, title);
  if (two)
    tall_words(w, t, 1, artist, chosen.artist, {0, y + title_h + plan.gap / 2, plan.width, artist_h},
               LV_TEXT_ALIGN_LEFT);
}

// A text's value (docs/TEXT_ENTITY.md) fills the body under the head, from its top, over as many lines as it holds, the
// last ending in dots: a long note reads whole, and the name stays at the top. One line of a short value stands in the
// middle of the body, as any value does. A card of one row keeps its one line under the name.
inline void text_body(Widgets &w, const Tile &t, const TallPlan &plan) {
  const auto &body = plan.l.body;
  const std::string value = tile_controls::text_shown(t);
  const lv_font_t *font = w.value_font;
  const int line = lv_font_get_line_height(font), lines = std::min(8, line > 0 ? body.h / line : 0);
  const bool one = text_width(value, font) <= plan.width;
  const int y = one ? body.y + (body.h - line) / 2 : body.y;
  if (lines == 0 || !tall_words(w, t, 0, value, font, {0, y, plan.width, body.h}, LV_TEXT_ALIGN_LEFT)) return;
  if (!one) lv_obj_set_height(w.parts[0], lines * line);
  // The body is the value: the line under the name would repeat it (cut short, which drop_repeat cannot see).
  name_alone(w, plan);
}

inline void value_body(Widgets &w, const Tile &t, const TallPlan &plan) {
  const bool light = t.domain() == Domain::LIGHT;
  const std::string value = light ? light_value_text(t) : card_status(t, true);
  // A light's percentage that cannot take the large face (its slider and presets under it) steps down to the controls'
  // regular face, never the bold name's: a value, not a heading.
  const lv_font_t *font = w.value_font;
  for (const auto *step : {watch_value_font, light && control_font ? control_font : w.title_font, w.value_font})
    if (step && face_covers(step, value) &&
        tall_tile::fits_text(plan.l.body, text_width(value, step), lv_font_get_line_height(step))) {
      font = step;
      break;
    }
  if (tall_value(w, t, value, font, plan)) drop_repeat(w, plan, value);
}

inline void tall_body(Widgets &w, const Tile &t, const TallPlan &plan) {
  if (t.domain() == Domain::MEDIA_PLAYER) return media_body(w, t, plan);
  if (tile_controls::thermostat(t) && std::isfinite(t.current)) {
    const bool large = watch_value_font && lv_font_get_line_height(watch_value_font) <= plan.l.body.h;
    tall_value(w, t, tile_controls::reading_text(t, t.current), large ? watch_value_font : w.value_font, plan);
    return;
  }
  if (tile_controls::text_value(t) && !t.secret) return text_body(w, t, plan);
  if (!t.builtin() && fresh() && t.available()) value_body(w, t, plan);
}

// ---- The card ----
// False only for a full-page cover whose slat group cannot be drawn here (no tilt, or too little room): the caller then
// draws the ordinary full card with the primary controls, untouched by this function.
inline bool render_tall(Widgets &w, const Tile &t, bool selected, int width, int height) {
  auto plan = tall_plan(w, t, selected, width, height);
  if ((w.full || t.row_span() == 1) && !plan.cover.fits && !tile_controls::climate_modes_selected(t) &&
      !preset_cell(w, t)) {
    if (w.drawn == Drawn::COVER_TILT) hide_extra(w);
    return false;
  }
  lv_obj_set_hidden(w.slider, true);
  lv_obj_set_hidden(w.unit, true);
  if (!plan.l.fits) {
    hide_extra(w);
    hide_panel(w);
    return true;
  }
  if ((t.is_settings() || t.is_page() || t.is_call()) && built_in_stack(w, plan)) return true;
  if (t.row_span() >= 2 && !w.full && big_key(t) && big_key_stack(w, t, plan)) return true;
  if (plan.cover.fits && plan.beside)
    place_head(w, t, plan, plan.width / 2, height, std::min(w.base_circle, plan.width / 6), true);
  else
    place_head(w, t, plan, plan.width, plan.l.header.h, std::min({w.base_circle, plan.l.header.h, plan.width / 3}),
               plan.l.state);
  if (plan.cover.fits) {
    render_cover_tile(w, t, plan.cover, width, height);
    return true;
  }
  const bool panel = place_panel(w, t, plan);
  if (!panel) hide_panel(w);
  begin_extra(w, Drawn::TALL, plan.whole_width, height);
  for (auto *part : w.parts)
    if (part) lv_obj_set_hidden(part, true);
  if (panel && plan.standing > 0)
    media_standing(w, t, plan.width + plan.gap, 0, plan.whole_width - plan.width - plan.gap, plan.standing);
  if (panel && tile_controls::thermostat(t) && w.panel_mode == "setpoint") {
    if (climate_controls(w, t, plan)) return true;
    tall_tile::free_rows(plan.l, height);  // what the room reads stands there, large
  }
  if (panel && w.panel_mode == "toggle") {
    switch_stack(w, t, plan);
    return true;
  }
  tall_body(w, t, plan);
  return true;
}

// A player's volume over its album cover, its slider or its - and +: light glass the cover shows through, with what is
// on it in the light ink of the card's words. Without the cover it has style_panel's colours again.
inline void volume_on_cover(Widgets &w, const Tile &t, bool photo) {
  if (t.domain() != Domain::MEDIA_PLAYER) return;
  const auto ink = theme::color(photo && t.muted ? theme::CAMERA_NOTE : theme::CAMERA_INK);
  const auto glass = [&](lv_obj_t *part) {
    lv_obj_set_style_bg_opa(part, photo ? LV_OPA_20 : LV_OPA_COVER, 0);
    if (photo) set_color(part, LV_STYLE_BG_COLOR, theme::color(theme::CAMERA_INK));
  };
  if (w.pill) {
    glass(w.pill);
    set_color(w.pill_value, LV_STYLE_TEXT_COLOR, photo ? ink : t.muted ? theme::color(theme::MUTED) : w.panel_text);
  }
  for (unsigned n = 0; n < w.keys.size(); ++n)
    if (w.keys[n] && (w.panel_mode == "volume" || (w.pill && lv_obj_get_parent(w.keys[n]) == w.pill))) {
      glass(w.keys[n]);
      if (photo) set_color(w.key_icons[n], LV_STYLE_TEXT_COLOR, theme::color(theme::CAMERA_INK));
    }
  for (auto *slider : {w.control_slider, w.parts[MEDIA_STANDING_PART]})
    if (slider && lv_obj_check_type(slider, &lv_slider_class)) {
      glass(slider);
      if (photo) {
        set_color(slider, LV_STYLE_BG_COLOR, ink, LV_PART_INDICATOR);
        set_color(slider, LV_STYLE_BG_COLOR, theme::color(theme::CAMERA_PAGE), LV_PART_KNOB);
      } else {
        lv_obj_remove_local_style_prop(slider, LV_STYLE_BG_COLOR, LV_PART_KNOB);
      }
    }
}

inline void media_large_style(Widgets &w, const Tile &t);
inline void style_tall(Widgets &w, const Tile &t) {
  if (w.drawn == Drawn::MEDIA_LARGE) {
    media_large_style(w, t);
    return;
  }
  // A thermostat's stepper (render_tall, climate_tile.h): a grey pill with white keys on one row, or the keys alone
  // in grey beside a big number. The number is grey while the thermostat is off.
  if (tile_controls::thermostat(t) && w.drawn == Drawn::TALL && w.panel_mode == "setpoint" && w.pill &&
      (w.hand_r == 1 || w.hand_r == 2)) {
    const bool row = w.hand_r == 1;
    lv_obj_set_style_bg_opa(w.pill, row ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    set_color(w.pill, LV_STYLE_BG_COLOR, theme::color(theme::TRACK));
    // On a glass of ink a key is paper in a rim (theme::rim): the pill's rim holds its two keys on a row, and the keys
    // that stand alone beside a big number each have their own. Without it a plus and a minus stood loose on the card.
    theme::rim(w.pill, row);
    for (int n = 0; n < 2; ++n)
      if (w.keys[n]) {
        theme::rim(w.keys[n], !row);
        set_color(w.keys[n], LV_STYLE_BG_COLOR, theme::color(row ? theme::STEPPER_KEY : theme::TRACK));
        set_color(w.keys[n], LV_STYLE_BG_COLOR, theme::color(row ? theme::STEPPER_KEY_PRESSED : theme::KEY_PRESSED),
                  LV_STATE_PRESSED);
        if (w.key_icons[n]) set_color(w.key_icons[n], LV_STYLE_TEXT_COLOR, theme::color(theme::INK));
      }
    set_color(w.pill_value, LV_STYLE_TEXT_COLOR,
              theme::color(tile_controls::climate_off(t) ? theme::MUTED : theme::INK));
  }
  // A favourite over its picture (firmware 0.24.0+): light words on the dimmed picture, a white key with a dark glyph;
  // while the picture is on its way, the card's own words and the accent key.
  if (w.drawn == Drawn::FAVORITE) {
    const bool photo = w.picture && !lv_obj_is_hidden(w.picture);
    set_color(w.title, LV_STYLE_TEXT_COLOR, theme::color(photo ? theme::CAMERA_INK : theme::INK));
    set_color(w.value, LV_STYLE_TEXT_COLOR, theme::color(photo ? theme::CAMERA_INK : theme::MUTED));
    if (w.parts[0]) {
      set_color(w.parts[0], LV_STYLE_BG_COLOR, theme::color(photo ? theme::CAMERA_INK : theme::ACCENT));
      set_color(w.parts[0], LV_STYLE_BG_COLOR, theme::color(photo ? theme::CAMERA_NOTE : theme::ACCENT_PRESSED),
                LV_STATE_PRESSED);
      if (auto *icon = lv_obj_get_child(w.parts[0], 0))
        set_color(icon, LV_STYLE_TEXT_COLOR, theme::color(photo ? theme::CAMERA_PAGE : theme::ON_ACCENT));
    }
    return;
  }
  const bool photo = card_art(t) && w.picture && !lv_obj_is_hidden(w.picture);
  volume_on_cover(w, t, photo);
  // An album cover over a card of one row (card_art): light words on the dimmed picture and the icon in a dark circle,
  // as on a taller card; while the picture is on its way, or for a player without one, the card's own colours.
  if (w.drawn != Drawn::TALL && t.cover_tile() && t.row_span() == 1 && !t.full) {
    if (!photo) return;
    const auto ink = theme::color(theme::CAMERA_INK);
    set_color(w.title, LV_STYLE_TEXT_COLOR, ink);
    set_color(w.value, LV_STYLE_TEXT_COLOR, ink);
    set_color(w.circle, LV_STYLE_BG_COLOR, theme::color(theme::CAMERA_TRACK));
    set_color(w.icon, LV_STYLE_TEXT_COLOR, ink);
    return;
  }
  if (w.drawn != Drawn::TALL || (!t.live() && !t.is_map() && (t.row_span() < 2 || t.full))) return;
  const auto ink = theme::color(photo ? theme::CAMERA_INK : theme::INK),
             muted = theme::color(photo ? theme::CAMERA_INK : theme::MUTED);
  set_color(w.title, LV_STYLE_TEXT_COLOR, ink);
  const auto *asks = vacuum_notices::said(t);
  set_color(w.value, LV_STYLE_TEXT_COLOR, asks ? lv_color_hex(vacuum_notices::ink(asks->level)) : muted);
  for (unsigned i = 0; i < 2; ++i)
    if (w.parts[i]) {
      set_color(w.parts[i], LV_STYLE_TEXT_COLOR, i ? muted : ink);
      media_fades(w.parts[i], t);
    }
  if (photo) {
    set_color(w.circle, LV_STYLE_BG_COLOR, theme::color(theme::CAMERA_TRACK));
    set_color(w.icon, LV_STYLE_TEXT_COLOR, ink);
  }
  if (w.panel_mode == "playback") {
    for (unsigned n = 0; n < 3; ++n)
      if (w.keys[n]) {
        lv_obj_set_style_radius(w.keys[n], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_ext_click_area(w.keys[n], 0);
        const bool primary = w.key_commands[n] == tile_controls::MEDIA_PLAY_PAUSE;
        set_color(w.keys[n], LV_STYLE_BG_COLOR,
                  theme::color(photo     ? theme::CAMERA_INK
                               : primary ? theme::ACCENT
                                         : theme::TRACK));
        // Over a cover the other keys are their signs alone; with the volume as wide as they are, glass as its pill.
        const lv_opa_t glass = w.panel_pair == 1 || w.panel_pair >= 4 ? LV_OPA_20 : LV_OPA_TRANSP;
        lv_obj_set_style_bg_opa(w.keys[n], photo && !primary ? glass : LV_OPA_COVER, 0);
        if (w.key_icons[n])
          set_color(w.key_icons[n], LV_STYLE_TEXT_COLOR,
                    theme::color(primary ? (photo ? theme::CAMERA_PAGE : theme::ON_ACCENT)
                                         : (photo ? theme::CAMERA_INK : theme::INK)));
      }
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
