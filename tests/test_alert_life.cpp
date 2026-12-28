// An alert's life, run: every rule of components/smart_display/alert_life.h on a glass that writes down what it was
// told, in order, with a clock the test moves. The standby and the glass's owner it meets are real ones
// (screen_standby.h, glass_owner.h), bound to it the way packages/core.yaml binds them.
#include "screen_text_en.h"
#define THEME_TEST
#include "components/smart_display/alert_life.h"
#include "components/smart_display/screen_standby.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using alert_life::Life;
using glass_owner::View;
using screen_standby::Standby;

static uint32_t now_ms = 1000;
static std::vector<std::string> trail;  // what the glass was told, in order
static std::vector<std::string> log_lines;
static bool alert_timer = false, standby_timer = false;
static uint32_t alert_at = 0, standby_at = 0;
static Life a;     // the alert of the case that runs
static Standby s;  // and the standby it meets
static int rests = 0;  // how often the glass was asked to take no touch for a moment

static void told(const std::string &what) { trail.push_back(what); }
static bool has(const std::string &what) {
  for (const auto &line : trail) if (line == what) return true;
  return false;
}
static int count(const std::string &what) {
  int n = 0;
  for (const auto &line : trail) n += line == what;
  return n;
}
static int place(const std::string &what) {
  for (size_t i = 0; i < trail.size(); ++i) if (trail[i] == what) return static_cast<int>(i);
  return -1;
}
static bool logged(const std::string &line) {
  for (const auto &l : log_lines) if (l == line) return true;
  return false;
}

static screen_alert::Alert alert(const std::string &title, int timeout = 0, bool flash = false, const std::string &button2 = "") {
  screen_alert::Alert made;
  made.title = title;
  made.button = "OK";
  made.button2 = button2;
  made.timeout_seconds = timeout;
  made.flash = flash;
  return made;
}

// A lit screen with nothing on it, brightness 80, a standby level of 20, and the two bound as the core binds them.
static void fresh() {
  now_ms = 1000;
  trail.clear();
  log_lines.clear();
  alert_timer = standby_timer = false;
  screen_settings::current = {};
  screen_settings::current.brightness = 80;
  screen_power::saving = screen_power::touching = screen_power::settling = screen_power::was_tap = false;
  screen_power::freeze = nullptr;
  screen_power::later = [](uint32_t ms) { s.power_wait(ms, now_ms); };
  screen_power::dark = []() { return false; };
  screen_power::wake = nullptr;
  a = Life{};
  s = Standby{};
  s.touch(now_ms);
  glass_owner::the() = {};
  glass_owner::the().turn[static_cast<int>(View::ALERT)] = [](bool on) { a.turn(on); };
  glass_owner::the().came = [](uint32_t) { ++rests; };
  rests = 0;
  a.glass.arrived = []() { told("arrived"); };
  a.glass.prepare = [](const screen_alert::Alert &card) { told("prepare " + card.title); };
  a.glass.fill = [](const screen_alert::Alert &card) { told("fill " + card.title); };
  a.glass.reveal = [](bool shown) { told(shown ? "card comes" : "card goes"); };
  a.glass.cover = []() { told("card covered"); };
  a.glass.clear = []() { told("clear"); };
  a.glass.picture = [](const std::string &url) { told("picture " + url); };
  a.glass.now = []() { return now_ms; };
  a.glass.wake = []() { told("wake"); s.wake_from("an alert", screen_standby::Wake::EVENT, now_ms); };
  a.glass.stir = []() { s.stir(now_ms); };
  a.glass.light = [](int to, int ms) { told("light " + std::to_string(to) + " in " + std::to_string(ms)); };
  a.glass.report = [](const char *action, const std::string &title) { told(std::string("report ") + action + " " + title); };
  a.glass.later = [](uint32_t ms) { alert_timer = true; alert_at = now_ms + ms; };
  a.glass.say = [](const char *line) { log_lines.push_back(line); };
  s.glass.owned = []() -> uint8_t { return a.up() ? screen_standby::ALERT : 0; };
  s.glass.standby_level = []() { return 20; };
  s.glass.light = [](int to, int ms) { told("light " + std::to_string(to) + " in " + std::to_string(ms)); };
  s.glass.alert_close = []() { a.dismiss_all("remote"); };
  s.glass.close_cards = []() { told("cards close"); };
  s.glass.apply = []() { told("standby shows"); s.show(); };
  s.glass.later = [](uint32_t ms) { standby_timer = true; standby_at = now_ms + ms; };
}

// The clock moves on, and each module's timer fires on its way as its script would.
static void to(uint32_t when) {
  for (;;) {
    const bool alert_due = alert_timer && static_cast<int32_t>(when - alert_at) >= 0;
    const bool standby_due = standby_timer && static_cast<int32_t>(when - standby_at) >= 0;
    if (!alert_due && !standby_due) break;
    if (alert_due && (!standby_due || static_cast<int32_t>(alert_at - standby_at) <= 0)) {
      now_ms = alert_at;
      alert_timer = false;
      a.due(now_ms);
    } else {
      now_ms = standby_at;
      standby_timer = false;
      s.due(now_ms);
    }
  }
  now_ms = when;
}
static void after(uint32_t ms) { to(now_ms + ms); }

static void it_shows() {
  fresh();
  a.show(alert("Washing done"), now_ms);
  assert(a.up() && a.title() == "Washing done");
  // The plugins hear it, the screen wakes, the card is made before it is filled, and it comes. What is open on a lit
  // screen stays open under it.
  assert((trail == std::vector<std::string>{"arrived", "wake", "prepare Washing done", "fill Washing done", "card comes"}));
  assert(rests == 1 && glass_owner::the().on(View::ALERT));
  assert(logged("show \"Washing done\" timeout=0 flash=0 buttons=1"));
  // Without a time it stays until someone ends it.
  trail.clear();
  after(24 * 3600 * 1000);
  assert(a.up() && trail.empty());

  // A plugin hears that an alert is about to show before one stands.
  fresh();
  a.glass.arrived = []() { told(a.up() ? "arrived up" : "arrived before"); };
  a.glass.fill = [](const screen_alert::Alert &) { told(a.up() ? "filled up" : "filled before"); };
  a.show(alert("Door"), now_ms);
  assert(has("arrived before") && has("filled up"));

  // Two buttons, a colour: the log and what a change of look asks.
  fresh();
  auto choice = alert("Call from the gate", 0, false, "Decline");
  choice.color = 0xFFE1C6;
  a.show(choice, now_ms);
  assert(logged("show \"Call from the gate\" timeout=0 flash=0 buttons=2") && a.color() == 0xFFE1C6);
}

static void it_ends_for_a_reason() {
  for (const char *reason : {"ok", "button2", "remote"}) {
    fresh();
    a.show(alert("Washing done"), now_ms);
    after(5000);
    trail.clear();
    a.dismiss(reason);
    assert(!a.up());
    // What hung on the card goes, the card goes, the light is back at its brightness, and Home Assistant hears why.
    assert((trail == std::vector<std::string>{"clear", "card goes", "light 80 in 80", std::string("report ") + reason + " Washing done"}));
    assert(logged(std::string("dismissed: ") + reason + " \"Washing done\""));
    assert(!glass_owner::the().any());
    // The standby time counts from the ending.
    assert(s.since_touch(now_ms) == 0);
    // Once: a second ending of the same alert is nothing.
    trail.clear();
    a.dismiss(reason);
    assert(trail.empty());
  }
  // Nothing up, nothing to end.
  fresh();
  a.dismiss("ok");
  assert(trail.empty() && log_lines.empty());
}

static void its_time_runs_out() {
  fresh();
  a.show(alert("Oven", 30), now_ms);
  after(29999);
  assert(a.up());
  after(1);
  assert(!a.up() && has("report timeout Oven") && logged("dismissed: timeout \"Oven\""));

  // Ended by a finger first: the time that was running closes nothing later, not even the next alert.
  fresh();
  a.show(alert("Oven", 30), now_ms);
  after(10000);
  a.dismiss("ok");
  a.show(alert("Dryer"), now_ms);
  after(60000);
  assert(a.up() && a.title() == "Dryer");
}

static void the_same_news_replaces_itself() {
  fresh();
  a.show(alert("Oven", 30), now_ms);
  after(10000);
  trail.clear();
  a.show(alert("Oven", 20), now_ms);
  // The one that stood reports "replaced", before the new card is made, and its time is gone.
  assert(count("report replaced Oven") == 1 && place("report replaced Oven") < place("prepare Oven") && a.count() == 1);
  after(19999);
  assert(a.up());
  after(1);
  assert(!a.up() && count("report timeout Oven") == 1);
}

static void another_alert_waits() {
  // The washing machine, then the dryer: the newest is on the card, and the first is there again after it.
  fresh();
  a.show(alert("Washing done"), now_ms);
  after(5000);
  trail.clear();
  rests = 0;
  a.show(alert("Dryer done"), now_ms);
  assert(a.count() == 2 && a.title() == "Dryer done");
  // In place, on the card that is there: it does not go and come, nobody hears of an ending, and a finger that was on
  // its way to the first one's OK lands on nothing.
  assert((trail == std::vector<std::string>{"arrived", "wake", "prepare Dryer done", "fill Dryer done"}) && rests == 1);
  trail.clear();
  a.dismiss("ok");
  assert((trail == std::vector<std::string>{"prepare Washing done", "fill Washing done", "report ok Dryer done"}));
  assert(a.up() && a.title() == "Washing done" && rests == 2);
  trail.clear();
  a.dismiss("ok");
  assert(!a.up() && has("card goes") && has("report ok Washing done"));

  // One that waits runs out of time there: it reports its own end, and the card in front of it does not move.
  fresh();
  a.show(alert("Oven", 30), now_ms);
  after(10000);
  a.show(alert("Dryer done"), now_ms);
  trail.clear();
  after(19999);
  assert(a.count() == 2);
  after(1);
  assert((trail == std::vector<std::string>{"report timeout Oven"}) && a.title() == "Dryer done");
  // The one in front runs out: the next one is there, with the rest of its own time.
  fresh();
  a.show(alert("Oven", 60), now_ms);
  a.show(alert("Door", 10), now_ms);
  after(10000);
  assert(a.title() == "Oven" && has("report timeout Door"));
  after(49999);
  assert(a.up());
  after(1);
  assert(!a.up());
  // A new alert without a time stays, however much time the one before it had left.
  fresh();
  a.show(alert("Oven", 30), now_ms);
  a.show(alert("Dryer"), now_ms);
  after(3600 * 1000);
  assert(a.up() && a.title() == "Dryer" && a.count() == 1);

  // No more than MOST: the oldest goes, and says so.
  fresh();
  for (size_t i = 0; i <= alert_life::MOST; ++i) a.show(alert("News " + std::to_string(i)), now_ms);
  assert(a.count() == alert_life::MOST && count("report replaced News 0") == 1 && count("report replaced News 1") == 0);
  assert(a.title() == "News " + std::to_string(alert_life::MOST));

  // dismiss_alert names none: they all end, each with its own title.
  trail.clear();
  a.dismiss("remote");
  assert(!a.up() && count("card goes") == 1);
  for (size_t i = 1; i <= alert_life::MOST; ++i) assert(count("report remote News " + std::to_string(i)) == 1);
}

static void one_title_ends() {
  fresh();
  a.show(alert("Washing done"), now_ms);
  a.show(alert("Dryer done"), now_ms);
  trail.clear();
  // Clicked away on another screen: here it waits behind the dryer's, which stays.
  a.dismiss_titled("Washing done", false, "remote");
  assert((trail == std::vector<std::string>{"report remote Washing done"}) && a.count() == 1 && a.title() == "Dryer done");
  // A title no alert here has ends nothing.
  trail.clear();
  a.dismiss_titled("Washing done", false, "remote");
  assert(trail.empty() && a.up());
  // A title longer than the card keeps is the one the card cut short.
  fresh();
  auto cut = alert(screen_alert::clipped("The washing machine in the cellar is done", 20));
  a.show(cut, now_ms);
  a.dismiss_titled(" The washing machine in the cellar is done ", false, "remote");
  assert(!a.up());
}

static void a_doorbell_goes_first() {
  // A screen without live pictures shows a ring as an alert: it goes before the alert that stood, and before one that
  // comes while it stands.
  fresh();
  a.show(alert("Washing done"), now_ms);
  a.next_is_doorbell("Front door", now_ms);
  a.show(alert("Front door", 60), now_ms);
  assert(a.title() == "Front door" && a.count() == 2);
  trail.clear();
  a.show(alert("Dryer done", 0, true), now_ms);
  // The dryer waits whole: nothing of it is on the glass, and it does not blink under the ring.
  assert(a.title() == "Front door" && (trail == std::vector<std::string>{"arrived", "wake"}));
  // dismiss_alert is about the alerts: the ring stays.
  a.dismiss("remote");
  assert(a.count() == 1 && a.title() == "Front door");
  // Answered on another screen.
  a.show(alert("Washing done"), now_ms);
  trail.clear();
  a.dismiss_titled("", true, "remote");
  assert(a.count() == 1 && a.title() == "Washing done" && has("report remote Front door"));
  // Announced, but another alert comes first: the ring's title says which one is meant.
  fresh();
  a.next_is_doorbell("Front door", now_ms);
  a.show(alert("Washing done"), now_ms);
  a.show(alert("Front door"), now_ms);
  a.show(alert("Dryer done"), now_ms);
  assert(a.title() == "Front door");
  // An announcement nobody followed up is over.
  fresh();
  a.next_is_doorbell("Front door", now_ms);
  after(alert_life::ANNOUNCED_MS);
  a.show(alert("Front door"), now_ms);
  a.show(alert("Dryer done"), now_ms);
  assert(a.title() == "Dryer done");
  // It stands over a call, and gives the glass back to it: the alert behind it ranks under the call.
  fresh();
  static int call = 0;
  call = 0;
  auto &owner = glass_owner::the();
  owner.turn[static_cast<int>(View::CALL)] = [](bool on) { call += on ? 1 : -1; };
  a.show(alert("Washing done"), now_ms);
  assert(owner.claim(View::CALL) && has("card covered"));
  a.next_is_doorbell("Front door", now_ms);
  trail.clear();
  a.show(alert("Front door"), now_ms);
  assert(owner.on(View::ALERT) && call == -1 && has("card comes"));
  trail.clear();
  a.dismiss("ok");
  assert(owner.on(View::CALL) && call == 0 && has("card covered") && a.up() && a.title() == "Washing done");
  trail.clear();
  owner.release(View::CALL);
  assert((trail == std::vector<std::string>{"card comes"}));
}

static void it_makes_way() {
  auto &owner = glass_owner::the();
  // The alert stands, someone comes in and the alarm wants its code (the washing machine over a keypad, 2026-12-13).
  fresh();
  a.show(alert("Washing done"), now_ms);
  after(600 * 1000);
  trail.clear();
  assert(owner.claim(View::ALARM));
  assert((trail == std::vector<std::string>{"card covered"}) && a.up() && !owner.on(View::ALERT));
  // Nobody heard of an ending, and the screen stays lit.
  after(15000);
  s.tick(now_ms);
  assert(!s.in_standby() && count("report ok Washing done") == 0);
  trail.clear();
  owner.release(View::ALARM);
  assert((trail == std::vector<std::string>{"card comes"}) && a.title() == "Washing done");
  a.dismiss("ok");
  assert(!owner.any() && has("report ok Washing done"));

  // It comes while the keypad stands: the card waits, filled, and nothing blinks. It blinks once it is seen, once.
  fresh();
  owner.claim(View::ALARM);
  a.show(alert("Washing done", 0, true), now_ms);
  after(5000);
  assert(a.up() && !has("card comes") && count("light 0 in 60") == 0 && has("fill Washing done"));
  trail.clear();
  owner.release(View::ALARM);
  after(5000);
  assert(has("card comes") && count("light 0 in 60") == 4);
  owner.claim(View::ALARM);
  trail.clear();
  owner.release(View::ALARM);
  after(5000);
  assert(count("light 0 in 60") == 0);

  // Its time runs on under the keypad: what was over stays away.
  fresh();
  a.show(alert("Oven", 20), now_ms);
  after(5000);
  owner.claim(View::ALARM);
  trail.clear();
  after(15000);
  assert(!a.up() && has("report timeout Oven") && !has("card goes"));
  owner.release(View::ALARM);
  assert(!has("card comes") && !owner.any());

  // The alarm comes in the dark half of a blink: the light is back at once.
  fresh();
  a.show(alert("Door", 0, true), now_ms);
  after(100);
  trail.clear();
  owner.claim(View::ALARM);
  assert(place("light 80 in 80") == 0 && place("card covered") == 1);
  trail.clear();
  after(5000);
  assert(trail.empty());

  // A standby by hand ends them all, waiting or not.
  fresh();
  a.show(alert("Washing done"), now_ms);
  a.next_is_doorbell("Front door", now_ms);
  a.show(alert("Front door"), now_ms);
  s.standby_by_hand("Home Assistant's Sleep", now_ms);
  assert(!a.up() && s.in_standby() && has("report remote Washing done") && has("report remote Front door"));
}

static void its_picture() {
  fresh();
  static const char *camera = "";
  a.glass.take = [](screen_alert::Alert &card) { card.camera = camera; };
  camera = "camera.door";
  a.show(alert("Door"), now_ms);
  camera = "";
  a.show(alert("Washing done"), now_ms);
  trail.clear();
  // The link comes while its alert waits: kept, and there once the alert is on the card again.
  a.picture("camera.door", "http://picture");
  assert(trail.empty());
  static std::string seen;
  seen.clear();
  a.glass.prepare = [](const screen_alert::Alert &card) { seen = card.camera + " " + card.url; };
  a.dismiss("ok");
  assert(seen == "camera.door http://picture");
  // Its own number keeps the picture its own while it waits, and each ending says which picture may go.
  fresh();
  static std::vector<uint32_t> gone;
  gone.clear();
  a.glass.gone = [](const screen_alert::Alert &card) { gone.push_back(card.number); };
  a.show(alert("Door"), now_ms);
  a.show(alert("Gate"), now_ms);
  a.show(alert("Door"), now_ms);  // the first one again: that one's picture goes
  assert((gone == std::vector<uint32_t>{1}) && !a.stands(1) && a.stands(2) && a.stands(3));
  a.dismiss("ok");
  assert((gone == std::vector<uint32_t>{1, 3}) && a.stands(2));
  a.dismiss_titled("Gate", false, "remote");
  assert((gone == std::vector<uint32_t>{1, 3, 2}) && !a.up());
  // And at once for the one on the card.
  fresh();
  a.glass.take = [](screen_alert::Alert &card) { card.camera = "camera.door"; };
  a.show(alert("Door"), now_ms);
  a.picture("camera.garden", "http://other");
  a.picture("camera.door", "http://picture");
  assert(has("picture http://picture") && !has("picture http://other"));
}

static void it_flashes() {
  fresh();
  a.show(alert("Door", 0, true), now_ms);
  // Four blinks from the moment it arrives: dark for 140 ms, lit for 180, and it ends lit.
  std::vector<std::string> lights;
  std::vector<uint32_t> times;
  const size_t from = trail.size();
  const uint32_t start = now_ms;
  for (uint32_t t = 0; t <= 2000; t += 10) {
    const size_t before = trail.size();
    to(start + t);
    for (size_t i = before; i < trail.size(); ++i) {
      lights.push_back(trail[i]);
      times.push_back(t);
    }
  }
  (void) from;
  assert((lights == std::vector<std::string>{"light 80 in 60", "light 0 in 60", "light 80 in 60", "light 0 in 60",
                                             "light 80 in 60", "light 0 in 60", "light 80 in 60"}));
  assert((times == std::vector<uint32_t>{140, 320, 460, 640, 780, 960, 1100}));
  // The first dark came with the alert itself, after the wake's light.
  assert(place("card comes") < place("light 0 in 60") && place("light 0 in 60") < place("light 80 in 60"));
  assert(count("light 0 in 60") == 4 && count("light 80 in 60") == 4);

  // An ending in the dark half of a blink stops the blinks and brings the light back.
  fresh();
  a.show(alert("Door", 0, true), now_ms);
  after(100);
  trail.clear();
  a.dismiss("ok");
  assert(has("light 80 in 80"));
  trail.clear();
  after(5000);
  assert(trail.empty());

  // A board whose backlight never goes dark blinks nothing, and says so: the card is the signal.
  fresh();
  a.blinks = 0;
  a.show(alert("Door", 0, true), now_ms);
  after(5000);
  assert(count("light 0 in 60") == 0 && logged("no backlight blinks on this board") && a.up());

  // A flash and a time together: both run, on the one timer.
  fresh();
  a.show(alert("Door", 2, true), now_ms);
  after(1999);
  assert(a.up() && count("light 0 in 60") == 4);
  after(1);
  assert(!a.up());
}

static void the_screens_own_alert_tells_nobody() {
  fresh();
  a.own_next();
  a.show(alert("No answer from Home Assistant"), now_ms);
  a.dismiss("ok");
  assert(!a.up() && count("report ok No answer from Home Assistant") == 0);
  // Only that one: the next alert is Home Assistant's again.
  a.show(alert("Door"), now_ms);
  a.dismiss("ok");
  assert(has("report ok Door"));
  // Behind an alert of Home Assistant, or replaced by its own news, it still reports nothing.
  fresh();
  a.own_next();
  a.show(alert("No answer from Home Assistant"), now_ms);
  a.show(alert("Door"), now_ms);
  a.own_next();
  a.show(alert("No answer from Home Assistant"), now_ms);
  for (const auto &line : trail) assert(line.rfind("report", 0) != 0);
}

static void it_meets_the_standby() {
  // An alert lights a screen in standby, a standby by hand too, and ends its hold.
  fresh();
  s.standby_by_hand("Home Assistant's Sleep", now_ms);
  assert(s.in_standby() && s.by_hand());
  after(5000);
  a.show(alert("Door"), now_ms);
  assert(!s.in_standby() && !s.by_hand());

  // It holds the screen lit for as long as it is up, however long the standby time is over.
  after(3600 * 1000);
  s.tick(now_ms);
  assert(!s.in_standby());
  // It ends: the standby time counts from there.
  a.dismiss("ok");
  after(599 * 1000);
  s.tick(now_ms);
  assert(!s.in_standby());
  after(2000);
  s.tick(now_ms);
  assert(s.in_standby());

  // A standby by hand closes an alert that is up, as closed from Home Assistant, and then goes to standby: the light
  // that came back for the ending goes down to the standby's level right after.
  fresh();
  a.show(alert("Washing done"), now_ms);
  after(3000);
  trail.clear();
  s.standby_by_hand("Home Assistant's Sleep", now_ms);
  assert(!a.up() && s.in_standby());
  assert(has("report remote Washing done"));
  assert(place("light 80 in 80") >= 0 && place("light 80 in 80") < place("standby shows"));

  // The home key held under an alert is refused: the lift is a tap home.
  fresh();
  a.show(alert("Washing done"), now_ms);
  assert(!s.hold_home(now_ms) && a.up() && !s.in_standby());
}

int main() {
  it_shows();
  it_ends_for_a_reason();
  its_time_runs_out();
  the_same_news_replaces_itself();
  another_alert_waits();
  one_title_ends();
  a_doorbell_goes_first();
  it_makes_way();
  its_picture();
  it_flashes();
  the_screens_own_alert_tells_nobody();
  it_meets_the_standby();
  std::puts("alert_life ok");
}
