// A tile's tap and hold: what a finger on a tile does, and the one way to a tile's card.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what the card it opens draws (the cards, each in its own part).
// What proves it: web/wasm/test_page_frame.mjs, tests/test_new_screen_swipe.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What a hold on tile `index` opens, without the finger: the one way to a tile's card, for a tap or a hold on the tile
// that opens it (event), an entity's item in the top bar (render_header, firmware 0.56.0+), the screen's
// preview_runtime_card action and the browser preview. The colour card for a light with a colour, the runtime card for
// everything else; tile_controls::tap_route decides, as it does for the hold itself.
inline void hold_card(size_t index) {
  if (!enabled || index >= model.count) return;
  active_index = static_cast<int>(index);
  auto &tile = model.tiles[index];
  if (tile_controls::tap_route(tile, true).route == tile_controls::TapRoute::OVERLAY) {
    tile.begin(esphome::millis(), true);
    colour_open(tile);
    return;
  }
#ifdef SD_MOD_ENERGY_HISTORY
  // A device of the Energy settings opens its energy history (module energy_history), a day at a time.
  if (tile.energy_device) {
    energy_history_view::start(energy_history::DEVICE, tile.entity, tile.name);
    return;
  }
#endif
  show_detail(index);
}

// The same, asked from outside the glass (the action preview_runtime_card, the browser preview): not from a locked
// screen or a page that asks its code, since the card would show what the lock keeps.
inline void show_card(size_t index) {
  if (!lock_view::tile_closed(index)) hold_card(index);
}

// A part of a card that is drawn and not an object of its own, and that a finger can tap: a to-do card's item and its
// key, a calendar card's booking key, an energy card's sensor. Where it lies on the glass, or false for the card
// itself. (A robot's tile shows its parts' press in its own drawing, and a card's keys are objects.)
inline bool drawn_part(Widgets &w, const Tile &t, const lv_point_t &point, lv_area_t &area, int &radius) {
  radius = ui::px(ui::large() ? 12 : 8);
  return w.face && w.face->part_at && w.face->part_at(w, t, point, area, radius);
}

// A press shows on what is pressed (docs/GLASS_KINDS.md): on the part under the finger where there is one, and on the
// card only where the card itself is what a tap would act on. The card's own shade is taken back before anything is
// drawn, and a shade lies over the part until the finger lifts; a glass of ink shows no press.
inline lv_obj_t *part_shade = nullptr;
inline void press_shown(lv_event_t *event) {
  if (part_shade) lv_obj_delete(part_shade);  // forgets itself (below)
  auto &w = *static_cast<Widgets *>(lv_event_get_user_data(event));
  if (lv_event_get_code(event) != LV_EVENT_PRESSED || !enabled || w.index >= model.count ||
      w.tile != lv_event_get_current_target(event))
    return;
  lv_point_t point;
  lv_area_t area, card;
  int radius = 0;
  if (!finger_at(point) || !drawn_part(w, model.tiles[w.index], point, area, radius)) return;
  lv_obj_remove_state(w.tile, LV_STATE_PRESSED);
  const lv_opa_t opa = theme::gone(LV_OPA_10);
  if (!opa) return;
  CardScope look(w);
  lv_obj_get_coords(w.tile, &card);
  area.x1 = std::max(area.x1, card.x1);
  area.y1 = std::max(area.y1, card.y1);
  area.x2 = std::min(area.x2, card.x2);
  area.y2 = std::min(area.y2, card.y2);
  part_shade = kit::room(w.tile);
  lv_obj_set_floating(part_shade, true);
  lv_obj_add_event_cb(part_shade, [](lv_event_t *) { part_shade = nullptr; }, LV_EVENT_DELETE, nullptr);
  lv_area_t room;
  lv_obj_get_content_coords(w.tile, &room);
  kit::place(part_shade, {area.x1 - room.x1, area.y1 - room.y1, lv_area_get_width(&area), lv_area_get_height(&area)});
  lv_obj_set_style_radius(part_shade, radius, 0);
  lv_obj_set_style_bg_color(part_shade, theme::color(theme::INK), 0);
  lv_obj_set_style_bg_opa(part_shade, opa, 0);
}

// The guard every tap on a tile passes (screen_input::touch_guard): one finger is one tap.
inline bool take_tap(const Widgets &w, const Tile &t) {
  return allowed(esphome::millis(), TILE_TOUCH + static_cast<int>(w.index), t.entity);
}

// The energy card: a circle with a sensor behind it opens that sensor's history (firmware 0.47.0+). With the module
// energy_history a circle opens its own part of that, and a tap anywhere else and a hold the house's use, today.
inline void tap_energy(Widgets &w, const Tile &t, bool held) {
  lv_point_t at;
#ifdef SD_MOD_ENERGY_HISTORY
  if (t.tap == "none" || !take_tap(w, t)) return;
  if (!held && finger_at(at) && energy_view::tap(w, t, at)) return;
  energy_history_view::start(energy_history::USAGE);
#else
  if (!held && t.tap != "none" && finger_at(at) && take_tap(w, t)) energy_view::tap(w, t, at);
#endif
}
#ifdef SD_MOD_CALL
// The Call tile: set to one screen a tap calls it, else it opens the list of the house's screens (docs/CALLS.md).
inline void tap_call(const Tile &t) {
  ESP_LOGI("call", "the tile: %s", t.call_to.empty() ? "the list" : t.call_to.c_str());
  if (t.call_to.empty() || (t.call_to == zoom_room::NEXT && !zoom_room::next_any())) call::open_list();
  else call::dial(t.call_to, !t.call_sound_only);
}
#endif
// The screen's own tiles, which need nothing from Home Assistant and answer with the link down too (firmware 0.2.49+).
inline void tap_builtin(Widgets &w, const Tile &t, bool held) {
  const bool silent = t.tap == "none";  // a tile set to do nothing on a tap
  if (t.is_page()) {
    if (!held && !silent && t.page_target() >= 1 && take_tap(w, t)) go_to_page(t.page_target() - 1);
  } else if (t.is_map()) {
    // Full screen, as any map (firmware 0.21.0+); its name comes with its state ("Map").
    if (!held && !silent && camera_supported() && take_tap(w, t))
      camera_open(t.entity, t.name, static_cast<int>(w.index));
  } else if (t.is_energy()) {
    tap_energy(w, t, held);
  } else if (t.is_settings()) {
    if (!silent && (!settings_screen::may_open || settings_screen::may_open()) && take_tap(w, t))
      settings_screen::open();
#ifdef SD_MOD_CLOCK_PAGE
  } else if (t.is_clock()) {
    // The clock's own page. A tile that does nothing on a tap still opens it held.
    if ((held || !silent) && take_tap(w, t)) {
      active_index = static_cast<int>(w.index);
      clock_view::start();
      show_detail(w.index);
    }
#endif
#ifdef SD_MOD_CALL
  } else if (t.is_call()) {
    if (!held && !silent && take_tap(w, t)) tap_call(t);
#endif
#ifdef SD_MOD_ENERGY_HISTORY
  } else if (t.is_energy_today()) {
    // A tap and a hold alike: the tile's card is its view of today, the house's use or its solar.
    if (take_tap(w, t))
      energy_history_view::start(t.entity == "screen.solar_today" ? energy_history::SOLAR : energy_history::USAGE);
#endif
  }
}

// A plugin's tile (docs/PLUGINS.md): a short tap goes to the plugin, through the same guard as every tile's. A key that
// wishes (plugin API 0.31, Tile::tap_repeats) takes every clean tap, as a tile's own keys do.
inline void tap_plugin(Widgets &w, const Tile &t, bool held) {
  if (held || t.tap == "none" || w.drawn != Drawn::PLUGIN) return;
  lv_point_t at{-1, -1};
  if (!finger_at(at)) at = {-1, -1};
  const int guard = TILE_TOUCH + static_cast<int>(w.index);
  const bool taken = plugin_host::tap_repeats(w, at.x, at.y) ? allowed_wish(esphome::millis(), guard, t.entity)
                                                             : allowed(esphome::millis(), guard, t.entity);
  if (taken) plugin_host::tap(w, at.x, at.y);
}

// The guard for an entity's tile. A tap that switches is a wish and takes every clean tap; one that opens or runs
// something keeps the guard. A part of the card under the finger (a to-do item) is a button of its own to it.
inline bool take_entity_tap(Widgets &w, const Tile &t, bool held) {
  const auto route = tile_controls::tap_route(t, held);
  const bool switches = (route.route == tile_controls::TapRoute::ACTION &&
                         (toggle_tap(t, route.service) || tile_controls::meant(t, route.service).valid)) ||
                        (!held && w.face && w.face->tap_wishes && w.face->tap_wishes(w, t));
  int guard = TILE_TOUCH + static_cast<int>(w.index), radius = 0;
  lv_point_t at;
  lv_area_t part;
  if (!held && finger_at(at) && drawn_part(w, t, at, part, radius)) guard = part_touch(part.x1, part.y1);
  return switches ? allowed_wish(esphome::millis(), guard, t.entity) : allowed(esphome::millis(), guard, t.entity);
}

// What a tile opens over the whole glass instead of a card: a camera or an image (firmware 0.2.57+), a map and a person
// (0.21.0+). True when the tap is dealt with, also where the board draws no pictures and there is nothing to open.
inline bool open_picture(const Widgets &w, const Tile &t, bool held) {
  const auto d = t.domain();
  if (d == Domain::CAMERA || d == Domain::IMAGE) {
    if (camera_supported()) camera_open(t.entity, t.name);
    return true;
  }
  if (held) return false;  // a person's tile and map open their card with the history
  const std::string &name = t.name.empty() ? t.entity : t.name;
  if (t.is_map()) {
    // The app draws it as large as the board takes a camera, from this tile's own choices (its index).
    if (camera_supported()) camera_open(t.entity, name, static_cast<int>(w.index));
    return true;
  }
  // Where they are: the full map focused on them with their card, as Home Assistant's own map shows a person picked. On
  // a board without pictures the card opens as before.
  if (d != Domain::PERSON || t.tap != "auto" || !camera_supported()) return false;
  camera_open(t.entity, name, static_cast<int>(w.index), t.entity);
  return true;
}

// What tile_controls::tap_route decided; tests/test_tile_controls.cpp keeps every older tap choice routed as before.
inline void follow_route(size_t index, Tile &t, const tile_controls::Tap &tap) {
  switch (tap.route) {
    case tile_controls::TapRoute::ACTION:
      // On / off shows the new stand at once, as Home Assistant's switch does, and a timer that it runs or stands
      // still.
      if (toggle_tap(t, tap.service)) toggle_wish(t);
      else command(t, tap.service);
      return;
    case tile_controls::TapRoute::CUSTOM: perform(t); return;
    case tile_controls::TapRoute::LOCK: lock_tap(index); return;
    case tile_controls::TapRoute::CARD:
      if (tap.busy) t.begin(esphome::millis(), true);
      hold_card(index);
      return;
    case tile_controls::TapRoute::OVERLAY: hold_card(index); return;
    default: return;
  }
}

// A tile of a Home Assistant entity.
inline void tap_entity(Widgets &w, Tile &t, bool held) {
  if (!fresh()) return;
  // A tap set to a plugin's tap action (docs/PLUGINS.md); a hold still opens the tile's own card. A screen without that
  // plugin does nothing on the tap.
  if (!held && t.tap.rfind("plugin:", 0) == 0) {
    if (take_tap(w, t)) plugin_host::tap_action(w.index);
    return;
  }
  if (!take_entity_tap(w, t, held)) return;
#ifdef SD_MOD_CAMERA_CONTROLS
  // A camera that its privacy mode made unavailable still opens: into its privacy room, the one way to end it here.
  if (t.domain() == Domain::CAMERA && !t.available() && t.tap != "none" && camera_supported() &&
      camera_panel::opens_resting(t.entity)) {
    camera_open(t.entity, t.name);
    return;
  }
#endif
  // Scenes and scripts often have a timestamp or 'off' for a state; what is unavailable never acts.
  if (!t.available() || t.waiting(esphome::millis()) || t.tap == "none") return;
  if (open_picture(w, t, held)) return;
  // A favourite plays (or pauses) what it holds on a tap; held, it opens the player's card (firmware 0.24.0+).
  if (!held && t.favorite() && t.tap == "auto") {
    favorite_tap(w.index);
    return;
  }
  // A part of a tile that draws itself: a calendar's booking key, a to-do list's item, a robot's room
  // (tile_faces_lvgl.h).
  if (!held && w.face && w.face->tap && w.face->tap(w, t)) return;
  follow_route(w.index, t, tile_controls::tap_route(t, held));
}

// A finger that slid off the card is not a tap or a hold on it (the Guition, firmware 0.2.65+). LVGL keeps the press on
// the object it started on (LV_OBJ_FLAG_PRESS_LOCK, which LVGL 9.5 sets on every child) and clicks it on release
// wherever the finger is. The CYD's drift limit already drops such a tap; the Guition has none (TOUCH_MOVE_LIMIT_PX 0,
// so a firm press that drifts still counts) and asks where the finger let go instead. The lock itself stays: without it
// a finger that slides on to a slider would press and drag that slider.
inline bool slid_off(const Widgets &w, const Tile &t, bool held) {
  lv_point_t point;
  if (screen_input::touch_guard.move_limit() > 0 || !finger_at(point) || lv_obj_hit_test(w.tile, &point)) return false;
  ESP_LOGI("touch", "tap on %s ignored: %s outside the tile", t.entity.c_str(), held ? "held" : "let go");
  return true;
}

// Whether a finger that rests on this tile gets something of its own. Every entity's tile opens its card; of the
// screen's own tiles and the plugins' some have nothing there, and a slow finger on those taps them
// (screen_input::SlowPress).
inline bool holds(const Tile &t) {
  if (t.is_plugin() || t.is_page() || t.is_call() || (t.builtin() && t.is_map())) return false;
  if (t.is_button()) return false;  // but for the hold someone chose (own_press)
#ifndef SD_MOD_ENERGY_HISTORY
  if (t.is_energy()) return false;
#endif
  return true;
}

// The press someone chose for this tap or hold (docs/BUTTON.md), or null for the tile's own. What the finger is on goes
// first: a key, a slider and a robot's rooms are objects of their own and never come here, a drawn part (a to-do item,
// a calendar's booking key, an energy card's circle) keeps its tap, and so does a key of a plugin's tile that repeats.
inline const Tile::Press *own_press(Widgets &w, const Tile &t, bool held) {
  if (!t.button) return nullptr;
  const auto &press = held ? t.button->hold : t.button->tap;
  if (!press.any()) return nullptr;
  if (held || t.is_button()) return &press;
  lv_point_t at;
  lv_area_t part;
  int radius = 0;
  if (!finger_at(at)) return &press;
  if (drawn_part(w, t, at, part, radius)) return nullptr;
  if (t.is_plugin() && w.drawn == Drawn::PLUGIN && plugin_host::tap_repeats(w, at.x, at.y)) return nullptr;
  return &press;
}

// A tap or a hold on a tile's card, from LVGL.
inline void event(lv_event_t *event) {
  auto &w = *static_cast<Widgets *>(lv_event_get_user_data(event));
  // Only the card on the glass at this index answers (a kept card never gets a finger; kept_pages.h).
  if (!enabled || w.index >= model.count || w.tile != lv_event_get_current_target(event)) return;
  const auto code = lv_event_get_code(event);
  if (code != LV_EVENT_SHORT_CLICKED && code != LV_EVENT_LONG_PRESSED) return;
  const bool held = code == LV_EVENT_LONG_PRESSED;
  auto &tile = model.tiles[w.index];
  const auto *own = own_press(w, tile, held);
  // A hold set to nothing is no hold: the slow finger taps, as on a tile that has none.
  if (held && (own ? own->local == button_press::NOTHING && !own->event : !holds(tile)))
    return screen_input::slow_press.nothing_held();
  if (slid_off(w, tile, held)) return;
  if (own) button_view::pressed(w.index, held);
  else if (tile.builtin()) tap_builtin(w, tile, held);
  else if (tile.is_plugin()) tap_plugin(w, tile, held);
  else tap_entity(w, tile, held);
}

// The push that wakes a screen in standby only wakes it (dim_wake_overlay), with one exception (firmware 0.2.65+): on a
// page that is one full tile which switches something on or off, the push also switches it, as a light switch on the
// wall does in the dark. It is handed to the tile as its own tap, so it goes the way a tap on a lit screen goes (the
// touch guard, the wait, the new stand at once) and counts once. A push on the tile's slider or keys, the top bar
// or the page bar only wakes, as does a flick. Called by both boards' dim_wake_overlay; true when it tapped the tile.
inline bool wake_tap() {
  // A touch on the screensaver only wakes: what it lay over was not on the glass to be aimed at (firmware 0.29.0+).
  if (std::exchange(saver_woke, false)) return false;
  auto &w = widgets[0];
  if (!enabled || !fresh() || !w.tile || !w.full || w.index >= model.count || lv_obj_is_hidden(w.tile)) return false;
  const auto &t = model.tiles[w.index];
  const auto route = tile_controls::tap_route(t, false);
  // A tap someone chose is aimed at a lit glass: a page or a scene is no light switch in the dark.
  if (t.button && t.button->tap.any()) return false;
  if (t.builtin() || route.route != tile_controls::TapRoute::ACTION || route.service != t.service("toggle"))
    return false;
  lv_point_t point;
  if (!finger_at(point) || lv_indev_search_obj(w.tile, &point) != w.tile) return false;
  kit::tap(w.tile);
  return true;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
