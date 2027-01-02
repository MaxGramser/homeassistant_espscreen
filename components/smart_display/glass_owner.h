#pragma once
// Who has the glass (firmware 0.78.0+; docs/ARCHITECTURE.md, "Who has the glass"). Several things fill the whole glass
// by themselves, and each comes when it comes: an alarm that counts someone in wants a code, someone rings at the door,
// another screen calls, an automation sends an alert, a plugin shows a popup. Before this they knew nothing of each
// other: whoever was made last lay on top, so an alert about the washing machine lay over the keypad of an alarm that
// was going off, and an alert that arrived closed a doorbell's ring on every screen. Now each of them claims the glass
// here, as audio_owner.h has them claim the speaker, and the highest has it.
//
// The ranking, highest first: ALARM (the alarm's card: someone has half a minute to type a code), DOORBELL (someone
// stands at the door), CALL (a call between screens), ALERT (a card of an automation), LOCK (the screen's own lock,
// lock_view.cpp: the page under it is seen and takes no finger), POPUP (a plugin's popup, and what someone opened over
// the whole glass: a camera, the list of screens to call). Of two in one rank the one that
// came last has the glass. A camera opened while an alert stands ranks with that alert (beside), so the picture tapped
// on an alert opens over it, and the next alert comes over both.
//
// What stands above the lock is answered without its code, as a phone's is: a ring, a call, an alert, the alarm's own
// keypad. What would change something in the house from there (the door, an alert's choice) asks the code first: the
// lock then comes over that view (claim_over) with its rank, for as long as that view stands. When it ends, the lock
// has its own rank again at once, so a call that comes next does not wait behind a keypad nobody needs any more.
//
// Waiting is not ending. A view that loses the glass, or that comes while a higher one has it, hides (`turn` with
// false) and stays what it was: its time runs on, it reports nothing to Home Assistant, and no other screen hears of
// it. When what lay over it goes, it has the glass again (`turn` with true). What ends while it waits is released like
// any other and never comes back.
//
// A finger that was on its way. Where one view makes way for another under a hand, the tap that was meant for the first
// would land on the second: a digit on an alert's OK, an OK on a key behind it. So every change that puts a view on the
// glass asks for a rest (`came`): the glass takes no touch for REST_MS, and a finger that is down counts for nothing.
// What a finger itself just opened over the page (a camera, a popup, the list, an alarm's keypad from its tile) asks
// for none: whoever opens the keypad in a hurry types at once.
//
// What is no view here: what a person opened on the page itself (a card, the settings, a list). It lies under every
// view and is still there when the last one goes; the alarm's card alone takes its place, as it is a card itself. The
// screensaver lies under everything and goes when something wakes the screen (screen_standby.h). The touch calibration
// and an update's progress are above all of it.
//
// Pure: no LVGL, no ESPHome. tests/test_glass_owner.cpp runs every order in which two and three views can come and go;
// tests/test_glass_owner.py holds the wiring. The screen has one owner, the().
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace glass_owner {

enum class View : uint8_t { POPUP, LIST, CAMERA, LOCK, ALERT, CALL, DOORBELL, ALARM };
constexpr int VIEWS = 8;
enum class Rank : uint8_t { POPUP = 1, LOCK, ALERT, CALL, DOORBELL, ALARM };  // lowest first

// How long the glass takes no touch after another view came on it. A person's own second tap on one key comes 150 to
// 300 ms after the first; nobody reads a new card and taps it within 400.
constexpr uint32_t REST_MS = 400;

inline const char *name(View v) {
  switch (v) {
    case View::POPUP: return "a popup";
    case View::LIST: return "the list to call";
    case View::CAMERA: return "a camera";
    case View::LOCK: return "the lock";
    case View::ALERT: return "an alert";
    case View::CALL: return "a call";
    case View::DOORBELL: return "the doorbell";
    case View::ALARM: return "the alarm";
  }
  return "?";
}

// The rank a view has unless its claim says another: an alert that stands for a ring (a screen without live pictures)
// claims as DOORBELL.
constexpr Rank rank_of(View v) {
  return v == View::ALARM      ? Rank::ALARM
         : v == View::DOORBELL ? Rank::DOORBELL
         : v == View::CALL     ? Rank::CALL
         : v == View::ALERT    ? Rank::ALERT
         : v == View::LOCK     ? Rank::LOCK
                               : Rank::POPUP;
}

class Owner {
 public:
  // A view has the glass again (true) or makes way (false), while it stands; set once by who draws it.
  void (*turn[VIEWS])(bool on) = {};
  void (*came)(uint32_t ms) = nullptr;      // another view is on the glass: it takes no touch for so long
  void (*log)(const char *line) = nullptr;  // one line a change

  // `v` wants the glass, newest in its rank. True: it has it, and shows itself. False: something higher does, and it
  // waits hidden until `turn` says so. Claimed again while it stands, it is the newest of its rank again. `opened`: a
  // finger opened it, so over the page the glass asks for no rest.
  bool claim(View v) { return claim(v, rank_of(v)); }
  bool claim(View v, Rank rank, bool opened = false) { return take(v, rank, opened, -1); }
  // `v` comes over what has the glass now, by a finger, and has its rank for as long as that stands.
  void claim_over(View v) {
    const int under = top_ == static_cast<int>(v) ? -1 : top_;
    take(v, under < 0 ? rank_of(v) : std::max(rank_of(v), claims_[under].rank), true, under);
  }
  // `v` ended, waiting or not, and what came over it has its own rank again. Nothing when it had no claim.
  void release(View v) {
    auto &c = claims_[static_cast<int>(v)];
    if (!c.held) return;
    c.held = false;
    for (int i = 0; i < VIEWS; ++i) {
      if (claims_[i].over != static_cast<int>(v)) continue;
      claims_[i].over = -1;
      claims_[i].rank = rank_of(static_cast<View>(i));
    }
    settle(-1);
  }

  bool held(View v) const { return claims_[static_cast<int>(v)].held; }  // it stands, on the glass or waiting
  bool on(View v) const { return top_ == static_cast<int>(v); }          // it has the glass
  bool waits(View v) const { return held(v) && !on(v); }
  bool any() const { return top_ >= 0; }
  Rank rank(View v) const { return claims_[static_cast<int>(v)].rank; }  // what it last claimed as
  View top() const { return static_cast<View>(top_); }                   // what has the glass, while any()
  // The rank of a camera that opens now: over an alert that stands, as its picture opens from it. Not on a locked
  // screen, where the picture waits under the lock.
  Rank beside() const { return held(View::ALERT) && !held(View::LOCK) ? Rank::ALERT : Rank::POPUP; }
  // What `v` shows on the glass changed under a finger without another view coming (the next alert on the same card).
  void changed(View v) const {
    if (on(v) && came) came(REST_MS);
  }

 private:
  struct Claim {
    bool held = false;
    Rank rank = Rank::POPUP;
    int over = -1;  // the view whose rank it has, while that stands (claim_over)
    uint32_t order = 0;
  };
  Claim claims_[VIEWS];
  int top_ = -1;
  uint32_t order_ = 0;
  bool opened_ = false;  // the claim of now is a finger's

  bool take(View v, Rank rank, bool opened, int over) {
    opened_ = opened || rank == Rank::POPUP;
    auto &c = claims_[static_cast<int>(v)];
    c.held = true;
    c.over = over;
    c.rank = rank;
    c.order = ++order_;
    settle(static_cast<int>(v));
    opened_ = false;
    const bool has = top_ == static_cast<int>(v);
    if (!has) say("%s waits: %s has the glass", v, static_cast<View>(top_));
    return has;
  }
  int highest() const {
    int best = -1;
    for (int i = 0; i < VIEWS; ++i) {
      if (!claims_[i].held) continue;
      if (best < 0 || claims_[i].rank > claims_[best].rank ||
          (claims_[i].rank == claims_[best].rank && static_cast<int32_t>(claims_[i].order - claims_[best].order) > 0))
        best = i;
    }
    return best;
  }
  // The glass goes to the highest. `claimer` shows itself when its claim is granted, so it is not turned here. A turn
  // may claim or release in its turn (an alert whose time ran out while it waited): the state is settled before it is
  // called, and the call after it asks again.
  void settle(int claimer) {
    const int before = top_, now = highest();
    if (now == before) return;
    top_ = now;
    if (before >= 0 && claims_[before].held) {
      if (now >= 0) say("%s makes way for %s", static_cast<View>(before), static_cast<View>(now));
      if (turn[before]) turn[before](false);
    }
    if (now < 0 || top_ != now) return;
    if (came && (before >= 0 || !opened_)) came(REST_MS);
    if (now == claimer) return;
    say("%s has the glass again", static_cast<View>(now), static_cast<View>(now));
    if (turn[now]) turn[now](true);
  }
  void say(const char *form, View a, View b) const {
    if (!log) return;
    char line[96];
    std::snprintf(line, sizeof line, form, name(a), name(b));
    log(line);
  }
};

// The screen's one owner.
inline Owner &the() {
  static Owner owner;
  return owner;
}

}  // namespace glass_owner
