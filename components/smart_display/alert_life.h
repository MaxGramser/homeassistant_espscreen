#pragma once
// An alert's life (firmware 0.64.0+; before, scripts and globals of packages/core.yaml and features/backlight.yaml):
// the card a Home Assistant automation puts over the whole screen (the actions show_alert and show_alert_choice), or
// the screen itself (an explanation of its own). What the card says and where its parts stand is alert_overlay.h's
// and LVGL's; this decides when it is up, what ends it and what Home Assistant hears. One state, private here.
//
// show(): an alert comes. It claims the glass (glass_owner.h) and has it unless something higher stands there: the
// alarm's keypad, a doorbell's ring, a call. Then it waits, whole, and shows when that goes; nothing of it blinks under
// a keypad. The card is made (glass.prepare: its keys and places, the frame for a camera's picture), filled (glass.fill)
// and revealed, and the screen lights: an alert lights a screen in standby, a standby by hand too, and holds it lit for
// as long as it stands (up(), which the standby asks). What someone had open on the page stays as it was, under it.
//
// Several at once (firmware 0.78.0+; before, a new alert replaced the one that was up, which was lost): the card shows
// one, the rest wait behind it, MOST at most. An alert for a doorbell goes first (a screen without live pictures shows
// a ring as an alert, `doorbell`), and of the others the newest. When the one on the card ends the next is there. The
// same title again is the same news: it takes the place of the one that stood, which reports "replaced", and so does the
// oldest one when there are more than MOST.
//
// It ends (dismiss) by its OK ("ok"), its second button ("button2"), its time running out ("timeout", when it has
// one; the time counts from its arrival, also while it waits), or from Home Assistant ("remote"): the action
// dismiss_alert, which ends every alert but a doorbell's, dismiss_titled (the app's op "alert", which names one), and a
// standby by hand, which ends them all. Each reports itself as esphome.screen_alert with its own title. An alert of the
// screen's own (own_next) reports nothing: no automation takes it for its own. With the last one gone what hung on the
// card is taken away, the backlight is back at its brightness and the standby time starts again.
//
// A flash: the backlight blinks `blinks` times when the alert is first on the glass, BLINK_DARK_MS dark and BLINK_LIT_MS
// lit each. The number is the board's: a backlight that must never go dark gives 0, and the card itself is the signal.
//
// Who may ask what. The actions, scripts and the card's two keys of packages/core.yaml call show, dismiss, flash,
// timeout and report; the op "alert" of the app calls next_is_doorbell and dismiss_titled, its op "camera" picture(). The
// standby ends the alerts (a standby by hand) and asks up(). The glass's owner calls turn(). What draws on the card
// hangs on the glass and only asks: the camera's picture (camera_answer_lvgl.h), a plugin's on_alert (glass.arrived), a
// change of look (color()). A doorbell's live view and a call are no alerts: each is a view of its own in glass_owner.h,
// and neither calls in here.
//
// Free of LVGL and ESPHome. packages/core.yaml binds the glass at boot (`the().glass`) and one script of it is the
// timer (`later`, due()). tests/test_alert_life.cpp runs every rule above, the meeting with the standby and with the
// other views included, and `tools/render/run.py guition --only alertlife` ends an alert every way on the real firmware
// and hears the event.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "alert_overlay.h"
#include "glass_owner.h"
#include "one_timer.h"
#include "screen_settings.h"

namespace alert_life {

// A blink: the backlight fades out and in over BLINK_FADE_MS, and stays dark and lit this long from the start of each
// fade. An ending brings the light back over END_FADE_MS.
constexpr int BLINK_FADE_MS = 60, END_FADE_MS = 80;
constexpr uint32_t BLINK_DARK_MS = 140, BLINK_LIT_MS = 180;
// The alerts a screen keeps at once. A wall of old news helps nobody, and each costs the CYD its texts in memory.
constexpr size_t MOST = 5;
// A ring the app announced belongs to the alert that follows within this time (next_is_doorbell).
constexpr uint32_t ANNOUNCED_MS = 20000;

// What only the firmware around this can do. Plain function pointers, each a no-op until packages/core.yaml binds it.
struct Glass {
  void (*take)(screen_alert::Alert &) = [](screen_alert::Alert &) {};   // an alert arrived: what was announced for it
                                                                 // beforehand, the camera of its picture
  void (*arrived)() = []() {};                                   // the same moment, for the plugins (on_alert)
  void (*prepare)(const screen_alert::Alert &) = [](const screen_alert::Alert &) {};  // the card's keys and places,
                                                                 // and the frame of its picture
  void (*fill)(const screen_alert::Alert &) = [](const screen_alert::Alert &) {};     // its words and its colour
  void (*reveal)(bool) = [](bool) {};                            // the card comes (true) or goes
  void (*cover)() = []() {};                                     // the card goes at once, under a view that came
  void (*pile)(size_t, uint32_t, uint32_t) = [](size_t, uint32_t, uint32_t) {};  // so many more wait behind the one on
                                                                 // the card, and the colours of the next two
  void (*clear)() = []() {};                                     // what hung on the card goes: a camera's picture
  void (*picture)(const std::string &) = [](const std::string &) {};  // the link of the card's picture came
  void (*gone)(const screen_alert::Alert &) = [](const screen_alert::Alert &) {};  // an alert ended, on the card or
                                                                 // behind it: its picture may go
  void (*wake)() = []() {};                                      // the screen lights; what is open stays open
  void (*stir)() = []() {};                                      // the standby time counts from now
  void (*light)(int, int) = [](int, int) {};                     // the backlight to a level (percent), over so many ms
  void (*report)(const char *, const std::string &) = [](const char *, const std::string &) {};  // an ending and
                                                                 // the alert's title, to Home Assistant
  void (*later)(uint32_t) = [](uint32_t) {};                     // due() after so many ms; a new ask replaces the last
  uint32_t (*now)() = []() -> uint32_t { return 0; };            // the clock, for a turn of the glass's owner
  void (*say)(const char *) = [](const char *) {};               // one line for the log
};

class Life {
 public:
  Glass glass;
  // How often the backlight blinks for an alert that flashes: the board's (ALERT_BLINKS), 0 where it never goes dark.
  int blinks = 4;

  // ---- to read, never to write ----
  bool up() const { return !list_.empty(); }         // an alert stands, on the glass or waiting under a higher view
  size_t count() const { return list_.size(); }
  bool stands(uint32_t number) const {               // the alert of this number has not ended
    for (const auto &e : list_) if (e.number() == number) return true;
    return false;
  }
  const std::string &title() const { return front() ? front()->alert.title : none(); }  // the one on the card
  uint32_t color() const { return front() ? front()->alert.color : 0; }  // its colour as it named it; 0: the normal card

  // The next alert is the screen's own: it reports nothing to Home Assistant.
  void own_next() { own_next_ = true; }
  // The alert with this title that comes next stands for a doorbell's ring (the app says so just before it).
  void next_is_doorbell(const std::string &title, uint32_t now) {
    ring_title_ = title;
    ring_at_ = now;
    ring_due_ = true;
  }

  void show(const screen_alert::Alert &given, uint32_t now) {
    Entry e;
    e.alert = given;
    e.own = own_next_;
    own_next_ = false;
    if (ring_due_ && now - ring_at_ < ANNOUNCED_MS && is_title(ring_title_, given.title)) {
      e.doorbell = true;
      ring_due_ = false;
    }
    e.timed = given.timeout_seconds > 0;
    e.until = now + static_cast<uint32_t>(given.timeout_seconds) * 1000UL;
    glass.take(e.alert);
    char line[160];
    std::snprintf(line, sizeof(line), "show \"%s\" timeout=%d flash=%d buttons=%d", given.title.c_str(), given.timeout_seconds,
                  static_cast<int>(given.flash), given.button2.empty() ? 1 : 2);
    glass.say(line);
    glass.arrived();
    // The same news again, or one too many: the one it replaces is gone before the new one stands.
    const uint32_t had = front() ? front()->number() : 0;
    for (size_t i = 0; i < list_.size(); ++i)
      if (list_[i].doorbell == e.doorbell && list_[i].alert.title == given.title) {
        drop(i, "replaced");
        break;
      }
    if (list_.size() >= MOST) drop(oldest(), "replaced");
    e.alert.number = ++numbers_;
    list_.push_back(std::move(e));
    glass.wake();
    pile();
    on_card(had, now, true);
    wait(now);
  }

  // The alert on the card ends, for the reason Home Assistant hears. "remote" is the action dismiss_alert, which names
  // none: every alert ends, but not a doorbell's, whose ring has an end of its own. Nothing when none stands.
  void dismiss(const char *reason) {
    if (std::string(reason) == "remote") return end({Ask::COMMON}, reason);
    if (const Entry *f = front()) end({Ask::NUMBER, f->number()}, reason);
  }
  // Every alert ends, a doorbell's too: a standby by hand.
  void dismiss_all(const char *reason) { end({Ask::EVERY}, reason); }
  // The alerts of one title end (the app knows which one it means), or with `doorbell` the one of a ring.
  void dismiss_titled(const std::string &title, bool doorbell, const char *reason) {
    end({doorbell ? Ask::RING : Ask::TITLE, 0, &title}, reason);
  }

  // The link of a picture came (the app's op "camera"): for the newest alert of that camera still without one.
  void picture(const std::string &camera, const std::string &url) {
    for (size_t i = list_.size(); i-- > 0;) {
      Entry &e = list_[i];
      if (e.alert.camera != camera || !e.alert.url.empty()) continue;
      e.alert.url = url;
      if (&e == front()) glass.picture(url);
      return;
    }
  }

  // The glass's owner gives the card the glass (again), or takes it (glass_owner.h).
  void turn(bool on) {
    if (!up()) return;
    if (!on) {
      blink_off();
      shown_ = false;
      glass.cover();
      return;
    }
    const uint32_t now = glass.now();
    reveal(now);
    wait(now);
  }

  // The backlight's blinks, from the start.
  void flash(uint32_t now) {
    if (blinks <= 0) {
      glass.say("no backlight blinks on this board");
      return;
    }
    step_ = 0;
    blinking_ = true;
    blink(now);
    waits_.ask(now, glass.later);
  }

  // The alert on the card closes by itself after so many seconds; a new time replaces the last.
  void timeout(int seconds, uint32_t now) {
    Entry *f = front();
    if (!f) return;
    f->timed = true;
    f->until = now + static_cast<uint32_t>(seconds) * 1000UL;
    wait(now);
  }

  // An ending of the alert on the card, to Home Assistant, unless the alert is the screen's own.
  void report(const char *action) {
    if (const Entry *f = front()) report(*f, action);
  }

  // The timer fired.
  void due(uint32_t now) {
    if (waits_.reached(BLINK, now)) blink(now);
    if (waits_.reached(END, now)) end({Ask::OVER, now}, "timeout");
    wait(now);
  }

 private:
  struct Entry {
    screen_alert::Alert alert;
    bool own = false;       // the screen's own: reports nothing
    bool doorbell = false;  // stands for a ring: before every other alert, and over a call
    bool seen = false;      // it was on the glass
    bool timed = false;     // closes by itself at `until`
    uint32_t until = 0;
    uint32_t number() const { return alert.number; }  // the higher the newer
  };
  // Which alerts an ending is for.
  struct Ask {
    enum Kind : uint8_t { EVERY, COMMON, NUMBER, TITLE, RING, OVER } kind;
    uint32_t value = 0;                  // NUMBER: the alert's; OVER: the moment
    const std::string *title = nullptr;  // TITLE
  };
  static bool asked(const Ask &ask, const Entry &e) {
    switch (ask.kind) {
      case Ask::EVERY: return true;
      case Ask::COMMON: return !e.doorbell;
      case Ask::NUMBER: return e.number() == ask.value;
      case Ask::TITLE: return !e.doorbell && is_title(*ask.title, e.alert.title);
      case Ask::RING: return e.doorbell;
      case Ask::OVER: return e.timed && static_cast<int32_t>(ask.value - e.until) >= 0;
    }
    return false;
  }
  enum Wait : uint8_t { END, BLINK, WAITS };
  one_timer::Waits<WAITS> waits_;
  std::vector<Entry> list_;
  uint32_t numbers_ = 0;
  bool shown_ = false;  // the card is revealed
  bool own_next_ = false;
  bool ring_due_ = false;
  std::string ring_title_;
  uint32_t ring_at_ = 0;
  int step_ = 0;  // of the blinks: even steps go dark, odd ones come back
  bool blinking_ = false;

  static const std::string &none() {
    static const std::string empty;
    return empty;
  }
  // A title as Home Assistant or the app sent it, against the one on the card, which is trimmed and clipped (make).
  static bool is_title(const std::string &sent, const std::string &shown) {
    const std::string whole = screen_alert::trimmed(sent);
    return whole == shown || screen_alert::clipped(whole, shown.size()) == shown;
  }
  const Entry *front() const {
    const Entry *best = nullptr;
    for (const auto &e : list_)
      if (!best || goes_before(e, *best)) best = &e;
    return best;
  }
  // What waits behind the card, the next first.
  void pile() const {
    const Entry *next = nullptr, *last = nullptr, *f = front();
    for (const auto &e : list_) {
      if (&e == f) continue;
      if (!next || goes_before(e, *next)) { last = next; next = &e; }
      else if (!last || goes_before(e, *last)) last = &e;
    }
    glass.pile(list_.size() - 1, next ? next->alert.color : 0, last ? last->alert.color : 0);
  }
  static bool goes_before(const Entry &a, const Entry &b) {
    return a.doorbell != b.doorbell ? a.doorbell : a.number() > b.number();
  }
  Entry *front() { return const_cast<Entry *>(static_cast<const Life *>(this)->front()); }
  size_t oldest() const {
    size_t at = 0;
    for (size_t i = 1; i < list_.size(); ++i)
      if (goes_before(list_[at], list_[i])) at = i;
    return at;
  }
  void report(const Entry &e, const char *action) {
    if (!e.own) glass.report(action, e.alert.title);
  }
  void drop(size_t i, const char *reason) {
    const Entry was = std::move(list_[i]);
    list_.erase(list_.begin() + i);
    glass.gone(was.alert);
    report(was, reason);
  }

  // The card follows the list: `had` is the number of the alert that was on it. Another one is put on it, in place when
  // the card is on the glass already, and it claims the glass in its own rank.
  void on_card(uint32_t had, uint32_t now, bool arrives) {
    Entry *f = front();
    if (!f) return;
    auto &owner = glass_owner::the();
    const bool other = f->number() != had;
    if (other) {
      blink_off();
      glass.prepare(f->alert);
      glass.fill(f->alert);
    }
    const bool was_shown = shown_;
    // Claimed for what came, which is the newest, and for another rank on the card; a next one of the same rank keeps
    // the place the last one had.
    const auto rank = f->doorbell ? glass_owner::Rank::DOORBELL : glass_owner::Rank::ALERT;
    if ((arrives && other) || rank != rank_ || !owner.held(glass_owner::View::ALERT)) {
      rank_ = rank;
      owner.claim(glass_owner::View::ALERT, rank);
    }
    if (!owner.on(glass_owner::View::ALERT)) return;
    if (other && was_shown && shown_) owner.changed(glass_owner::View::ALERT);
    f = front();
    if (f && (other || !shown_)) reveal(now);
  }
  glass_owner::Rank rank_ = glass_owner::Rank::ALERT;

  void reveal(uint32_t now) {
    if (!shown_) {
      shown_ = true;
      glass.reveal(true);
    }
    Entry *f = front();
    if (!f || f->seen) return;
    f->seen = true;
    if (f->alert.flash) flash(now);
  }

  // Every alert the ask is for ends for `reason`, the card takes the next one, and with none left it goes.
  void end(const Ask &ask, const char *reason) {
    if (!up()) return;
    const uint32_t had = front()->number();
    std::vector<Entry> ended;
    for (size_t i = 0; i < list_.size();) {
      if (!asked(ask, list_[i])) { ++i; continue; }
      ended.push_back(std::move(list_[i]));
      list_.erase(list_.begin() + i);
    }
    if (ended.empty()) return;
    for (const auto &e : ended) {
      char line[160];
      std::snprintf(line, sizeof(line), "dismissed: %s \"%s\"", reason, e.alert.title.c_str());
      glass.say(line);
      glass.gone(e.alert);
    }
    glass.stir();
    const uint32_t now = glass.now();
    if (up()) {
      pile();
      on_card(had, now, false);
      wait(now);
    } else {
      glass.clear();
      waits_.stop(END);
      waits_.stop(BLINK);
      blinking_ = false;
      if (shown_) {
        shown_ = false;
        glass.reveal(false);
        glass.light(static_cast<int>(screen_settings::current.brightness), END_FADE_MS);
      }
      glass_owner::the().release(glass_owner::View::ALERT);
    }
    for (const auto &e : ended) report(e, reason);
  }

  // The soonest end among the alerts, on the one timer beside the blinks.
  void wait(uint32_t now) {
    waits_.stop(END);
    int32_t soonest = -1;
    for (const auto &e : list_) {
      if (!e.timed) continue;
      const int32_t left = static_cast<int32_t>(e.until - now) > 0 ? static_cast<int32_t>(e.until - now) : 0;
      if (soonest < 0 || left < soonest) soonest = left;
    }
    if (soonest >= 0) waits_.set(END, static_cast<uint32_t>(soonest), now);
    waits_.ask(now, glass.later);
  }

  // One half of a blink, and the wait for the next; after the last one the light stays as it is, lit.
  void blink(uint32_t now) {
    const bool dark = step_ % 2 == 0;
    glass.light(dark ? 0 : static_cast<int>(screen_settings::current.brightness), BLINK_FADE_MS);
    ++step_;
    if (step_ < blinks * 2) waits_.set(BLINK, dark ? BLINK_DARK_MS : BLINK_LIT_MS, now);
    else blinking_ = false;
  }
  // The blinks end halfway: another alert is on the card, or another view on the glass. Never in the dark.
  void blink_off() {
    if (!blinking_) return;
    blinking_ = false;
    waits_.stop(BLINK);
    glass.light(static_cast<int>(screen_settings::current.brightness), END_FADE_MS);
  }
};

// The screen's one alert.
inline Life &the() {
  static Life one;
  return one;
}

}  // namespace alert_life
