// The open card: its labels, keys and sliders, and the commands they send.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in overlay_card.h, detail_bar.h.
// What proves it: web/wasm/test_runtime.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// `closed`: the slider holds the closed share (every position slider, standing or lying, and a tile's strip), else the
// tilt.
inline void travel_look(lv_obj_t *slider, const Tile &t, bool tilt, bool closed) {
  if (!slider) return;
  // A cover's position on a lit glass has a drawing of its own, which shows the way too (cover_view_lvgl.h).
  if (!tilt) {
    cover_view::bar(slider, t);
    if (t.domain() == Domain::COVER && cover_view::able()) return;
  }
  // A cover's position fills by how far it is closed and counts how far it is open.
  still_glass::counts_down(slider, closed && t.domain() == Domain::COVER);
  const bool on = t.travelling() && t.travel.tilt == tilt;
  auto raw = [&](float v) { return (int) std::lround(std::clamp(closed ? 100.0f - v : v, 0.0f, 100.0f) * 10); };
  const float from = t.travel.real, to = t.travel.to;
  travel_stripe::set(slider, on && std::isfinite(to), std::isfinite(from) ? raw(from) : raw(to < 50 ? 100 : 0),
                     raw(to));
  if (on == lv_obj_has_state(slider, LV_STATE_USER_1)) return;
  if (on) {
    if (!tilt) lv_obj_set_style_bg_opa(slider, LV_OPA_40, LV_PART_INDICATOR | LV_STATE_USER_1);
    lv_obj_set_style_opa(slider, tilt ? LV_OPA_40 : LV_OPA_TRANSP, LV_PART_KNOB | LV_STATE_USER_1);
    lv_obj_set_style_opa(slider, LV_OPA_COVER, LV_PART_KNOB | LV_STATE_USER_1 | LV_STATE_PRESSED);
    lv_obj_add_state(slider, LV_STATE_USER_1);
  } else {
    lv_obj_remove_state(slider, LV_STATE_USER_1);
  }
}

// A key of a tile (a wide tile's row, a thermostat's mode bar): a wish where the key changes a value it can show
// (tile_controls::wanted), the plain action otherwise.
inline void key_press(Tile &t, int command, const std::string &arg = "") {
  const auto a = tile_controls::key_action(t, command, arg);
  if (!a.valid()) return;
  if (t.domain() == Domain::COVER) {
    cover_key(t, command);
    return;
  }
  const auto w = tile_controls::wanted(t, command, arg);
  if (!w.valid) {
    action(a.service, t.entity, a.key, a.value);
    return;
  }
  if (w.field == optimistic::Field::HVAC_MODE) {
    climate_mode_wish(t, w.value);
    return;
  }
  wish(t, w.field, w.value, a.service, a.key, a.value,
       w.field == optimistic::Field::PLAYING ? media_entity(t) : std::string());
}

inline bool wish_unanswered(const std::string &target) {
  bool any = false;
  for (auto &w : wishes.wishes) {
    if (w.target != target) continue;
    const auto outcome = optimistic::unanswered(w);
    if (outcome == optimistic::Outcome::DONE) continue;
    any = true;
    wish_revert(w, true, true, outcome == optimistic::Outcome::REVERT);
  }
  return any;
}

inline const lv_font_t *detail_font = nullptr;
inline std::string detail_state(const Tile &t) {
  if (t.domain() == Domain::VACUUM && vacuum_live::starting(t.entity, t.state)) return tr(txt::vacuum_starting);
  if (tile_controls::text_value(t)) return tile_controls::text_shown(t);
  if (t.domain() == Domain::PERSON)
    return t.state == "home" ? tr(txt::ha_person_home) : t.state == "not_home" ? tr(txt::ha_person_not_home) : t.state;
  if (t.domain() == Domain::SUN)
    return tr(t.state == "above_horizon" ? txt::ha_sun_above_horizon : txt::ha_sun_below_horizon);
  if (t.domain() == Domain::TIMER) return timer_text(t);
  if (t.domain() == Domain::SCRIPT || t.domain() == Domain::SCENE || t.domain() == Domain::BUTTON ||
      t.domain() == Domain::INPUT_BUTTON)
    return t.state == "on" ? tr(txt::script_running) : last_run_text(t.last_run);
  if (t.domain() == Domain::BINARY_SENSOR && (t.state == "on" || t.state == "off"))
    return tile_controls::binary_state_text(t.device_class, t.state == "on");
  if (t.state == "on") return tr(txt::ha_on);
  if (t.state == "off") return tr(txt::ha_off);
  if (t.state == "docked") return tr(txt::ha_vacuum_docked);
  if (t.state == "cleaning") return tr(txt::ha_vacuum_cleaning);
  if (t.state == "paused") return tr(txt::ha_vacuum_paused);
  if (t.state == "returning") return tr(txt::ha_vacuum_returning);
  if (t.state == "idle") return tr(txt::ha_vacuum_idle);
  if (t.state == "error") return tr(txt::vacuum_check_robot);
  if (!t.available()) return tr(txt::ha_unavailable);
  // A weather's condition is Home Assistant's key ("clear-night"), never a word: the screen says it in its own
  // language, as the weather cards and the editor do.
  if (t.domain() == Domain::WEATHER) {
    const std::string word = weather_text(t.state);
    if (word != t.state) return word;
  }
  // Home Assistant's word where the screen has none of its own (firmware 0.2.58+).
  if (!t.extra().state_word.empty()) return t.extra().state_word;
  return t.unit.empty() ? t.state : screen_text::localize(t.state);
}

inline void alarm_close_pad();
inline void alarm_claim(bool by_itself = false);
inline void lock_card_closed();
inline void colour_close();
#ifdef SD_MOD_VACUUM_CARD
// The vacuum card of the module (module_vacuum_card.cpp, a compilation unit of its own).
}  // namespace runtime_tiles
#include "module_vacuum_card.h"
namespace runtime_tiles {
#endif
#ifdef SD_MOD_ENERGY_HISTORY
// The energy history's full screen (module_energy_history.cpp, a compilation unit of its own).
}  // namespace runtime_tiles
#include "module_energy_history.h"
namespace runtime_tiles {
#endif
inline void hide_detail();
inline int slider_value(const Tile &t) {
  auto d = t.domain();
  float value = 0;
  if (d == Domain::LIGHT) value = std::isfinite(t.brightness) ? t.brightness / 255 : 0;
  if (d == Domain::FAN) value = std::isfinite(t.percentage) ? t.percentage / 100 : 0;
  // A blind's bar is the blind itself: the closed part is filled, so a closed cover is a full bar, as on its card and
  // in Home Assistant's own cover dialog (firmware 0.2.66+; before, the bar filled with the open part, the other way
  // round).
  if (d == Domain::COVER) value = std::isfinite(t.position) ? (100 - t.position) / 100 : 1;
  if (d == Domain::MEDIA_PLAYER) value = std::isfinite(t.volume) ? t.volume : 0;
  if (d == Domain::NUMBER || d == Domain::INPUT_NUMBER) {
    char *end;
    float state = strtof(t.state.c_str(), &end);
    if (end != t.state.c_str() && t.maximum > t.minimum) value = (state - t.minimum) / (t.maximum - t.minimum);
  }
  // A humidifier's slider is the humidity it is set to, over its own range (Home Assistant's target-humidity slider).
  if (d == Domain::HUMIDIFIER && std::isfinite(t.target) && t.maximum > t.minimum)
    value = (t.target - t.minimum) / (t.maximum - t.minimum);
  return std::clamp((int) std::lround(value * 1000), 0, 1000);
}

inline bool slider_changed = false;
inline int slider_held = 0;
inline void commit_slider(unsigned i, int raw, bool tilt = false) {
  if (i >= model.count || !fresh()) return;
  auto &t = model.tiles[i];
  if (!t.available()) return;
  // A slider says where to, never a step from where Home Assistant was: a second value while the first is on its way
  // goes out too and the last one holds, as Home Assistant's own slider. Dropped until the first was confirmed, the
  // fast taps on a level's keys were lost (a reTerminal Sticky, 2026-12-03). A cover keeps its travel's own rules.
  if (t.domain() == Domain::COVER && t.waiting(esphome::millis())) return;
  float value = std::clamp(raw, 0, 1000) / 1000.0f;
  auto d = t.domain();
  if (d == Domain::COVER) {
    if (tilt && !tile_controls::cover_tilt_selected(t)) return;
    const auto call = tile_controls::cover_position_action(t, raw, tilt);
    const float percent = std::lround(std::clamp(raw, 0, 1000) / 10.0f);
    cover_go(t, call, tilt ? percent : 100 - percent, 0, tilt);
    return;
  }
  if (tilt) return;
  // A light's slider stops at 1 %, as in Home Assistant; tapping the card turns it off.
  // The slider stays where the finger left it while the light fades towards it (Tile::hold_slider).
  // On an off light or fan the slider turns it on: that goes out as a wish (docs/OPTIMISTIC.md), so the tile lights up
  // at once and goes dark again when Home Assistant does not follow.
  auto slide = [&](const char *service, const char *key, int sent) {
    if (t.state == "off") wish(t, optimistic::Field::ON_OFF, "on", service, key, std::to_string(sent));
    else action(service, t.entity, key, std::to_string(sent));
    t.hold_slider(esphome::millis(), sent);
  };
  if (d == Domain::LIGHT) slide("light.turn_on", "brightness", std::max(3, (int) std::lround(value * 255)));
  if (d == Domain::FAN) slide("fan.set_percentage", "percentage", (int) std::lround(value * 100));
  if (d == Domain::MEDIA_PLAYER) {
    action("media_player.volume_set", media_entity(t), "volume_level", std::to_string(value));
    t.hold_slider(esphome::millis(), value);
  }
  if (d == Domain::NUMBER || d == Domain::INPUT_NUMBER) {
    if (!std::isfinite(t.minimum) || !std::isfinite(t.maximum) || t.maximum <= t.minimum || t.step <= 0) return;
    value = std::clamp(t.minimum + std::round(value * (t.maximum - t.minimum) / t.step) * t.step, t.minimum, t.maximum);
    action(t.service("set_value"), t.entity, "value", std::to_string(value));
  }
  if (d == Domain::HUMIDIFIER && t.maximum > t.minimum) {
    const float step = std::max(1.0f, tile_controls::edit_step(t));
    const int sent = (int) std::lround(
        std::clamp(t.minimum + std::round(value * (t.maximum - t.minimum) / step) * step, t.minimum, t.maximum));
    action("humidifier.set_humidity", t.entity, "humidity", std::to_string(sent));
  }
}

// Where the finger landed on a slider, the value it had, and whether it landed beside the strip (in the tile's lower
// half that the strip claims, slider_zone) and moved: a press beside the strip that never moves is a tap on the tile.
struct SliderPress {
  lv_point_t at{0, 0};
  int value = 0;  // the slider's, as the finger came down
  bool beside = false, moved = false, held = false;
  // A finger beside the strip that has not moved: a tap or a hold of the card under it.
  bool taps() const { return this->beside && !this->moved; }
};

inline SliderPress slider_press;
// The card a strip belongs to, for a press beside the strip that turns out to be the card's tap or hold.
inline lv_obj_t *strip_card(lv_obj_t *slider) {
  for (auto &w : widgets)
    if (w.slider == slider) return w.tile;
  return nullptr;
}

// An off light or fan shows only the track (slider_bar), so a finger dragging it would move nothing it can see: while
// it drags, the fill and the handle follow it as a ghost in the tile's colour, and letting go paints the card as it is
// then, solid when the light went on (the wish in commit_slider) or bare again when nothing went out.
inline lv_obj_t *ghost_slider = nullptr;
inline void ghost_show(lv_obj_t *slider) {
  if (ghost_slider == slider || lv_obj_get_style_bg_opa(slider, LV_PART_INDICATOR) != LV_OPA_TRANSP) return;
  for (auto &w : widgets)
    if ((w.slider == slider || w.control_slider == slider) && w.index < model.count) {
      CardScope scope(w);  // a finger on the slider, outside render_slot
      set_color(slider, LV_STYLE_BG_COLOR, lv_color_hex(theme::state(tile_controls::accent(model.tiles[w.index]))),
                LV_PART_INDICATOR);
      set_number(slider, LV_STYLE_BG_OPA, LV_OPA_30, LV_PART_INDICATOR);
      set_number(slider, LV_STYLE_BG_OPA, LV_OPA_60, LV_PART_KNOB);
      ghost_slider = slider;
      return;
    }
}

inline void ghost_end(lv_obj_t *slider) {
  if (ghost_slider != slider) return;
  ghost_slider = nullptr;
  for (auto &w : widgets)
    if (w.slider == slider || w.control_slider == slider) {
      w.paint_again();
      refresh_tile(w.index, redraw_log::TileWhy::finger);
      return;
    }
}

// ---- A finger on a slider, from its landing to its release ----
// Pixels a finger moves before it drags instead of taps.
inline constexpr int SLIDER_SLOP = 10;

inline bool finger_on_glass(lv_point_t &at) {
  auto *indev = lv_indev_active();
  if (indev) lv_indev_get_point(indev, &at);
  return indev != nullptr;
}

// A cover's bar counts along the way the cover closes, not from the left: told before anything reads its value.
inline void slider_cover_bar(lv_obj_t *slider, lv_event_code_t code) {
  if (!cover_view::of(slider)) return;
  using cover_view::Touch;
  Touch touch = Touch::HOLDS;
  if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_PRESSED || slider_press.taps()) touch = Touch::LEAVES;
  else if (code == LV_EVENT_RELEASED) touch = Touch::DROPS;
  cover_view::bar_finger(slider, touch);
}

// The card under a tile's strip lights up as under a tap, and goes back.
inline void strip_card_lit(lv_obj_t *slider, bool lit) {
  auto *card = strip_card(slider);
  if (!card) return;
  if (lit) lv_obj_add_state(card, LV_STATE_PRESSED);
  else lv_obj_remove_state(card, LV_STATE_PRESSED);
}

inline void slider_landed(lv_obj_t *slider) {
  captured_slider = slider;
  slider_changed = false;
  slider_press = {.value = static_cast<int>(lv_slider_get_value(slider))};
  if (finger_on_glass(slider_press.at)) {
    lv_area_t a;
    lv_obj_get_coords(slider, &a);
    const auto &at = slider_press.at;
    slider_press.beside = at.x < a.x1 || at.x > a.x2 || at.y < a.y1 || at.y > a.y2;
  }
  // Beside the strip the card lights up as under a tap, until the finger starts dragging.
  if (slider_press.beside) strip_card_lit(slider, true);
}

inline void slider_dragged(lv_obj_t *slider) {
  lv_point_t p;
  if (slider_press.moved || !finger_on_glass(p)) return;
  if (std::abs(p.x - slider_press.at.x) < SLIDER_SLOP && std::abs(p.y - slider_press.at.y) < SLIDER_SLOP) return;
  slider_press.moved = true;
  strip_card_lit(slider, false);
}

// A finger resting beside the strip holds the card, as it would without the strip's claim on the card.
inline void slider_rested(lv_obj_t *slider) {
  auto *card = slider_press.taps() && !slider_press.held ? strip_card(slider) : nullptr;
  if (!card) return;
  slider_press.held = true;
  lv_obj_send_event(card, LV_EVENT_LONG_PRESSED, nullptr);
}

// On release LVGL sets the value once more from the last touch point: log it when that throws a dragged slider to one
// of its ends, so a stray touch sample shows up (screen_input::release_jump).
inline void slider_jump_watch(lv_obj_t *slider) {
  auto *indev = lv_indev_active();
  const int raw = lv_slider_get_value(slider);
  if (!indev || lv_indev_get_state(indev) != LV_INDEV_STATE_RELEASED) {
    slider_held = raw;
    return;
  }
  if (!slider_changed ||
      !screen_input::release_jump(slider_held, raw, lv_slider_get_min_value(slider), lv_slider_get_max_value(slider)))
    return;
  lv_point_t point;
  lv_indev_get_point(indev, &point);
  ESP_LOGW("slider", "Tile slider jumped on release: %d -> %d (touch x=%d y=%d)", slider_held, raw, (int) point.x,
           (int) point.y);
}

inline void slider_moved(lv_obj_t *slider) {
  const bool ours = captured_slider == slider;
  if (ours) slider_jump_watch(slider);
  // The range reaches below zero only to draw the round end at 0 (kit.cpp, BarGrip).
  if (lv_slider_get_value(slider) < 0) lv_slider_set_value(slider, 0, LV_ANIM_OFF);
  if (!ours) return;
  slider_changed = true;
  if (!slider_press.taps()) ghost_show(slider);
}

// The tile a slider sets, and whether it is the second of a cover's two (its slats). A slider among a card's own parts
// (the media tile's volume) belongs to the tile its slot shows now, any other to `made_for`.
struct SliderOf {
  unsigned index;
  bool tilt = false;
};

inline SliderOf slider_tile(lv_obj_t *slider, unsigned made_for) {
  for (auto &w : widgets)
    if (w.slider == slider || w.control_slider == slider || (w.extra && lv_obj_get_parent(slider) == w.extra))
      return {static_cast<unsigned>(w.index), w.drawn == Drawn::COVER_TILT && w.parts[3] == slider};
  return {made_for};
}

// A finger that landed beside a tile's strip and let go without moving tapped the tile (or held it, sent already): the
// value LVGL set from that point on release goes back, and the tile's own rules decide what the tap does.
inline bool slider_was_tap(lv_obj_t *slider, unsigned index) {
  auto *card = slider_press.taps() ? strip_card(slider) : nullptr;
  if (!card) return false;
  lv_slider_set_value(slider, slider_press.value, LV_ANIM_OFF);
  ESP_LOGI("slider", "%s beside the strip of %s: the tile's", slider_press.held ? "Hold" : "Tap",
           model.tiles[index].entity.c_str());
  if (!slider_press.held) lv_obj_send_event(card, LV_EVENT_SHORT_CLICKED, nullptr);
  return true;
}

// A finger let go within the edge band of the glass meant the slider's end (screen_input::edge_snap).
inline bool slider_snapped(lv_obj_t *slider) {
  lv_point_t p;
  if (!finger_on_glass(p) || lv_obj_get_width(slider) < lv_obj_get_height(slider)) return false;
  lv_area_t a;
  lv_obj_get_coords(slider, &a);
  const int screen = lv_display_get_horizontal_resolution(lv_obj_get_display(slider));
  const int snap = screen_input::edge_snap(p.x, a.x1, a.x2, screen, screen_input::edge_snap_band);
  if (!snap) return false;
  const int end = snap > 0 ? (int) lv_slider_get_max_value(slider) : std::max(0, (int) lv_slider_get_min_value(slider));
  ESP_LOGI("slider", "Let go %d px from the %s edge: slider %d -> %d", snap > 0 ? screen - 1 - (int) p.x : (int) p.x,
           snap > 0 ? "right" : "left", (int) lv_slider_get_value(slider), end);
  lv_slider_set_value(slider, end, LV_ANIM_OFF);
  return true;
}

// The control slider of a tile two high whose panel is gone meanwhile sets nothing.
inline bool slider_panel_gone(lv_obj_t *slider, unsigned index) {
  if (index >= model.count) return false;
  const Tile &t = model.tiles[index];
  if (t.row_span() <= 1 || t.full || tile_controls::panel_available(t)) return false;
  return std::any_of(widgets.begin(), widgets.end(), [&](const auto &w) { return w.control_slider == slider; });
}

inline void slider_let_go(lv_obj_t *slider, unsigned made_for) {
  const SliderOf of = slider_tile(slider, made_for);
  const bool changed = slider_changed;
  captured_slider = nullptr;
  slider_changed = false;
  if (slider_was_tap(slider, of.index)) return;
  const bool snapped = slider_snapped(slider);
  if (slider_panel_gone(slider, of.index)) return;
  if ((changed || snapped) && screen_input::touch_guard.accept_slider(esphome::millis(), 200 + of.index))
    commit_slider(of.index, lv_slider_get_value(slider), of.tilt);
  // A cover's handle waits where it was let go until its tile says what came of it, also when nothing went out.
  if (cover_view::of(slider)) refresh_tile(of.index, redraw_log::TileWhy::finger);
}

inline void slider_event(lv_event_t *e) {
  auto *slider = lv_event_get_target_obj(e);
  const auto code = lv_event_get_code(e);
  const bool ours = captured_slider == slider;
  switch (code) {
    case LV_EVENT_PRESSED:
      slider_cover_bar(slider, code);
      slider_landed(slider);
      break;
    case LV_EVENT_PRESSING:
      slider_cover_bar(slider, code);
      if (ours) slider_dragged(slider);
      break;
    case LV_EVENT_LONG_PRESSED:
      if (ours) slider_rested(slider);
      break;
    case LV_EVENT_VALUE_CHANGED:
      slider_cover_bar(slider, code);
      slider_moved(slider);
      break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
      slider_cover_bar(slider, code);
      if (slider_press.beside) strip_card_lit(slider, false);
      if (!ours) break;
      if (code == LV_EVENT_RELEASED) {
        slider_let_go(slider, (uintptr_t) lv_event_get_user_data(e));
      } else {
        captured_slider = nullptr;
        slider_changed = false;
      }
      ghost_end(slider);  // after all of it, the send included, whichever way the release goes
      break;
    default: break;
  }
}

inline void show_detail(unsigned index);
// The open card built again, once the event is over that asked for it: that belongs to a key the new card deletes.
inline void show_card_again() {
  lv_async_call(
      [](void *) {
        if (detail_shown()) show_detail(detail_index);
      },
      nullptr);
}

// The card after a change: one that paints itself follows at once and in place (docs/CARD_PARTS.md), another is built
// again.
inline void redraw_detail() {
  if (detail_shown() && detail_index < model.count && card_repaint(model.tiles[detail_index])) return;
  show_card_again();
}

inline void card_back();
// The width a line of text is drawn at, for a layout that has to know before it places it.
inline int text_width(const std::string &text, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
