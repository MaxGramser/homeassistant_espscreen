// The one way a finger's change shows before Home Assistant confirms it (docs/OPTIMISTIC.md).
#include "components/smart_display/optimistic.h"
#include <cassert>

using namespace optimistic;

static_assert(NO_RESPONSE == 10000 && REST == 3000 && SLOW_SHOW == 1000, "docs/OPTIMISTIC.md, \"The wait\" names these");

// A choice tapped, as wish() does it (it sends at once with a tick).
static void tap(Wish &w, const char *entity, Field field, const std::string &shown, const std::string &value, uint32_t now) {
  want(w, entity, entity, field, shown, value, now);
}

// A level: a brightness, a speed, a volume. Its device moves there and says so on the way.
static void level(Wish &w, Field field, const std::string &shown, const std::string &value, uint32_t now) {
  want(w, "light.desk", "light.desk", field, shown, value, now);
  assert(tick(w, now) == Outcome::SEND);
}

static void levels() {
  // A lamp over Zigbee as it was measured (2026-12-23): told 250 it says 250, then 234, then 250. The level stands where
  // the finger left it through all of it, and is let go three seconds after the last word.
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "135", "250", 0);
    assert(report(w, "250", 160) == Outcome::KEEP && report(w, "234", 1700) == Outcome::KEEP &&
           report(w, "250", 2200) == Outcome::KEEP);
    assert(!slow(w, 1500));
    assert(tick(w, 2200 + REST - 1) == Outcome::KEEP && w.want == "250");
    assert(tick(w, 2200 + REST) == Outcome::DONE && !w.live());
  }
  // A lamp that dims for twenty seconds; one that comes to rest elsewhere shows where that is, without a word.
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "10", "250", 0);
    for (int i = 1; i <= 20; ++i) {
      assert(report(w, std::to_string(10 + i * 10), i * 1000) == Outcome::KEEP);
      assert(tick(w, i * 1000 + 900) == Outcome::KEEP && !slow(w, i * 1000 + 900));
    }
    assert(tick(w, 20000 + REST) == Outcome::REVERT && w.before == "210" && !w.silent && !w.refused);
  }
  // Nothing heard: it breathes after a second, and after ten the last known level comes back with "No response".
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "135", "250", 0);
    assert(report(w, "135", 400) == Outcome::KEEP);  // from before the finger
    assert(slow(w, 1000) && tick(w, NO_RESPONSE - 1) == Outcome::KEEP);
    assert(tick(w, NO_RESPONSE) == Outcome::REVERT && w.silent && w.before == "135");
  }
  // Let go where it already was: no report comes, and that is no silence.
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "250", "250", 0);
    assert(!slow(w, 5000) && tick(w, NO_RESPONSE) == Outcome::DONE);
    level(w, Field::PERCENTAGE, "66", "60", 0);  // a fan of three speeds, already at the nearest
    assert(!slow(w, 5000) && tick(w, NO_RESPONSE) == Outcome::REVERT && !w.silent && w.before == "66");
  }
  // Dragged again on the way: the newer one goes out at once and stands, whatever is still said of the first.
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "135", "250", 0);
    report(w, "250", 200);
    level(w, Field::BRIGHTNESS, "250", "40", 600);
    assert(w.sent == "40" && w.before == "250" && !w.moved_at);
    assert(report(w, "234", 1700) == Outcome::KEEP && report(w, "40", 1900) == Outcome::KEEP);
    assert(tick(w, 1900 + REST) == Outcome::DONE);
  }
  // Switched off by someone else on the way: that shows at once. A drag from off starts from off.
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "135", "250", 0);
    report(w, "180", 300);
    assert(report(w, "0", 900) == Outcome::CORRECTED && !w.live());
    level(w, Field::BRIGHTNESS, "0", "250", 2000);
    assert(report(w, "0", 2100) == Outcome::KEEP && report(w, "250", 2200) == Outcome::KEEP);
    assert(report(w, "", 2300) == Outcome::CORRECTED);  // unavailable
  }
  // A refusal puts it back at once.
  {
    Wish w;
    level(w, Field::VOLUME, "20", "60", 0);
    assert(answer(w, false, 300) == Outcome::REVERT && w.refused && w.before == "20");
  }
  // A lamp that never stands still is let go after a minute.
  {
    Wish w;
    level(w, Field::BRIGHTNESS, "10", "250", 0);
    uint32_t now = 0;
    while (w.live()) {
      now += 1000;
      report(w, std::to_string(20 + now / 1000 % 7), now);
      tick(w, now);
    }
    assert(now == LEVEL_CAP);
  }
  // A preset shows what the lamp made of it, and stays on guard for the rest of the fade.
  {
    Wish w;
    level(w, Field::PRESET, "30|k4000", "80|k2700", 0);
    assert(report(w, "81|k2702", 200) == Outcome::THERE && report(w, "60|k3100", 900) == Outcome::KEEP);
    assert(report(w, "81|k2702", 1500) == Outcome::THERE && tick(w, 1500 + REST) == Outcome::DONE);
  }
  assert(near(Field::HUE, "358", "2") && !near(Field::HUE, "300", "2") && near(Field::PRESET, "60|h280,41", "61|h284,40"));
  assert(!near(Field::PRESET, "60|h280,41", "60|k2700") && !near(Field::BRIGHTNESS, "0", "3") && near(Field::MUTED, "1", "1"));
  // Two words for one thing: the one a finger said last stands. A lamp switched off is not held at its brightness.
  {
    Pool<3> pool;
    Wish &w = pool.slot("light.desk", Field::BRIGHTNESS);
    level(w, Field::BRIGHTNESS, "135", "250", 0);
    pool.slot("light.other", Field::ON_OFF);
    assert(w.live());
    pool.slot("light.desk", Field::KELVIN);
    assert(w.live());
    pool.slot("light.desk", Field::ON_OFF);
    assert(!w.live());
  }
}

// What a device is told and says itself where it is with: a lock, a robot, a timer, a player's next track.
static void commands() {
  const auto out = [](Wish &w, Field f, const char *was, const char *want_, uint32_t now) {
    tap(w, "x.y", f, was, want_, now);
    assert(tick(w, now) == Outcome::SEND);
    sent(w, true);
  };
  // A lock: "unlocking" ends in its own report, or in "No response" when it never moved, also after "it worked".
  {
    Wish w;
    out(w, Field::LOCK, "locked", "unlocking", 1);
    assert(answer(w, true, 400) == Outcome::KEEP && report(w, "locked", 500) == Outcome::KEEP);
    assert(tick(w, NO_RESPONSE) == Outcome::KEEP && tick(w, NO_RESPONSE + 1) == Outcome::REVERT && w.silent && w.before == "locked");
    out(w, Field::LOCK, "locked", "unlocking", 1);
    assert(report(w, "unlocked", 900) == Outcome::CORRECTED);
    out(w, Field::LOCK, "locked", "unlocking", 1);
    assert(report(w, "jammed", 900) == Outcome::CORRECTED);
    // A latch that opened and shut may be over before it is told of: quietly back, but not without any answer.
    out(w, Field::LOCK, "locked", "opening", 1);
    answer(w, true, 300);
    assert(tick(w, QUIET_END) == Outcome::KEEP && tick(w, QUIET_END + 1) == Outcome::REVERT && !w.silent);
    out(w, Field::LOCK, "locked", "opening", 1);
    assert(tick(w, QUIET_END + 1) == Outcome::KEEP && tick(w, NO_RESPONSE + 1) == Outcome::REVERT && w.silent);
  }
  // A robot sent home cleans on for a while, stops, turns and drives: it has a minute once Home Assistant passed it on.
  {
    Wish w;
    out(w, Field::ROBOT, "cleaning", "returning", 1);
    assert(slow(w, 1200));
    answer(w, true, 1300);
    assert(!slow(w, 1400));
    for (const char *on_the_way : {"cleaning", "paused", "idle"}) assert(report(w, on_the_way, 9000) == Outcome::KEEP);
    assert(tick(w, 29000) == Outcome::KEEP && report(w, "returning", 29000) == Outcome::DONE);
    out(w, Field::ROBOT, "cleaning", "returning", 1);
    assert(report(w, "docked", 9000) == Outcome::CORRECTED);
    out(w, Field::ROBOT, "cleaning", "returning", 1);
    assert(tick(w, NO_RESPONSE + 1) == Outcome::REVERT && w.silent);  // Home Assistant gave no answer
    // A start has the same minute; cleaning is what it means, also right after it was called back.
    out(w, Field::ROBOT, "docked", "starting", 1);
    answer(w, true, 300);
    assert(report(w, "docked", 20000) == Outcome::KEEP && report(w, "cleaning", 29000) == Outcome::DONE);
    out(w, Field::ROBOT, "cleaning", "starting", 1);
    assert(report(w, "cleaning", 200) == Outcome::DONE);
    out(w, Field::ROBOT, "docked", "starting", 1);
    tap(w, "x.y", Field::ROBOT, "starting", "returning", 100);
    assert(report(w, "cleaning", 200) == Outcome::KEEP && tick(w, 300) == Outcome::SEND && w.sent == "returning");
    // Paused and then sent home before the robot said it paused.
    out(w, Field::ROBOT, "cleaning", "paused", 1);
    tap(w, "x.y", Field::ROBOT, "paused", "returning", 200);
    assert(answer(w, true, 300) == Outcome::KEEP && tick(w, 300) == Outcome::SEND);
    assert(report(w, "cleaning", 400) == Outcome::KEEP && report(w, "paused", 500) == Outcome::KEEP);
    answer(w, true, 600);
    assert(tick(w, 300 + ROBOT_PATIENCE) == Outcome::REVERT && w.before == "paused");
    out(w, Field::ROBOT, "cleaning", "idle", 1);
    assert(report(w, "cleaning", 400) == Outcome::KEEP && report(w, "paused", 500) == Outcome::CORRECTED);
  }
  // Three taps on next are three actions, and three tracks to come by; the second it began may wander.
  {
    Wish w;
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 1);
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 200);
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 400);
    assert(w.tracks == 3);
    assert(report(w, "One|A|X|1002", 500) == Outcome::KEEP && report(w, "", 600) == Outcome::KEEP && !w.moved_at);
    assert(report(w, "Two|A|X|1100", 700) == Outcome::KEEP && report(w, "Three|A|X|1101", 900) == Outcome::KEEP);
    assert(report(w, "Four|A|X|1102", 1100) == Outcome::DONE);
    // A player that tells only of the last.
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 1);
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 200);
    report(w, "Three|A|X|1101", 900);
    assert(tick(w, 900 + TRACK_REST - 1) == Outcome::KEEP && tick(w, 900 + TRACK_REST) == Outcome::REVERT && !w.silent);
    // The same track from its start is another one; the last of a list has none, which "it worked" does not say.
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 1);
    assert(report(w, "One|A|X|1090", 500) == Outcome::DONE);
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 1);
    answer(w, true, 200);
    assert(tick(w, QUIET_END + 1) == Outcome::REVERT && !w.silent);
    out(w, Field::TRACK, "One|A|X|1000", SKIP, 1);
    assert(tick(w, NO_RESPONSE + 1) == Outcome::REVERT && w.silent);
  }
  // A range tells its two ends one after the other.
  {
    Wish w;
    out(w, Field::RANGE, "20|24", "21|25", 1);
    assert(report(w, "21|24", 300) == Outcome::KEEP && report(w, "21|25", 400) == Outcome::DONE);
    out(w, Field::RANGE, "20|24", "21|25", 1);
    assert(report(w, "19|24", 300) == Outcome::CORRECTED);
  }
}

int main() {
  // A tap: the wish shows at once and goes out at once; Home Assistant's report of it ends it.
  {
    Wish w;
    want(w, "media_player.kitchen", "media_player.kitchen", Field::PLAYING, "1", "0", 1000);
    assert(w.live() && w.before == "1" && w.want == "0");
    assert(tick(w, 1000) == Outcome::SEND && w.phase == Phase::SENT && w.sent == "0");
    // A message from before the tap still says playing: the pause stays in front.
    assert(report(w, "1", 1) == Outcome::KEEP && w.live());
    assert(report(w, "0", 1) == Outcome::DONE && !w.live());
  }
  // A burst while the first is on its way: only the last wish goes out, once Home Assistant took the first, and nothing
  // when the burst ends on what was sent.
  {
    Wish w;
    tap(w, "light.desk", Field::ON_OFF, "off", "on", 0);
    assert(tick(w, 0) == Outcome::SEND);
    tap(w, "light.desk", Field::ON_OFF, "on", "off", 50);
    tap(w, "light.desk", Field::ON_OFF, "off", "on", 90);
    tap(w, "light.desk", Field::ON_OFF, "on", "off", 130);
    assert(w.queued() && w.want == "off" && w.sent == "on");
    assert(tick(w, 200) == Outcome::KEEP);  // waits for the answer, never a second action meanwhile
    assert(answer(w, true, 300) == Outcome::KEEP && w.phase == Phase::READY && w.before == "on");
    assert(tick(w, 300) == Outcome::SEND && w.sent == "off");
    assert(report(w, "on", 1) == Outcome::KEEP);  // the first action's own report: what the second starts from
    assert(report(w, "off", 1) == Outcome::DONE);
    Wish v;
    tap(v, "light.desk", Field::ON_OFF, "off", "on", 0);
    tick(v, 0);
    tap(v, "light.desk", Field::ON_OFF, "on", "off", 40);
    tap(v, "light.desk", Field::ON_OFF, "off", "on", 80);
    assert(!v.queued());
    assert(answer(v, true, 300) == Outcome::KEEP && v.phase == Phase::SENT);  // nothing newer
    assert(report(v, "on", 1) == Outcome::DONE);
    // Home Assistant's report of the first ends the wait as its answer does.
    Wish r;
    tap(r, "light.desk", Field::ON_OFF, "off", "on", 0);
    tick(r, 0);
    tap(r, "light.desk", Field::ON_OFF, "on", "off", 40);
    assert(report(r, "on", 1) == Outcome::KEEP && r.phase == Phase::READY);
    assert(tick(r, 60) == Outcome::SEND && r.sent == "off");
  }
  // A step (-/+) waits for the finger to rest: 16 to 20 is one call.
  {
    Wish w;
    for (int i = 0; i < 4; ++i)
      want(w, "climate.hall", "climate.hall", Field::HVAC_MODE, w.live() ? w.want : "16", std::to_string(17 + i), i * 100, 700);
    assert(tick(w, 300 + 699) == Outcome::KEEP);
    assert(tick(w, 300 + 700) == Outcome::SEND && w.sent == "20" && w.before == "16");
  }
  // Two steps that end where they began before the quiet is over: nothing goes out.
  {
    Wish w;
    want(w, "light.desk", "light.desk", Field::ON_OFF, "off", "on", 0, 700);
    want(w, "light.desk", "light.desk", Field::ON_OFF, "on", "off", 80, 700);
    assert(tick(w, 800) == Outcome::DROP && !w.live());
  }
  // Another value before the action went out is someone else's change: the wish goes out from there, and nothing
  // goes out when that already is the wish.
  {
    Wish w;
    want(w, "select.scene", "select.scene", Field::OPTION, "Day", "Night", 0, 700);
    assert(report(w, "Night", 1) == Outcome::KEEP && w.before == "Night");
    assert(tick(w, 700) == Outcome::DROP);
  }
  // Home Assistant decides: another value than the wish (a fan that took the nearest speed, a mode it refused to keep)
  // ends the wish and shows.
  {
    Wish w;
    tap(w, "climate.hall", Field::HVAC_MODE, "heat", "heat_cool", 0);
    tick(w, 0);
    assert(report(w, "cool", 1) == Outcome::CORRECTED && !w.live());
  }
  // A refusal puts the old value back at once and says so, also over a newer wish.
  {
    Wish w;
    tap(w, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(w, 0);
    assert(answer(w, false, 500) == Outcome::REVERT && w.refused && !w.live() && w.before == "off");
    Wish q;
    tap(q, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(q, 0);
    tap(q, "switch.pump", Field::ON_OFF, "on", "off", 100);
    assert(answer(q, false, 500) == Outcome::REVERT && q.before == "off");
  }
  // "It worked" without a change, or no word at all: after ten seconds the old value comes back and the tile says so.
  for (bool answered : {true, false}) {
    Wish w;
    tap(w, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(w, 0);
    if (answered) answer(w, true, 600);
    assert(tick(w, NO_RESPONSE - 1) == Outcome::KEEP);
    assert(tick(w, NO_RESPONSE) == Outcome::REVERT && w.silent && !w.refused && !w.live() && w.before == "off");
  }
  // A Hue room (#159): tapped off, its lamps report at once and the manager sends the room again with its old "on";
  // the room reporting itself off seconds later is the answer.
  {
    Wish w;
    tap(w, "light.room", Field::ON_OFF, "on", "off", 0);
    tick(w, 0);
    assert(report(w, "on", 1) == Outcome::KEEP);
    answer(w, true, 260);
    assert(tick(w, 3000) == Outcome::KEEP);
    assert(report(w, "on", 1) == Outcome::KEEP);
    assert(report(w, "off", 1) == Outcome::DONE);
    Wish v;
    tap(v, "light.room", Field::ON_OFF, "on", "off", 0);
    tick(v, 0);
    assert(report(v, "unavailable", 1) == Outcome::CORRECTED);
  }
  // Where no answer will come, a newer wish goes NEXT_UNWATCHED after the one before.
  {
    Wish w;
    tap(w, "light.desk", Field::ON_OFF, "off", "on", 0);
    tick(w, 0);
    sent(w, false);
    tap(w, "light.desk", Field::ON_OFF, "on", "off", 100);
    assert(tick(w, NEXT_UNWATCHED - 1) == Outcome::KEEP);
    assert(tick(w, NEXT_UNWATCHED) == Outcome::SEND && w.sent == "off" && w.before == "on");
  }
  // A slow device: a second after the action went out its tile shows that it waits, until the value comes.
  {
    Wish w;
    tap(w, "switch.slow", Field::ON_OFF, "off", "on", 0);
    assert(!slow(w, 5000));
    tick(w, 0);
    sent(w, true);
    assert(!slow(w, SLOW_SHOW - 1) && slow(w, SLOW_SHOW));
    answer(w, true, 4200);
    assert(slow(w, 4300));
    assert(report(w, "on", 1) == Outcome::DONE && !slow(w, 4300));
  }
  levels();
  commands();
  // The clock wraps around.
  {
    Wish w;
    want(w, "light.desk", "light.desk", Field::ON_OFF, "off", "on", 0xFFFFFF00u, 700);
    assert(tick(w, 0xFFFFFF00u + 699) == Outcome::KEEP);
    assert(tick(w, 0xFFFFFF00u + 700) == Outcome::SEND);
    assert(tick(w, 0xFFFFFF00u + 700 + NO_RESPONSE - 1) == Outcome::KEEP);
  }
  // Two lamps of one group are two wishes: a part (`item`) is part of what a wish is about.
  {
    Pool<3> pool;
    Wish &a = pool.slot("light.room", Field::LAMP_ON, "light.left");
    want(a, "light.room", "light.left", Field::LAMP_ON, "0", "1", 0, 0, "light.left");
    Wish &b = pool.slot("light.room", Field::LAMP_ON, "light.right");
    assert(&a != &b);
    want(b, "light.room", "light.right", Field::LAMP_ON, "0", "1", 0, 0, "light.right");
    assert(pool.find("light.room", Field::LAMP_ON, "light.left") == &a && pool.find("light.room", Field::LAMP_ON, "light.right") == &b);
    assert(!pool.find("light.room", Field::LAMP_ON));
  }
  // The pool: one wish per entity and field, a free slot next, the oldest given up when all are taken.
  {
    Pool<2> pool;
    Wish &a = pool.slot("light.a", Field::ON_OFF);
    want(a, "light.a", "light.a", Field::ON_OFF, "off", "on", 10);
    assert(&pool.slot("light.a", Field::ON_OFF) == &a);
    Wish &b = pool.slot("light.b", Field::ON_OFF);
    assert(&b != &a);
    want(b, "light.b", "light.b", Field::ON_OFF, "off", "on", 20);
    assert(pool.find("light.b", Field::ON_OFF) == &b && !pool.find("light.b", Field::OPTION));
    Wish &c = pool.slot("light.c", Field::ON_OFF);
    assert(&c == &a && !a.live());
    assert(pool.any());
  }
  return 0;
}
