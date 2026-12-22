// Four times a second: what moves on by itself, and what is drawn again when the look or the rest of the page changes.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_kept_pages.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline uint32_t last_live_second = 0;
inline int last_clock_minute = -2;
inline bool was_fresh = false;
inline void saver_wish_tick(uint32_t now);
inline void saver_motion_tick(uint32_t now);

// Only the cards that change are drawn again: a clock or a finished command redraws its own card.
inline bool tick_redraws = false;
inline void tick_card(size_t index) {
  mark_tile(index, redraw_log::TileWhy::tick);
  tick_redraws = true;
}

// ---- The glass as a whole ----
// Asked to hang the other way (hang): the answer went out, the preferences are written, the screen starts again.
inline void tick_turn(uint32_t now) {
#ifndef ESP_SCREEN_HOST
  if (!turn_restart_at || now - turn_restart_at <= 500) return;
  turn_restart_at = 0;
  esphome::App.safe_reboot();
#endif
}

// The network lost or found again changes the whole glass: the Wi-Fi message over everything, or the pages back.
inline bool wifi_shown = false;
inline void tick_wifi() {
  const bool shown = wifi_status::problem().shown;
  if (shown == wifi_shown) return;
  wifi_shown = shown;
  if (shown) ESP_LOGW("wifi_status", "No Wi-Fi: the glass says how to fix it");
  else ESP_LOGI("wifi_status", "Wi-Fi back: the pages again");
  if (!room_label) return refresh_all(redraw_log::Why::wifi);
  mark_all(redraw_log::Why::wifi);
  render(room_label);
}

// A failed update says so for five seconds, then the pages come back (ota_status.h).
inline void tick_failed_update(uint32_t now) {
  static uint32_t failed_at = 0;
  if (ota_status::now.phase != ota_status::Phase::failed) return;
  if (!failed_at) {
    failed_at = now | 1;
  } else if (now - failed_at > 5000) {
    failed_at = 0;
    ota_status::now = {};
    ota_forget();
    refresh_all(redraw_log::Why::update_status_gone);
  }
}

// The starting screen follows every step as it happens (firmware 0.38.0): drawn again whenever what it says changes,
// the seconds of a step that takes long included.
inline void tick_start(uint32_t now) {
  if (!room_label || model.configured || !model.refusal.empty() || protocol_problem != ProtocolProblem::none ||
      wifi_shown)
    return;
  static std::string said;
  const auto view = boot_view(now);
  std::string words = view.title + '\x1f' + view.facts + '\x1f' + view.hint;
  for (const auto &step : view.steps) words += '\x1f' + step;
  if (words == said && boot_panel) return;
  said = std::move(words);
  boot_status(lv_obj_get_parent(room_label), view.title.c_str(), view.steps.empty(), false, view.facts, view.hint,
              std::string(), view.steps);
}

// ---- What is open, and the top bar ----
inline void tick_open_card(uint32_t now) {
  if (!detail_shown() || !detail_tile()) return;
  auto &t = *detail_tile();
  const bool waiting = t.loading(now);
  // The card's keys wait with it; only a change touches them, and then the parts that fade for a reason of their own
  // paint that again (docs/CARD_PARTS.md).
  const bool blocked = waiting || !fresh() || !t.available();
  if (blocked != card_blocked) {
    card_blocked = blocked;
    card_keys_wait(blocked);
    card_repaint(t);
  }
  if (opened.status) {
    label(opened.status, waiting ? std::string(tr(t.confirmed ? txt::tile_confirmed : txt::tile_command_sent))
                                 : screen_text::with_unit(card_status(t, opened.status_brief), t.unit));
  }
  if (const auto &kind = card_kind(t); kind.tick) kind.tick(t);
}

// "This screen" on the settings page tells its network and links again every two seconds while it is open.
inline void tick_about_page(uint32_t now) {
  static uint32_t told = 0;
  if (!settings_screen::root || settings_screen::current_page != 4) return;
  if (now - told <= (screen_motion::still() ? 30000u : 2000u)) return;
  told = now;
  settings_screen::refresh();
}

// The Wi-Fi item follows the signal (firmware 0.38.0) and the battery item its level and charging (firmware 0.41.0):
// looked at every five seconds, drawn when what one of them says changes.
inline void tick_top_bar(uint32_t now) {
  static uint32_t looked = 0;
  static std::string said;
  const auto *bar = shown_bar();
  if (!bar || now - looked <= 5000) return;
  looked = now;
  const auto device = header_device();
  std::string words;
  for (size_t i = 0; i < bar->count; ++i) {
    const auto kind = bar->items[i].kind;
    if (kind != header_bar::Kind::wifi && kind != header_bar::Kind::battery && kind != header_bar::Kind::plugin)
      continue;
    const auto item = header_bar::device_item(bar->items[i], device);
    words += std::to_string(item.shown) + ':' + std::to_string(item.icon) + ':' + item.text + ':' +
             std::to_string(item.has_color ? item.color : 0) + '\x1f';
  }
  if (words == said) return;
  said = std::move(words);
  refresh_header_only();
}

// ---- What the tiles wait for ----
// Home Assistant dropping or returning and the feed timing out change every card at once.
inline void tick_feed() {
  const bool now_fresh = fresh();
  if (now_fresh == was_fresh) return;
  was_fresh = now_fresh;
  ESP_LOGI("render", "the feed is %s (Home Assistant %s, the app's feed %s, protocol %s, transfer %s/%s, model %s)",
           now_fresh ? "fresh again" : "no longer fresh", ha_connected() ? "connected" : "away",
           feed_alive() ? "alive" : "silent", protocol_problem == ProtocolProblem::none ? "ok" : "problem",
           transfer.active ? "active" : "inactive", transfer.begun ? "begun" : "not begun",
           model.ready() ? "ready" : "not ready");
  mark_all(now_fresh ? redraw_log::Why::feed_fresh_again : redraw_log::Why::feed_no_longer_fresh);
  tick_redraws = true;
}

inline void tick_waits(uint32_t now) {
  for (size_t i = 0; i < model.tiles.size(); ++i) {
    auto &t = model.tiles[i];
    if (t.refused_at && now - t.refused_at >= 4000) {
      t.refused_at = 0;
      tick_card(i);
    }
    // A held slider whose light never got there shows what Home Assistant last reported again.
    if (std::isfinite(t.slider_sent) && !t.slider_holding(now)) {
      t.release_slider();
      tick_card(i);
    }
    // A cover that gave no sign of getting where it was sent shows where Home Assistant last said it is.
    if (t.travelling() && !cover_travel::holding(t.travel, now)) {
      t.release_travel();
      tick_card(i);
      card_follows(t.entity);
    }
    if (t.pending && !t.waiting(now)) {
      end_wait(i);
      tick_card(i);
    }
  }
}

// A -/+ edit goes out as one call once the finger rests; a value Home Assistant never reports is dropped after a while.
inline void tick_edits(uint32_t now) {
  for (size_t i = 0; i < model.count; ++i) {
    auto &t = model.tiles[i];
    if (!std::isfinite(t.edit_value) && !std::isfinite(t.edit_high)) continue;
    if (t.edit_sent) {
      if (now - t.edit_since <= 10000) continue;
      t.edit_value = t.edit_high = NAN;
      tick_card(i);
      continue;
    }
    if (now - t.edit_since < 700 || t.waiting(now)) continue;
    const auto a = tile_controls::edit_action(t, t.edit_value);
    if (!a.valid()) {
      t.edit_value = t.edit_high = NAN;
      continue;
    }
    // The number already shows the value: nothing greys or waits while Home Assistant takes it (docs/OPTIMISTIC.md).
    t.edit_sent = true;
    t.edit_since = now;
    action(a.service, t.entity, a.key, a.value, true, a.key2, a.value2, false);
  }
}

// ---- Once a second ----
// Running timers advance once per second without any traffic of Home Assistant; clocks show hours and minutes, so they
// are drawn again only when the minute (or the time's validity) changes.
struct Beat {
  bool still;   // a still glass (docs/PAPER.md)
  bool second;  // what runs each second here runs each minute there
  bool new_minute;
  bool whole_minute;
  esphome::ESPTime time;
  // Whether a time that counts down is drawn again: each second here, and there when its step changes (still_glass.h),
  // so a print keeps up with it.
  bool counts(Widgets &w, uint32_t left) const {
    if (!still) return true;
    const uint32_t step = still_glass::counted(left);
    if (step == w.counted) return false;
    w.counted = step;
    return true;
  }
};

// The media card's bar runs on while the track plays (firmware 0.2.64+). A wait of its face that ran out paints the
// card again (media_face_follow): a cover that waited for its colour long enough is asked for without it, and an old
// cover whose next one did not come goes.
inline void tick_media_card(const Beat &beat) {
  if (!detail_shown() || detail_index >= model.count || model.tiles[detail_index].domain() != Domain::MEDIA_PLAYER)
    return;
  if (media_face.recheck && static_cast<int32_t>(esphome::millis() - media_face.recheck) >= 0) {
    media_face.recheck = 0;
    refresh_detail(detail_index);
  }
  if (media_widgets.fill && !media_seeking && beat.second) media_bar_now(model.tiles[detail_index]);
}

// Whether the tile says something else now than a second ago, by what it is.
inline bool tile_moved_on(Widgets &w, const Tile &t, const Beat &beat) {
  switch (t.domain()) {
    case Domain::TIMER:
      return t.state == "active" && beat.counts(w, timer_left(t.extra().timer_end, now_epoch(), t.extra().duration));
    case Domain::SUN: return beat.whole_minute;
    case Domain::CALENDAR: return beat.new_minute;
    case Domain::ALARM_CONTROL_PANEL: {  // a delay counts down
      const uint32_t left = alarm_left(t);
      return left && beat.counts(w, left);
    }
    default: break;
  }
  if (t.is_clock() || t.is_bedside()) return beat.new_minute;
  // A favourite whose start never came stops saying it starts (firmware 0.24.0+).
  return t.favorite() && w.index < TILES_MAX && favorite_started_at[w.index] && !favorite_starting(w.index, t);
}

inline bool shown_part(const lv_obj_t *part) { return part && !lv_obj_has_flag(part, LV_OBJ_FLAG_HIDDEN); }
// A media tile over the whole page: its bar runs on while the track plays (firmware 0.2.64+).
inline void tick_media_tile(Widgets &w, const Tile &t, const Beat &beat) {
  if (w.drawn != Drawn::MEDIA && w.drawn != Drawn::MEDIA_LARGE) return;
  if (beat.second && shown_part(w.extra) && shown_part(w.parts[media_part::FILL]) && media_card::has_track(t.state))
    media_progress(t, w.parts[media_part::FILL], w.parts[media_part::ELAPSED], w.media_bar_w);
  // A cover kept while the next one was on its way, whose wait ran out: the card draws itself again without it. A
  // stream that just became one (media_live) draws it again with "Live".
  const bool waited = w.cover_hold && static_cast<int32_t>(esphome::millis() - w.cover_hold) >= 0;
  if (w.drawn == Drawn::MEDIA && (waited || media_live(t) != w.media_live))
    refresh_tile(w.index, redraw_log::TileWhy::picture);
}

// The second hand moves on its own: only its line is redrawn, and it hides during standby. Only while the slot's parts
// are a dial: right after a page switch the slot already names the clock while its parts still belong to the card drawn
// before (a forecast's hour labels take that part too), until the fill draws the dial. So the part must be the hand's
// own line. A single dial is drawn as CALM, a wide or full one as ANALOG: both have a hand (0.2.65).
inline void tick_second_hand(Widgets &w, const Tile &t, const Beat &beat) {
  if (beat.still || !t.is_clock() || !w.points) return;
  const auto *hand = w.parts[clock_part::SECOND_HAND];
  if (!hand || !lv_obj_check_type(hand, &lv_line_class)) return;
  const bool wide = (w.drawn == Drawn::ANALOG || w.drawn == Drawn::ANALOG_DATE) && t.display == "analog";
  if (wide || (w.drawn == Drawn::CALM && t.display == "dial")) second_hand(w, beat.time);
}

inline void tick_second(uint32_t second) {
  if (second == last_live_second) return;
  last_live_second = second;
  const bool still = screen_motion::still();
  const auto time = now_time ? now_time() : esphome::ESPTime{};
  const int minute = time.is_valid() ? time.day_of_year * 1440 + time.hour * 60 + time.minute : -1;
  const Beat beat{.still = still,
                  .second = !still || second % 60 == 0,
                  .new_minute = minute != last_clock_minute,
                  .whole_minute = second % 60 == 0,
                  .time = time};
  last_clock_minute = minute;
  // Every plugin card on the glass counts on its own clock (docs/PLUGINS.md).
  if (beat.second) plugin_host::tick_cards(now_epoch());
  tick_media_card(beat);
  if (beat.new_minute) calendar_view::minute();
#ifdef SD_MOD_CLOCK_PAGE
  // The clock's page: its seconds move on in place, and a new minute builds it again.
  if (beat.second) clock_view::second(beat.new_minute);
#endif
#ifdef SD_MOD_CLOCK_FACES
  // The seconds of the clock tiles on the glass (the tile's option): one step on, only what they cover drawn again.
  if (!still && awake()) clock_faces::tick_tiles(time);
#endif
  for (size_t slot = 0; slot < grid.slots(); ++slot) {
    auto &w = widgets[slot];
    if (!shown_part(w.tile) || w.index >= model.count) continue;
    const auto &t = model.tiles[w.index];
    if (tile_moved_on(w, t, beat)) tick_card(w.index);
    // An alarm's heartbeat stops while the screen sleeps and starts when it wakes.
    if (t.domain() == Domain::ALARM_CONTROL_PANEL || t.domain() == Domain::LOCK) alarm_tile_look(slot, &t);
    tick_media_tile(w, t, beat);
    tick_second_hand(w, t, beat);
  }
}

inline void tick() {
  const uint32_t now = esphome::millis();
  saver_wish_tick(now);    // a finger's wish on the screensaver's player goes out, or comes back without a word
  saver_motion_tick(now);  // a photo of the screensaver that moves takes its next pixel
  tick_turn(now);
  tick_wifi();
  tick_open_card(now);
  if (!enabled) return;
  tick_failed_update(now);
  tick_start(now);
  tick_about_page(now);
  tick_top_bar(now);
  media_library::tick(now);
  tick_redraws = false;
  tick_feed();
#ifdef USE_API_HOMEASSISTANT_ACTION_RESPONSES
  expire_calls(now);
#endif
  alarm_tick();
  lock_tick();
  // Asked again: what ran before this may have taken a while, and a wait that started meanwhile lies after `now`.
  tick_waits(esphome::millis());
  tick_edits(esphome::millis());
  tick_second(esphome::millis() / 1000);
  if (tick_redraws && refresh) refresh();
}

// A change of look (Dark mode). The paints follow by themselves (theme::set_dark); what the tiles, the top bar and an
// open card painted in code is drawn again here, in the same pass, so no frame shows half of each look.
inline void restyle() {
  // On a glass of ink the whole look changed: one whole print, which leaves no trace of the other look.
  glass_moment::whole(esphome::millis());
  each_card([](Widgets &w) {
    w.paint_again();
    w.panel_dirty = true;
  });
  if (nav_number && applied_bar && applied_page >= 0)
    page_bar::dots(nav_number, model.page_data.ordinal(applied_page), model.page_data.count());
  header_renderer.restyle();
#ifdef SD_MOD_SECTIONS
  ::sections::restyle();
#endif
  if (room_label) {
    mark_all(redraw_log::Why::look_changed);
    render(room_label);
  }
  if (detail_shown() && detail_tile()) show_detail(detail_index);
  media_library::restyle();
}

// The page at rest, or awake again (screen_standby.h, Glass::calm; docs/PAPER.md, "Standby is rest"). Every card and
// the page bar are drawn again in the other look, as one change of the whole page.
inline void calm(bool on) {
  if (calm_look == on) return;
  calm_look = on;
  ESP_LOGI("tiles", "The page %s", on ? "at rest: calm, no page bar" : "awake again");
  each_card([](Widgets &w) {
    w.paint_again();
    w.panel_dirty = true;
  });
  if (room_label) {
    if (applied_page >= 0 && navigation_ready()) place_page(applied_page, true);
    mark_all(redraw_log::Why::look_changed);
    render(room_label);
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
