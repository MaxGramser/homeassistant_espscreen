// The lock: its dialog and the tile that locks with one tap.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in lock_panel.h.
// What proves it: tests/test_lock_panel.cpp, tests/test_lock_panel.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Lock (firmware 0.5.0+): Home Assistant's lock dialog in this look, and a tile that locks with one tap ----
// lock_panel.h decides (what may happen, which keys, when a code is asked for); this draws it. A tap on the tile locks
// what is not locked at once. A locked lock asks first: the tile turns orange, and its circle
// beats and says "Confirm", and a second tap within five seconds unlocks. The card (hold the tile) has the key that
// changes the state, both keys while the lock is jammed, and Open door where the lock has one; Unlock and Open door ask
// for a second tap on the same key. A lock with a code opens the alarm panel's keypad instead, with its lock after
// wrong codes: typing the code is the second tap. The animations are the alarm panel's: a heartbeat while the lock
// moves or waits for its second tap, a ring going round while it moves, and a ring that closes round the lock when it
// locks.

// The "tap again" a tile waits for lives on the tile (Tile::ask_act, firmware 0.16.0+); one tile waits at a time, and
// `lock_waits` says whether any does, so lock_tick has nothing to look at otherwise.
inline bool lock_waits = false;
inline lock_panel::Confirm lock_ask_of(const Tile &t) {
  lock_panel::Confirm c;
  if (t.ask_act >= 0) {
    c.act = (lock_panel::Act) t.ask_act;
    c.since = t.ask_since;
  }
  return c;
}

inline void lock_keep_ask(Tile &t, const lock_panel::Confirm &c) {
  t.ask_act = c.act == lock_panel::NONE ? -1 : (int8_t) c.act;
  t.ask_since = c.since;
}

inline lv_obj_t *lock_ring = nullptr;
inline lock_panel::Lock lock_of(const Tile &t) {
  lock_panel::Lock l;
  l.state = t.state;
  l.supported = t.supported;
  l.assumed = t.extra().assumed;
  l.available = t.available() && fresh();
  return l;
}

inline lock_panel::Guard lock_guard(const Tile &t) { return lock_panel::guard_of(t.guard); }
inline bool lock_noting(const Tile &t) { return t.noted_at && esphome::millis() - t.noted_at < 3000; }
inline bool lock_asking(const Tile &t, bool card, lock_panel::Act a = lock_panel::NONE) {
  if (t.ask_act < 0 || t.ask_card != card) return false;
  const uint32_t now = esphome::millis();
  const auto c = lock_ask_of(t);
  return a == lock_panel::NONE ? c.any(now) : c.waiting(a, now);
}

// Ends the "tap again" of every tile but `keep`: each shows its state again at once, on its tile or its open card.
inline void lock_end_asks(size_t keep = SIZE_MAX) {
  for (size_t i = 0; i < model.count; ++i) {
    auto &t = model.tiles[i];
    if (i == keep || t.ask_act < 0) continue;
    t.ask_act = -1;
    if (!t.ask_card) refresh_tile(i, redraw_log::TileWhy::tick);
    else if (detail_index == i && detail_shown()) redraw_detail();
  }
}

inline const char *lock_state_text(const std::string &state) {
  using namespace screen_text;
  if (state == "locked") return tr(txt::ha_lock_locked);
  if (state == "unlocked") return tr(txt::ha_lock_unlocked);
  if (state == "locking") return tr(txt::ha_lock_locking);
  if (state == "unlocking") return tr(txt::ha_lock_unlocking);
  if (state == "open") return tr(txt::ha_lock_open);
  if (state == "opening") return tr(txt::ha_lock_opening);
  if (state == "jammed") return tr(txt::ha_lock_jammed);
  return state.c_str();
}

// A key's word, as Home Assistant's dialog names it; the keypad's title too.
inline const char *lock_action_text(unsigned act) {
  if (act == lock_panel::LOCK) return tr(txt::ha_lock_action_lock);
  if (act == lock_panel::UNLOCK) return tr(txt::ha_lock_action_unlock);
  return tr(txt::ha_lock_action_open_door);
}

// The tile's icon: the open lock while it waits for the second tap that unlocks it. A chosen icon stays.
inline const char *lock_icon(const Tile &t) { return lock_panel::icon(t.state); }
// The line under the name: the second tap it waits for, a lock-only tile's word, or Home Assistant's word for the
// state, and on the card who changed it last.
inline std::string lock_status(const Tile &t, bool card) {
  if (!t.available()) return tr(txt::ha_unavailable);
  if (!card && lock_asking(t, false)) return tr(txt::lock_confirm);
  if (!card && lock_noting(t)) return tr(txt::lock_lock_only);
  std::string text = !t.extra().state_word.empty() ? t.extra().state_word : std::string(lock_state_text(t.state));
  if (card && !t.extra().changed_by.empty() && !lock_panel::moving(t.state)) text += " · " + t.extra().changed_by;
  return text;
}

inline std::string lock_card_line(const Tile &t) {
  if (t.refused_at) return refused_words(t);
  if (alarm_card_note && esphome::millis() - alarm_card_note_at < 6000) return tr(alarm_card_note);
  return lock_status(t, true);
}

// The tile's colour: orange while it waits for the second tap, else Home Assistant's for the state.
inline uint32_t lock_accent(const Tile &t) {
  return lock_asking(t, false) ? lock_panel::ORANGE : lock_panel::color(t.state);
}

// What a tap or a key asks for: lock, unlock or open. A code opens the keypad; Unlock and Open door wait for a second
// tap on the same tile or key; the rest goes to Home Assistant at once.
inline void lock_do(unsigned index, lock_panel::Act act, bool card) {
  using namespace lock_panel;
  if (index >= model.count) return;
  auto &t = model.tiles[index];
  const uint32_t now = esphome::millis();
  if (!can(lock_of(t), act, lock_guard(t)) || t.waiting(now)) return;
  const auto &x = t.extra();
  if (needs_code(x.code_format, x.code_saved)) {
    t.ask_act = -1;
    if (!code_typable(x.code_format)) {
      alarm_card_note = txt::alarm_letters;
      alarm_card_note_at = now;
    } else {
      alarm_wipe(alarm_pad.code);
      alarm_pad.open = true;
      alarm_pad.mode = act;
      alarm_pad.note = 0;
      alarm_pad.entity = t.entity;
    }
    if (card) redraw_detail();
    else {
      active_index = (int) index;
      show_detail(index);
    }
    return;
  }
  if (confirms(act)) {
    // One tile waits at a time: a first tap here ends another tile's wait, and the card's wait is not the tile's.
    lock_end_asks(index);
    if (t.ask_card != card) t.ask_act = -1;
    t.ask_card = card;
    auto c = lock_ask_of(t);
    const bool second = c.press(act, now);
    lock_keep_ask(t, c);
    if (!second) {
      lock_waits = true;
      ESP_LOGI("lock", "%s: tap again to %s", t.entity.c_str(), act == OPEN ? "open" : "unlock");
      if (card) redraw_detail();
      else refresh_tile(index, redraw_log::TileWhy::finger);
      return;
    }
  }
  t.ask_act = -1;
  // "Unlocking" at once, never "unlocked": what a lock came to only the lock can say (docs/OPTIMISTIC.md).
  command(t, service(act));
  if (card) redraw_detail();
  else refresh_tile(index, redraw_log::TileWhy::finger);
}

// A finger on the tile (tile_controls::TapRoute::LOCK).
inline void lock_tap(unsigned index) {
  if (index >= model.count) return;
  auto &t = model.tiles[index];
  const auto act = lock_panel::tap(lock_of(t), lock_guard(t));
  if (act == lock_panel::NONE) {
    if (t.state == "locked" && lock_guard(t) == lock_panel::Guard::LOCK_ONLY) {
      t.noted_at = std::max<uint32_t>(1, esphome::millis());
      refresh_tile(index, redraw_log::TileWhy::finger);
    }
    return;
  }
  lock_do(index, act, false);
}

// The ring round the card's lock: a short arc going round while it moves, and a ring closing when it locks.
inline void lock_card_ring(const Tile &t, int cx, int cy, int size, int width) {
  lock_ring = nullptr;
#if LV_USE_ARC
  const bool closing = t.state == "locked" && alarm_arrived(t);
  if (!lock_panel::moving(t.state) && !closing) return;
  const uint32_t colour = theme::state(lock_panel::color(t.state));
  auto *arc = lv_arc_create(detail_root);
  lv_obj_remove_style_all(arc);
  kit::place(arc, {cx - size / 2, cy - size / 2, size, size});
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(arc, width, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, width, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(arc, lv_color_hex(theme::tint(colour, 38)), LV_PART_MAIN);
  lv_obj_set_style_arc_opa(arc, closing ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, lv_color_hex(colour), LV_PART_INDICATOR);
  lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_arc_set_rotation(arc, 270);
  lv_arc_set_bg_angles(arc, 0, 360);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, arc);
  if (closing) {
    lv_arc_set_angles(arc, 0, 0);
    lv_anim_set_values(&a, 0, 360);
    lv_anim_set_duration(&a, 500);
    lv_anim_set_exec_cb(&a, alarm_ring_close);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(
        &a, [](lv_anim_t *done) { lv_obj_add_flag(static_cast<lv_obj_t *>(done->var), LV_OBJ_FLAG_HIDDEN); });
    screen_motion::start(&a);
    return;
  }
  lv_arc_set_angles(arc, 0, 70);
  lv_anim_set_values(&a, 270, 630);
  lv_anim_set_duration(&a, 1600);
  lv_anim_set_exec_cb(&a, alarm_ring_turn);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  screen_motion::start(&a);
  lock_ring = arc;
#else
  (void) t;
  (void) cx;
  (void) cy;
  (void) size;
  (void) width;
#endif
}

// The lock and alarm cards (docs/CARD_PARTS.md, "Security cards"): every state, every step of a code, every attempt,
// a second tap asked for and a lockout are their shape, so each of those builds the card as it always did, with its
// animations. Only their status line paints itself (who locked it, a note that runs out).
inline uint32_t security_card_shape(const Tile &t) {
  Fingerprint f;
  auto add = [&](const std::string &text) {
    f.add(text);
    f.write('|');
  };
  auto number = [&](uint32_t v) { add(std::to_string(v)); };
  const uint32_t now = esphome::millis();
  const auto &x = t.extra();
  const auto codes = alarm_codes(t);
  add(t.entity);
  add(t.state);
  add(t.icon);
  add(t.guard);
  number(t.send_after);
  number(t.supported);
  f.write(t.available());
  f.write(fresh());
  add(codes.format);
  f.write(codes.arm_required);
  f.write(codes.saved);
  f.write(x.assumed);
  number(x.alarm_end);
  number(x.alarm_delay);
  f.write(alarm_pad.open);
  number(alarm_pad.mode);
  number(alarm_pad.code.size());
  add(alarm_pad.entity);
  number(alarm_pad.note);
  f.write(alarm_pad.note && now - alarm_pad.note_at < 4000);
  number(alarm_pad.shake_at);
  f.write(alarm_attempt.active);
  add(alarm_attempt_entity);
  f.write(alarm_lock.locked(now));
  number(alarm_lock.remaining_s(now));
  number(alarm_left(t));
  f.write(alarm_arrived(t));
  f.write(awake());
  for (auto act : {lock_panel::LOCK, lock_panel::UNLOCK, lock_panel::OPEN}) f.write(lock_asking(t, true, act));
  f.write(lock_asking(t, false));
  f.write(lock_noting(t));
  number((uint32_t) (int32_t) t.ask_act);
  f.write(t.ask_card);
  number(t.ask_since);
  f.write(t.loading(now));
  f.write(t.refused_at != 0);
  return f.value;
}

inline void lock_tap(Tile &, int act) {
  if (act < (int) lock_panel::NONE) lock_do(detail_index, (lock_panel::Act) act, true);
}

// What a lock's card says and does now: the lock, what its tile allows of it, and the first of its keys that waits.
struct LockCard {
  const Tile &t;
  const lock_panel::Lock lock = lock_of(t);
  const lock_panel::Guard guard = lock_guard(t);
  const lock_panel::Act primary = lock_panel::primary(lock, guard);
  // Its big key asks for a second tap; the Open door key that waits asks on its own.
  const bool asks = lock_asking(t, true) && !lock_asking(t, true, lock_panel::OPEN);
  const uint32_t colour = asks ? lock_panel::ORANGE : lock_panel::color(t.state);
  bool works() const {
    return this->primary != lock_panel::NONE && lock_panel::can(this->lock, this->primary, this->guard);
  }
};

// The word under the big key: what a tap does, "Confirm" in orange while it waits, the state while it moves, and why a
// lock-only tile's locked lock does nothing.
inline std::string lock_card_word(const LockCard &c) {
  if (!c.t.available()) return tr(txt::ha_unavailable);
  if (c.asks) return tr(txt::lock_confirm);
  if (lock_panel::moving(c.t.state)) return lock_state_text(c.t.state);
  if (c.primary != lock_panel::NONE) return lock_action_text(c.primary);
  return c.guard == lock_panel::Guard::LOCK_ONLY ? tr(txt::lock_lock_only) : "";
}

// The lock itself is the big key, as Apple's Home and Home Assistant's own lock dialog make the lock the control: a
// round key in its state's colour, and under it the word of what a tap does (Lock, Unlock, Confirm).
inline void lock_big_key(const LockCard &c, const SecuritySheet &s, const ui::Rect &hero) {
  const Tile &t = c.t;
  const int ring = s.ring_w + s.ring_gap, inner = ui::px(s.large ? 10 : 6);
  const HeroKey k = hero_key({hero.x, hero.y, hero.w, hero.h}, s.m.text_h, ring);
  // The key is the disc that says the state (theme::state_disc): shut, locked or jammed, is the one it stands for.
  const theme::Dress dress = theme::state_disc(c.colour, t.available(), t.state == "locked" || t.state == "jammed");
  auto *big = card_key({.at = {k.cx - k.d / 2, k.cy - k.d / 2, k.d, k.d},
                        .icon = "",
                        .tone = {dress.ground, theme::pressed(dress.ground), dress.ink,
                                 dress.rim ? kit::Tone::ALWAYS : kit::Tone::NEVER},
                        .enabled = c.works()},
                       {lock_tap, (int) c.primary});
  hero_key_face(big,
                c.asks           ? lock_panel::glyph::LOCK_OPEN
                : t.icon.empty() ? lock_panel::icon(t.state)
                                 : t.icon.c_str(),
                dress.ink);
  const bool confirms = c.asks && t.available();
  kit::words(detail_root, lock_card_word(c),
             {.x = hero.x + inner,
              .y = k.word_y,
              .w = hero.w - 2 * inner,
              .font = s.text,
              .ink = confirms ? kit::Colour(theme::foreground(lock_panel::ORANGE)) : kit::Colour(theme::INK),
              .align = LV_TEXT_ALIGN_CENTER});
  lock_card_ring(t, k.cx, k.cy, k.d + 2 * ring, s.ring_w);
  if (!awake() || !t.available()) return;
  const uint32_t glow = theme::state(c.colour);
  const bool locked = t.state == "locked";
  if (c.asks) alarm_beat(big, glow, 1000, s.beat(), false);
  else if (lock_panel::moving(t.state)) alarm_beat(big, glow, 1600, s.beat(), false);
  else if (alarm_arrived(t)) {
    if (locked) alarm_beat(big, glow, 600, s.beat(), true);
    alarm_spring(big, locked ? 450 : 0);
  }
}

// A key under it, neutral as Home Assistant's dialog draws them: the colour belongs to the lock, not to what a key
// does. One that waits for its second tap turns orange and asks, as Home Assistant's Open door key does.
inline void lock_side_key(const LockCard &c, const SecuritySheet &s, const ui::Rect &at, lock_panel::Act act) {
  const bool opens = act == lock_panel::OPEN, waiting = lock_asking(c.t, true, act);
  const uint32_t ask = theme::state(lock_panel::ORANGE);
  const std::string words = !waiting ? std::string(lock_action_text(act))
                            : opens  ? tr(txt::ha_lock_action_open_door_confirm)
                                     : tr(txt::lock_really_unlock);
  card_key({.at = at,
            .icon = act == lock_panel::UNLOCK ? lock_panel::glyph::LOCK_OPEN : lock_panel::glyph::DOOR_OPEN,
            .words = words.c_str(),
            .font = s.text,
            .icon_font = s.icons_in(at.h, 10),
            .tone = waiting ? kit::Tone{ask, theme::pressed(ask), theme::ON_ACCENT, kit::Tone::NEVER} : kit::LINED,
            .margin = ui::px(10),
            .enabled = lock_panel::can(c.lock, act, c.guard)},
           {lock_tap, (int) act});
}

inline void render_lock_detail(const CardPage &page) {
  auto &t = page.t;
  security_begin(t);
  if (alarm_pad.open && !t.available()) alarm_close_pad();
  security_forget(t);
  lock_ring = nullptr;
  SecuritySheet s(page);
  if (alarm_pad.open) {
    security_keypad(page, s, lock_action_text(alarm_pad.mode));
    return;
  }
  // The lock's hero is its control, so it takes the height the alarm's shield leaves to its keys.
  s.m.hero_cap = ui::px(s.large ? 300 : 190);
  const LockCard card{t};
  const auto keys = lock_panel::secondary(card.lock, card.guard);
  const auto l = alarm_panel::card_layout(s.m, page.width, s.top, s.bottom, keys.count, false);
  detail_card(l.hero.x, l.hero.y, l.hero.w, l.hero.h);
  lock_big_key(card, s, l.hero);
  for (unsigned i = 0; i < l.key_count; ++i) lock_side_key(card, s, l.keys[i], keys.act[i]);
}

// A new state of a lock arrived (page_receiver): an attempt may be settled by it, and a "tap again" for it ends.
inline void lock_state_arrived(unsigned index, const std::string &before) {
  if (index >= model.count) return;
  auto &t = model.tiles[index];
  if (alarm_attempt.active && t.entity == alarm_attempt_entity)
    alarm_settled(
        alarm_attempt.settle_if(lock_panel::reached(t.state, (lock_panel::Act) alarm_attempt.mode), esphome::millis()),
        true);
  if (before != t.state) t.ask_act = -1;
}

// Every tick (tick()): a "tap again" that ran out, or a screen that went to sleep, puts the tile or the card back.
inline void lock_tick() {
  if (!lock_waits) return;
  const uint32_t now = esphome::millis();
  bool waiting = false;
  for (size_t i = 0; i < model.count; ++i) {
    auto &t = model.tiles[i];
    if (t.ask_act < 0) continue;
    if (awake() && lock_ask_of(t).any(now)) {
      waiting = true;
      continue;
    }
    t.ask_act = -1;
    if (!t.ask_card) refresh_tile(i, redraw_log::TileWhy::tick);
    else if (detail_index == i && detail_shown()) redraw_detail();
  }
  lock_waits = waiting;
}

inline AlarmLook lock_look(const Tile &t) {
  if (!t.available()) return LOOK_NONE;
  if (lock_asking(t, false)) return LOOK_TRIGGERED;
  if (lock_panel::moving(t.state)) return LOOK_ARMING;
  return LOOK_NONE;
}

// A card that closes forgets the second tap its keys waited for.
inline void lock_card_closed() {
  if (detail_index < model.count && model.tiles[detail_index].ask_card) model.tiles[detail_index].ask_act = -1;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
