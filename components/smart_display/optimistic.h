#pragma once
// What a finger changed, shown at once and squared with Home Assistant later (docs/OPTIMISTIC.md).
//
// Every control that changes a value of an entity goes through one Wish: the value the finger wants, kept in front of
// what Home Assistant reports until Home Assistant agrees, says something else, refuses, or leaves it as it was. The
// rules follow Home Assistant's own frontend:
// - the new value shows at once (ha-entity-toggle, the mode selects of its card features);
// - a choice (on or off, a mode, play) goes out at once; taps that come while it is on its way are folded into one:
//   only the last wish goes out, once Home Assistant has taken the one before, and none when it is what was sent
//   already. A fast Home Assistant gets every tap, a slow device a burst as one action;
// - a step (-/+) goes out once the finger rested `quiet` ms, as Home Assistant's target temperature waits for the last
//   press, so 16 to 20 is one call and not four;
// - a report that still says the value from before is a message from before the action, and the wish stays in front
//   (a Hue room reports its lamps first and itself a second later);
// - the value sent reported ends it; any other value ends it too, and that value shows: Home Assistant decides;
// - a level (travels(): a brightness, a colour, a volume, a speed, a cover's place) gets there on the way, and says so:
//   a lamp told 250 reported 250 after 0.2 s, 234 after 1.7 s and 250 again after 2.2 s. So no value on the way ends
//   it. The level stays where the finger left it until the device stood still for REST, and only then a value elsewhere
//   shows, as Apple's Home shows where a blind goes and never where it is;
// - a command to a device that says itself where it is on the way (a lock, a robot, a timer) wishes that word:
//   "unlocking", "starting", "paused". Never the end, which the screen cannot know. A robot is asked how it is twice a
//   minute, so it has a minute (patience());
// - another track cannot be shown before it is there: what the player plays now is said to be on its way out, every tap
//   is a track of its own, and it ends when as many tracks came by as were asked for;
// - a refusal puts the old value back at once (the mode selects' catch), and nothing heard for NO_RESPONSE puts it back
//   and says so.
//
// This file knows values as text and time as millis(); runtime_tiles.h reads and writes the tile's fields
// (wish_read, wish_write) and sends the actions. Pure, so tests/test_optimistic.cpp runs it on the host.
#include <array>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>

namespace optimistic {

// Nothing heard of the value this long after the action went out: the old value comes back and the tile says "No
// response", whether Home Assistant said "it worked" or nothing at all. An action that is no wish waits as long
// (watch_call).
constexpr uint32_t NO_RESPONSE = 10000;
// A level whose device reported no other value for this long stands still: what it says then is where it is. The gaps
// between a Zigbee lamp's reports in one fade were up to 1.6 s.
constexpr uint32_t REST = 3000;
// And no level is held longer than this, for a device that never stands still (a lamp that runs through its colours).
constexpr uint32_t LEVEL_CAP = 60000;
// A robot that Home Assistant passed the command on to has this long to say so: a Roborock S8 took 29 s.
constexpr uint32_t ROBOT_PATIENCE = 60000;
// Where "it worked" may be all there is to hear (a door's latch that opened and shut again, no next track), the wish
// ends without a word this long after it went out.
constexpr uint32_t QUIET_END = 5000;
// A player that skipped several tracks at once told of one: it plays the last once it said nothing new for this long.
constexpr uint32_t TRACK_REST = 2000;
// The value of TRACK.
constexpr const char *SKIP = "skip";
// A newer wish waits for the answer to the one on its way; where none will come (watch_call had no place free), it
// goes this long after the one before.
constexpr uint32_t NEXT_UNWATCHED = 400;
// A wish nothing was heard of this long after it went out shows that it waits (wait_sign_lvgl.h); a device that answers
// in time never shows it.
constexpr uint32_t SLOW_SHOW = 1000;

// What a tile shows that a finger can change; runtime_tiles.h reads and writes each (wish_read, wish_write).
enum class Field : uint8_t {
  ON_OFF,           // state "on" / "off": lights, switches, fans, automations, remotes, humidifiers
  OPTION,           // state = the option: select, input_select
  HVAC_MODE,        // state = the mode: climate, water_heater
  AWAY_MODE,        // "on" / "off": a water heater's away mode
  HUMIDIFIER_MODE,  // the humidifier's mode attribute
  FAN_MODE,         // a thermostat's fan mode
  SWING_MODE,       // a thermostat's swing mode
  PRESET_MODE,      // a thermostat's preset mode
  ACTIVITY,         // a remote's activity (and it is on)
  PLAYING,          // "1" playing, "0" not: a player's play / pause key
  SHUFFLE,          // "1" / "0"
  REPEAT,           // "off" / "all" / "one"
  MUTED,            // "1" / "0"
  // A part of the tile's entity, named by the wish's `item` (a lamp of a group, a row of a light's effects page):
  LAMP_ON,          // "1" / "0": a lamp of a group
  LAMP_LEVEL,       // its brightness 1-100, "0" for off
  LAMP_HUE,         // its hue 0-360 (at full saturation)
  LAMP_KELVIN,      // its white shade in kelvin
  MEMBER_POSITION,  // a cover of a cover group (firmware 0.57.0): its position 0-100
  MEMBER_TILT,      // its slats' tilt 0-100
  EFFECT,           // the effect a light runs (no item: the light itself)
  ROW_OPTION,       // the option of a select on the light's device (item: the select)
  ROW_NUMBER,       // the value of a number on the light's device (item: the number)
  VACUUM_ROW,       // the choice of a vacuum's row (item: the row's kind, 'm' mode, 's' suction, 'w' water)
  // The light's own colour (its colour card): its hue 0-360 at full saturation, its white shade in kelvin.
  HUE,
  KELVIN,
  // A light's preset (module light_presets): its brightness and white shade or colour at once, "80|k2700"
  // (docs/LIGHT_PRESETS.md).
  PRESET,
  // A level a slider sets, off as "0": a light's brightness 0-255, a fan's speed 0-100.
  BRIGHTNESS,
  PERCENTAGE,
  // The steps of the -/+ keys and of a plugin (plugin API 0.31, plugin_wish.h): sent once the finger rests.
  NUMBER,       // the state of a number or input_number
  TEMPERATURE,  // a thermostat's, water heater's or humidifier's target (its -/+ keys and its slider too)
  RANGE,        // both ends of a thermostat set to a range, "20|24"
  VOLUME,       // a player's volume, 0-100 (its slider too)
  // A text's value (text, input_text: state = the text), sent from its field (module text_edit, docs/TEXT_ENTITY.md).
  TEXT,
  // What a device was told to do, in its own word for being on the way (tile_controls::meant).
  LOCK,   // "locking", "unlocking" or "opening"; never "locked" or "unlocked"
  ROBOT,  // a vacuum's "starting" (vacuum_live.h), "paused", "returning" or "idle"
  TIMER,  // "active", "paused" or "idle", with the time it has left
  TRACK,  // "skip": another track is on its way; as it is read, the track that plays and when it began
};

// A level: its device moves to the value and may report where it is on the way.
constexpr bool travels(Field f) {
  return f == Field::BRIGHTNESS || f == Field::PERCENTAGE || f == Field::VOLUME || f == Field::PRESET ||
         f == Field::HUE || f == Field::KELVIN || f == Field::LAMP_LEVEL || f == Field::LAMP_HUE ||
         f == Field::LAMP_KELVIN || f == Field::MEMBER_POSITION || f == Field::MEMBER_TILT;
}

// A level whose 0 is off: a report of off is someone switching it off, never a place on the way.
constexpr bool zero_is_off(Field f) {
  return f == Field::BRIGHTNESS || f == Field::PERCENTAGE || f == Field::LAMP_LEVEL || f == Field::PRESET;
}

inline bool is_off(Field f, const std::string &value) { return zero_is_off(f) && std::atoi(value.c_str()) == 0; }

// How far a level may be from what was asked and still be it: a lamp rounds its brightness and its white shade, a fan
// takes the nearest of its speeds (three of them at the fewest).
constexpr int slack(Field f) {
  switch (f) {
    case Field::BRIGHTNESS: return 8;
    case Field::PERCENTAGE: return 17;
    case Field::HUE:
    case Field::LAMP_HUE: return 10;
    case Field::KELVIN:
    case Field::LAMP_KELVIN: return 150;
    default: return 3;
  }
}

// Whether a level reported is the level asked for. A preset is several numbers in one text ("80|k2700", "60|h280,41"):
// the same words, its brightness as a level's and the rest as a colour's.
inline bool near(Field f, const std::string &a, const std::string &b) {
  if (a == b) return true;
  if (!travels(f) || a.empty() || b.empty() || is_off(f, a) != is_off(f, b)) return false;
  const char *x = a.c_str(), *y = b.c_str();
  int room = slack(f);
  while (*x && *y) {
    char *after_x, *after_y;
    const long n = std::strtol(x, &after_x, 10), m = std::strtol(y, &after_y, 10);
    if (after_x != x && after_y != y) {
      const long apart = std::labs(n - m);
      const bool turn = f == Field::HUE || f == Field::LAMP_HUE;  // 358 and 2 degrees are neighbours
      if (apart > room && !(turn && 360 - apart <= room)) return false;
      x = after_x;
      y = after_y;
      continue;
    }
    if (*x != *y) return false;
    room = *x == 'k' ? slack(Field::KELVIN) : slack(Field::HUE);
    ++x;
    ++y;
  }
  return !*x && !*y;
}

// IDLE: nothing. READY: to go out at the next tick (a step waits for its quiet first). SENT: on its way, `sent` asked
// for, `want` maybe newer.
enum class Phase : uint8_t { IDLE, READY, SENT };

// What a report, an answer or the clock did to a wish.
enum class Outcome : uint8_t {
  KEEP,   // the wish stays in front; write `want` over the report
  THERE,  // a preset reported: what each lamp made of it shows, and the wish stays on guard for the rest of the fade
  DONE,   // Home Assistant reports what was wished
  CORRECTED,  // Home Assistant reports another value: that one shows
  SEND,       // send the action for `want` now (`sent` is set to it)
  DROP,       // what is wished is what Home Assistant has: nothing to send
  REVERT,     // put `before` back (refused, nothing heard, or a level that came to rest elsewhere)
};

struct Wish {
  std::string entity;  // the tile's entity, whose reports square the wish
  std::string target;  // the entity the action goes to (a player's speaker), whose answers do
  Field field = Field::ON_OFF;
  std::string item;       // which part of the entity, for a field of a part (a lamp, a row); empty for the tile's own
  bool rendered = false;  // the action's value is one Home Assistant renders (a list such as hs_color)
  // `before`: what Home Assistant had before the action on its way, and for a level what it said last; `sent`: what
  // that action asks; `want`: the shown.
  std::string before, sent, want;
  // The action that makes `want` come true, kept from the last tap.
  std::string service, key, value;
  std::string key2,
      value2;  // a second field of the action (a preset's colour beside its brightness), rendered as `value`
  Phase phase = Phase::IDLE;
  uint32_t quiet = 0;  // 0 for a choice; a step's rest before it goes out
  uint32_t changed_at = 0, sent_at = 0, answered_at = 0;
  uint8_t tracks = 0;       // TRACK: how many tracks are still to come by
  uint32_t moved_at = 0;    // when a level last reported another value than before; 0 while nothing was heard of it
  bool refused = false;     // REVERT because Home Assistant said no: the tile says so
  bool silent = false;      // REVERT because nothing was heard: the tile says that
  bool watched = false;     // Home Assistant was asked to answer the action on its way
  bool slow_shown = false;  // its tile shows that it waits (slow())
  bool live() const { return phase == Phase::READY || phase == Phase::SENT; }
  bool queued() const { return phase == Phase::SENT && want != sent; }
};

// A finger's new wish for a field; `shown` is what the tile shows now. A choice goes out with the next tick (the caller
// runs it at once); a step after `quiet` ms of rest. While an action is on its way the wish only changes `want`: the
// answer to that action sends it (settle). A level says where to, so a newer one goes out at once, as Home Assistant's
// own slider sends every value it is let go at.
inline void want(Wish &w, const std::string &entity, const std::string &target, Field field, const std::string &shown,
                 const std::string &value, uint32_t now, uint32_t quiet = 0, const std::string &item = "") {
  if (!w.live() || w.entity != entity || w.field != field || w.item != item) {
    w = Wish();
    w.entity = entity;
    w.field = field;
    w.item = item;
    w.before = shown;
    w.phase = Phase::READY;
  } else if (w.phase == Phase::SENT && (travels(field) || field == Field::TRACK)) {
    w.phase = Phase::READY;
  } else if (w.phase == Phase::SENT && w.answered_at && value != w.sent) {
    w.before = w.sent;  // taken already: the newer one goes out from there
    w.phase = Phase::READY;
  }
  w.target = target;
  w.want = value;
  w.quiet = quiet;
  if (field == Field::TRACK && w.tracks < 99) ++w.tracks;
  w.changed_at = now;
  w.refused = w.silent = false;
}

// Whether two readings of TRACK are the same track, played from the same start: the words before the last '|', and the
// second it began, which wanders a little from report to report.
inline bool same_track(const std::string &a, const std::string &b) {
  const auto cut_a = a.rfind('|'), cut_b = b.rfind('|');
  if (cut_a == std::string::npos || cut_b == std::string::npos) return a == b;
  if (a.compare(0, cut_a, b, 0, cut_b) != 0) return false;
  return std::llabs(std::atoll(a.c_str() + cut_a + 1) - std::atoll(b.c_str() + cut_b + 1)) <= 4;
}

// A report from half way: a range of which only one end has arrived, which no device says for long, or what a robot
// still does before it does as it was told (it cleans on, stands a moment before it drives home).
inline bool half_way(const Wish &w, const std::string &reported) {
  if (w.field == Field::ROBOT) {
    if (w.sent == "starting") return false;
    if (reported == "cleaning" || reported == "returning") return true;
    return w.sent == "returning" && (reported == "paused" || reported == "idle");
  }
  if (w.field != Field::RANGE) return false;
  const auto low = [](const std::string &range) { return range.substr(0, range.find('|')); };
  const auto high = [](const std::string &range) { return range.substr(range.find('|') + 1); };
  const auto either = [&](const std::string &end, const std::string &was, const std::string &asked) {
    return end == was || end == asked;
  };
  return either(low(reported), low(w.before), low(w.sent)) && either(high(reported), high(w.before), high(w.sent));
}

// The action on its way is taken (Home Assistant answered or reported it): a newer wish goes out next.
inline Outcome settle(Wish &w, const std::string &taken) {
  if (w.want == taken) {
    w.phase = Phase::IDLE;
    return Outcome::DONE;
  }
  w.before = taken;
  w.phase = Phase::READY;
  return Outcome::KEEP;
}

// A state message for the wish's entity carries `reported` for its field.
inline Outcome report(Wish &w, const std::string &reported, uint32_t now) {
  if (!w.live()) return Outcome::DONE;
  // Nothing on its way yet: a new value is someone else's change, and the wish goes out from there.
  if (w.phase == Phase::READY) {
    w.before = reported;
    return Outcome::KEEP;
  }
  if (travels(w.field)) {
    if (reported.empty() || (is_off(w.field, reported) && !is_off(w.field, w.before) && !is_off(w.field, w.want))) {
      w.phase = Phase::IDLE;
      return Outcome::CORRECTED;
    }
    if (reported != w.before) {
      w.before = reported;
      w.moved_at = now ? now : 1;
    }
    return w.field == Field::PRESET && near(w.field, reported, w.want) ? Outcome::THERE : Outcome::KEEP;
  }
  if (w.field == Field::TRACK) {
    if (reported.empty() || same_track(reported, w.before)) return Outcome::KEEP;
    w.before = reported;
    w.moved_at = now ? now : 1;
    if (w.tracks && --w.tracks) return Outcome::KEEP;
    w.phase = Phase::IDLE;
    return Outcome::DONE;
  }
  if (reported == w.sent) return settle(w, reported);
  // A robot that cleans did start, also where it cleaned before it was called back.
  if (w.field == Field::ROBOT && w.sent == "starting" && reported == "cleaning") {
    if (w.want != w.sent) return settle(w, reported);
    w.phase = Phase::IDLE;
    return Outcome::DONE;
  }
  if (reported == w.before) return Outcome::KEEP;
  if (half_way(w, reported)) {
    if (w.field == Field::ROBOT) w.before = reported;  // what it does shows if it never obeys
    return Outcome::KEEP;
  }
  w.phase = Phase::IDLE;
  return Outcome::CORRECTED;
}

// The wait is over: what Home Assistant says shows again, and the tile says "No response" where nothing was heard and
// that is not what was asked.
inline Outcome give_up(Wish &w, bool heard) {
  w.phase = Phase::IDLE;
  const bool there = near(w.field, w.before, w.want);
  if (w.before == w.want || (there && w.field == Field::PRESET)) return Outcome::DONE;
  w.silent = !heard && !there;
  return Outcome::REVERT;
}

// How long a device may leave a wish unanswered.
inline uint32_t patience(const Wish &w) {
  return w.field == Field::ROBOT && w.answered_at ? ROBOT_PATIENCE : NO_RESPONSE;
}

// A wish whose "it worked" may be the last there is to hear of it.
inline bool ends_quietly(const Wish &w) {
  return w.answered_at && (w.field == Field::TRACK || (w.field == Field::LOCK && w.sent == "opening"));
}

// The clock: a wish ready to go out, a hold running out.
inline Outcome tick(Wish &w, uint32_t now) {
  if (w.phase == Phase::READY) {
    if (w.quiet && now - w.changed_at < w.quiet) return Outcome::KEEP;
    if (w.want == w.before && !travels(w.field)) {
      w.phase = Phase::IDLE;
      return Outcome::DROP;
    }
    w.phase = Phase::SENT;
    w.sent = w.want;
    w.sent_at = now;
    w.answered_at = w.moved_at = 0;
    w.watched = false;  // the sender says (sent())
    w.slow_shown = false;
    return Outcome::SEND;
  }
  if (w.phase == Phase::SENT) {
    // A newer wish where Home Assistant gives no answers: it goes a moment after the one before.
    if (w.queued() && !w.watched && now - w.sent_at >= NEXT_UNWATCHED) {
      settle(w, w.sent);
      return tick(w, now);
    }
    if (w.moved_at) {
      const uint32_t rest = w.field == Field::TRACK ? TRACK_REST : REST;
      if (now - w.moved_at >= rest || now - w.sent_at >= LEVEL_CAP) return give_up(w, true);
    } else if (ends_quietly(w) && now - w.sent_at >= QUIET_END) {
      return give_up(w, true);
    } else if (now - w.sent_at >= patience(w)) {
      return give_up(w, false);
    }
  }
  return Outcome::KEEP;
}

// The action went out after SEND; `watched`: Home Assistant will answer it.
inline void sent(Wish &w, bool watched) { w.watched = watched; }

// Home Assistant answered the action on its way: "it worked" lets a newer wish go next, a refusal
// puts the old value back at once (and drops what came after it).
inline Outcome answer(Wish &w, bool ok, uint32_t now) {
  if (w.phase != Phase::SENT) return Outcome::KEEP;
  if (!ok) {
    w.phase = Phase::IDLE;
    w.refused = true;
    return Outcome::REVERT;
  }
  if (w.queued()) return settle(w, w.sent);
  w.answered_at = now ? now : 1;
  return Outcome::KEEP;
}

// Sent, and nothing heard of the value after SLOW_SHOW: the tile shows that it waits. Not for a robot that has the
// command: its word says what it does, and it says so itself within the minute.
inline bool slow(const Wish &w, uint32_t now) {
  return w.phase == Phase::SENT && !w.moved_at && now - w.sent_at >= SLOW_SHOW && patience(w) == NO_RESPONSE &&
         !(travels(w.field) && near(w.field, w.before, w.want));
}

// Two fields that say the same of an entity: a lamp switched off is no longer at the brightness it was dragged to. The
// one a finger changed last stands.
inline bool overrules(Field newer, Field older) {
  const auto among = [&](std::initializer_list<Field> group) {
    bool a = false, b = false;
    for (Field f : group) {
      a = a || f == newer;
      b = b || f == older;
    }
    return a && b;
  };
  return newer != older && (among({Field::ON_OFF, Field::BRIGHTNESS, Field::PERCENTAGE, Field::PRESET}) ||
                            among({Field::HUE, Field::KELVIN, Field::PRESET}) ||
                            among({Field::LAMP_ON, Field::LAMP_LEVEL}) || among({Field::LAMP_HUE, Field::LAMP_KELVIN}));
}

// The few wishes a screen holds at once: a finger makes them one or two at a time.
template <size_t N>
struct Pool {
  std::array<Wish, N> wishes{};
  Wish *find(const std::string &entity, Field field, const std::string &item = "") {
    for (auto &w : wishes)
      if (w.live() && w.entity == entity && w.field == field && w.item == item) return &w;
    return nullptr;
  }
  // A slot for a new wish: the one for this field (and part), a free one, or the oldest (ended as if Home Assistant
  // agreed).
  Wish &slot(const std::string &entity, Field field, const std::string &item = "") {
    for (auto &w : wishes)
      if (w.live() && w.entity == entity && w.item == item && overrules(field, w.field)) w.phase = Phase::IDLE;
    if (Wish *w = find(entity, field, item)) return *w;
    for (auto &w : wishes)
      if (w.phase == Phase::IDLE) return w;
    Wish *oldest = &wishes[0];
    for (auto &w : wishes)
      if (w.changed_at < oldest->changed_at) oldest = &w;
    oldest->phase = Phase::IDLE;
    return *oldest;
  }
  bool any() const {
    for (auto &w : wishes)
      if (w.phase != Phase::IDLE) return true;
    return false;
  }
};

}  // namespace optimistic
