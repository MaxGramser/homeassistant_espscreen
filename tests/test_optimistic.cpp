// The one way a finger's change shows before Home Assistant confirms it (docs/OPTIMISTIC.md).
#include "components/smart_display/optimistic.h"
#include "components/smart_display/light_colour_value.h"
#include <cassert>

using namespace optimistic;

// Home Assistant's frontend (ha-entity-toggle.ts) puts a toggle back two seconds after the call returned unchanged.
static_assert(TAP_HOLD == 2000, "TAP_HOLD is ha-entity-toggle.ts's two seconds");

// A choice tapped, as wish() does it (it sends at once with a tick).
static void tap(Wish &w, const char *entity, Field field, const std::string &shown, const std::string &value, uint32_t now) {
  want(w, entity, entity, field, shown, value, now);
}

int main() {
  // Preset and colour overlap: the older call owns only its non-overlapping part, even after the newer call settles.
  {
    Wish preset, colour;
    tap(preset, "light.desk", Field::PRESET, "50|h210,80", "71|k2700", 10);
    preset.key2 = "color_temp_kelvin"; preset.value2 = "2700";
    assert(tick(preset, 10) == Outcome::SEND);
    tap(colour, "light.desk", Field::COLOUR, "k2700", "h120,100", 20);
    supersede_colour(preset, colour);
    assert(preset.colour_superseded && paints(preset) && preset.key2.empty());
    assert(preset.comparable(preset.before) == "50|" && preset.comparable(preset.want) == "71|");
    assert(colour.before == "k2700" && colour.colour_prior == "h210,80");
    assert(tick(colour, 20) == Outcome::SEND);
    assert(report(colour, "h210,80") == Outcome::KEEP);
    assert(answer(preset, false, 30) == Outcome::REVERT);
    rebase_colour_refusal(preset, colour);
    assert(colour.before == "h210,80" && !colour.has_colour_prior);
    assert(answer(colour, false, 40) == Outcome::REVERT && colour.before == "h210,80");
  }
  {
    Wish colour, preset;
    tap(colour, "light.desk", Field::COLOUR, "h210,80", "h120,100", 10);
    assert(tick(colour, 10) == Outcome::SEND);
    tap(colour, "light.desk", Field::COLOUR, "h120,100", "h20,100", 15);
    assert(colour.queued());
    tap(preset, "light.desk", Field::PRESET, "50|h20,100", "71|k2700", 20);
    supersede_colour(colour, preset);
    assert(!paints(colour) && !colour.queued());
    assert(preset.before == "50|h120,100" && preset.colour_prior == "50|h210,80");
    assert(tick(preset, 20) == Outcome::SEND);
    assert(report(preset, "50|h210,80") == Outcome::KEEP);
    assert(answer(colour, false, 30) == Outcome::REVERT);
    rebase_colour_refusal(colour, preset);
    assert(preset.before == "50|h210,80");
    assert(answer(preset, false, 40) == Outcome::REVERT);
  }
  {
    Wish preset, colour;
    tap(preset, "light.desk", Field::PRESET, "50|h210,80", "71|k2700", 10);
    assert(tick(preset, 10) == Outcome::SEND);
    tap(preset, "light.desk", Field::PRESET, "71|k2700", "80|h20,80", 15);
    preset.key2 = "hs_color"; preset.value2 = "[20,80]";
    tap(colour, "light.desk", Field::COLOUR, "h20,80", "h120,100", 20);
    supersede_colour(preset, colour);
    assert(preset.queued() && preset.key2.empty() && preset.value2.empty());
    assert(colour.before == "k2700");
    assert(tick(colour, 20) == Outcome::SEND);
    assert(report(colour, "h120,100") == Outcome::DONE);
    assert(report(preset, "71|h120,100") == Outcome::KEEP);
    assert(tick(preset, 30) == Outcome::SEND);
    assert(preset.comparable(preset.sent) == "80|");
    assert(preset.colour_superseded);
    assert(report(preset, "80|h120,100") == Outcome::DONE);
  }
  {
    Wish preset, colour;
    tap(preset, "light.desk", Field::PRESET, "50|h210,80", "71|", 10);
    assert(tick(preset, 10) == Outcome::SEND);
    tap(colour, "light.other", Field::COLOUR, "h210,80", "h120,100", 20);
    supersede_colour(preset, colour);
    assert(!preset.colour_superseded);
    tap(colour, "light.desk", Field::COLOUR, "h210,80", "h120,100", 20);
    supersede_colour(preset, colour);
    assert(preset.colour_superseded && !colour.has_colour_prior && colour.before == "h210,80");
  }
  // A tap: the wish shows at once and goes out at once; Home Assistant's report of it ends it.
  {
    Wish w;
    want(w, "media_player.kitchen", "media_player.kitchen", Field::PLAYING, "1", "0", 1000);
    assert(w.live() && w.before == "1" && w.want == "0");
    assert(tick(w, 1000) == Outcome::SEND && w.phase == Phase::SENT && w.sent == "0");
    // A message from before the tap still says playing: the pause stays in front.
    assert(report(w, "1") == Outcome::KEEP && w.live());
    assert(report(w, "0") == Outcome::DONE && !w.live());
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
    assert(report(w, "on") == Outcome::KEEP);  // the first action's own report: what the second starts from
    assert(report(w, "off") == Outcome::DONE);
    Wish v;
    tap(v, "light.desk", Field::ON_OFF, "off", "on", 0);
    tick(v, 0);
    tap(v, "light.desk", Field::ON_OFF, "on", "off", 40);
    tap(v, "light.desk", Field::ON_OFF, "off", "on", 80);
    assert(!v.queued());
    assert(answer(v, true, 300) == Outcome::KEEP && v.phase == Phase::SENT);  // nothing newer: the hold starts
    assert(report(v, "on") == Outcome::DONE);
    // Home Assistant's report of the first ends the wait as its answer does.
    Wish r;
    tap(r, "light.desk", Field::ON_OFF, "off", "on", 0);
    tick(r, 0);
    tap(r, "light.desk", Field::ON_OFF, "on", "off", 40);
    assert(report(r, "on") == Outcome::KEEP && r.phase == Phase::READY);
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
    assert(report(w, "Night") == Outcome::KEEP && w.before == "Night");
    assert(tick(w, 700) == Outcome::DROP);
  }
  // Home Assistant decides: another value than the wish (a fan that took the nearest speed, a mode it refused to keep)
  // ends the wish and shows.
  {
    Wish w;
    tap(w, "climate.hall", Field::HVAC_MODE, "heat", "heat_cool", 0);
    tick(w, 0);
    assert(report(w, "cool") == Outcome::CORRECTED && !w.live());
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
  // "It worked" without a change: TAP_HOLD after the answer the old value comes back, as Home Assistant's toggle does.
  {
    Wish w;
    tap(w, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(w, 0);
    assert(answer(w, true, 600) == Outcome::KEEP);
    assert(tick(w, 600 + TAP_HOLD - 1) == Outcome::KEEP);
    assert(tick(w, 600 + TAP_HOLD) == Outcome::REVERT && !w.refused && w.phase == Phase::IDLE);
  }
  // A Hue room (#159): tapped off, its lamps report at once and the manager sends the room again with its old "on";
  // Home Assistant said "it worked" at 260. The tap's stand holds two seconds from there, and the room reporting itself
  // off a second later is the answer.
  {
    Wish w;
    tap(w, "light.room", Field::ON_OFF, "on", "off", 0);
    tick(w, 0);
    assert(report(w, "on") == Outcome::KEEP);
    answer(w, true, 260);
    assert(tick(w, 260 + TAP_HOLD - 1) == Outcome::KEEP);
    assert(report(w, "on") == Outcome::KEEP);
    assert(report(w, "off") == Outcome::DONE);
    Wish v;
    tap(v, "light.room", Field::ON_OFF, "on", "off", 0);
    tick(v, 0);
    assert(report(v, "unavailable") == Outcome::CORRECTED);
  }
  // No answer where none was asked for: back after HOLD_CAP; the eight-second verdict still finds it to say why.
  {
    Wish w;
    tap(w, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(w, 0);
    assert(tick(w, HOLD_CAP) == Outcome::REVERT && w.phase == Phase::LAPSED && !w.live());
    assert(unanswered(w) == Outcome::KEEP && w.phase == Phase::IDLE);
    assert(unanswered(w) == Outcome::DONE);
    Wish waiting;
    tap(waiting, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(waiting, 0);
    sent(waiting, true);
    assert(unanswered(waiting) == Outcome::REVERT && !waiting.live());
    Wish late;
    tap(late, "switch.pump", Field::ON_OFF, "off", "on", 0);
    tick(late, 0);
    tick(late, HOLD_CAP);
    assert(tick(late, LAPSED_KEEP) == Outcome::KEEP && late.phase == Phase::IDLE);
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
  // A slow device: Home Assistant was asked to answer, and the call takes four seconds. The wish waits for the answer
  // (as Home Assistant's toggle waits for its call), then the state; a second after it went out the tile says so.
  {
    Wish w;
    tap(w, "switch.slow", Field::ON_OFF, "off", "on", 0);
    assert(!slow(w, 5000));
    tick(w, 0);
    sent(w, true);
    assert(!slow(w, SLOW_SHOW - 1) && slow(w, SLOW_SHOW));
    assert(tick(w, HOLD_CAP) == Outcome::KEEP);
    answer(w, true, 4200);
    assert(report(w, "on") == Outcome::DONE && !slow(w, 4300));
    Wish never;
    tap(never, "switch.slow", Field::ON_OFF, "off", "on", 0);
    tick(never, 0);
    sent(never, true);
    assert(tick(never, WATCHED_CAP - 1) == Outcome::KEEP);
    assert(tick(never, WATCHED_CAP) == Outcome::REVERT);
  }
  // The clock wraps around.
  {
    Wish w;
    want(w, "light.desk", "light.desk", Field::ON_OFF, "off", "on", 0xFFFFFF00u, 700);
    assert(tick(w, 0xFFFFFF00u + 699) == Outcome::KEEP);
    assert(tick(w, 0xFFFFFF00u + 700) == Outcome::SEND);
    assert(tick(w, 0xFFFFFF00u + 700 + HOLD_CAP - 1) == Outcome::KEEP);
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
  // The advanced colour card's shared COLOUR slot, independent of LVGL and the action transport.
  {
    namespace colour = light_colour_value;
    // Explicit mode wins over the presence of an attribute; absent mode preserves the legacy inference.
    assert(colour::text(colour::reported(true, "color_temp", 210, 80, 3200)) == "k3200");
    for (const char *mode : {"hs", "rgb", "rgbw", "rgbww", "xy"})
      assert(colour::text(colour::reported(true, mode, 210, 0, 3200)) == "h210,0");
    assert(colour::text(colour::reported(true, "", 210, 80, 3200)) == "k3200");
    assert(colour::text(colour::reported(true, "", 210, 80, NAN)) == "h210,80");
    assert(colour::text(colour::reported(true, "hs", 359.8f, 80.4f, NAN)) == "h0,80");
    assert(colour::text(colour::reported(true, "color_temp", 210, 80, NAN)).empty());
    assert(colour::text(colour::reported(true, "hs", NAN, 80, 3200)).empty());
    assert(colour::text(colour::reported(true, "hs", 210, NAN, 3200)).empty());
    assert(colour::text(colour::reported(true, "hs", 210, 101, 3200)).empty());
    assert(colour::text(colour::reported(true, "color_temp", 210, 80, 999)).empty());
    for (const char *mode : {"brightness", "onoff", "white", "unknown", "future"})
      assert(colour::text(colour::reported(true, mode, 210, 80, 3200)).empty());
    assert(colour::text(colour::reported(false, "hs", 210, 80, 3200)).empty());
    const auto base = colour::hs(210, 80);
    assert(colour::text(base) == "h210,80");
    assert(colour::text(colour::with_saturation(base, 40)) == "h210,40");
    assert(colour::text(colour::with_hue(colour::with_saturation(base, 40), 120)) == "h120,40");
    assert(colour::text(colour::with_saturation(base, 0)) == "h210,0");
    assert(colour::text(colour::with_hue(colour::hs(210, 0), 120)) == "h120,0");
    assert(colour::text(colour::hs(360, 101)) == "h0,100");
    assert(colour::text(colour::hs(-1, -1)) == "h0,0");
    for (const int h : {0, 1, 120, 210, 359, 360}) for (const int s : {0, 1, 40, 100}) {
      const auto v = colour::hs(h, s);
      assert(colour::text(colour::parse(colour::text(v))) == colour::text(v));
    }
    assert(colour::text(colour::parse("h360,80")) == "h0,80");
    assert(colour::text(colour::parse("k3200")) == "k3200");
    for (const char *bad : {"", "h", "h,20", "h20,", "h361,20", "h20,101", "h-1,20", "h20,20x",
                            "h20, 20", "h99999999999999999999,20", "k999", "k15001", "k3200x", "k-3200"})
      assert(!colour::action(colour::parse(bad)).valid());
    assert(!colour::action(colour::with_hue(colour::white(3200), 120)).valid());
    assert(!colour::action(colour::with_saturation({}, 80)).valid());
    const auto rgb = colour::action(base), white = colour::action(colour::white(3200));
    assert(rgb.key == "hs_color" && rgb.data == "[210, 80]" && rgb.rendered);
    assert(white.key == "color_temp_kelvin" && white.data == "3200" && !white.rendered);
    assert(!colour::action(colour::white(0)).valid());
    assert(colour::supported(base, "rgbww,color_temp", 2200, 5000));
    assert(!colour::supported(base, "color_temp", 2200, 5000));
    assert(colour::supported(colour::white(2200), "hs,color_temp", 2200, 5000));
    assert(!colour::supported(colour::white(2200), "hs", 2200, 5000));
    assert(!colour::supported(colour::white(2100), "hs,color_temp", 2200, 5000));
    assert(!colour::supported(colour::white(3200), "hs,color_temp", 0, 0));

    // Model the adapter's one slot, keeping action data with the last complete value, as wish_entity does.
    auto request = [](Wish &w, colour::Value shown, colour::Value next, uint32_t now) {
      const auto a = colour::action(next);
      assert(a.valid());
      want(w, "light.desk", "light.desk", Field::COLOUR, colour::text(shown), colour::text(next), now);
      w.service = "light.turn_on"; w.key = a.key; w.value = a.data; w.rendered = a.rendered;
    };
    Wish w;
    request(w, base, colour::with_hue(base, 120), 100);
    assert(tick(w, 100) == Outcome::SEND && w.sent == "h120,80");
    sent(w, true);
    auto shown = colour::parse(w.want);
    request(w, shown, colour::with_saturation(shown, 40), 150);
    shown = colour::parse(w.want);
    request(w, shown, colour::with_hue(shown, 210), 170);
    assert(w.queued() && w.sent == "h120,80" && w.want == "h210,40" && w.value == "[210, 40]");
    assert(tick(w, 200) == Outcome::KEEP);
    assert(report(w, "h210,80") == Outcome::KEEP);  // old report
    assert(report(w, "h120,80") == Outcome::KEEP && w.phase == Phase::READY);
    assert(tick(w, 220) == Outcome::SEND && w.sent == "h210,40");
    assert(report(w, "h210,40") == Outcome::DONE);

    // Both representations can use that same slot. A refusal restores the last accepted mode and value.
    Wish mode;
    request(mode, colour::white(3200), base, 1000);
    assert(tick(mode, 1000) == Outcome::SEND);
    sent(mode, true);
    request(mode, base, colour::white(4000), 1050);
    assert(mode.queued() && mode.key == "color_temp_kelvin" && !mode.rendered);
    assert(report(mode, "k3200") == Outcome::KEEP);
    assert(report(mode, "h210,80") == Outcome::KEEP && mode.phase == Phase::READY);
    assert(tick(mode, 1100) == Outcome::SEND && mode.sent == "k4000");
    assert(answer(mode, false, 1150) == Outcome::REVERT && mode.before == "h210,80");
    Wish corrected;
    request(corrected, base, colour::with_saturation(base, 50), 2000);
    assert(tick(corrected, 2000) == Outcome::SEND);
    assert(report(corrected, "h210,49") == Outcome::CORRECTED && !corrected.live());
  }
  // Replies belong to one sent call, even when two wishes share the same target entity.
  {
    Pool<3> pool;
    auto &h = pool.slot("light.desk", Field::HUE);
    tap(h, "light.desk", Field::HUE, "10", "20", 100);
    assert(tick(h, 100) == Outcome::SEND);
    sent(h, true, 101);
    auto &k = pool.slot("light.desk", Field::KELVIN);
    tap(k, "light.desk", Field::KELVIN, "3200", "4000", 110);
    assert(tick(k, 110) == Outcome::SEND);
    sent(k, true, 102);
    assert(pool.find_call(101) == &h && pool.find_call(102) == &k);
    assert(!pool.find_call(0) && !pool.find_call(999));
    tap(h, "light.desk", Field::HUE, "20", "30", 120);
    assert(report(h, "20") == Outcome::KEEP && h.phase == Phase::READY);
    assert(!pool.find_call(101));
    assert(tick(h, 130) == Outcome::SEND);
    assert(!pool.find_call(101));  // old reply even before the next ID is assigned
    sent(h, true, 103);
    assert(!pool.find_call(101) && pool.find_call(103) == &h);
    assert(answer(*pool.find_call(102), false, 140) == Outcome::REVERT);
    assert(h.live() && h.want == "30" && !pool.find_call(102));
    assert(report(h, "30") == Outcome::DONE && !pool.find_call(103));
    auto &reused = pool.slot("light.other", Field::ON_OFF);
    tap(reused, "light.other", Field::ON_OFF, "off", "on", 150);
    assert(tick(reused, 150) == Outcome::SEND);
    sent(reused, true, 104);
    assert(!pool.find_call(103) && pool.find_call(104) == &reused);
    assert(tick(reused, 150 + WATCHED_CAP) == Outcome::REVERT);
    assert(pool.find_call(104) == &reused && reused.phase == Phase::LAPSED);
    assert(unanswered(*pool.find_call(104)) == Outcome::KEEP && !pool.find_call(104));
    // Unwatched sends never claim an ID.
    tap(reused, "light.other", Field::ON_OFF, "off", "on", 10000);
    assert(tick(reused, 10000) == Outcome::SEND);
    sent(reused, false, 105);
    assert(!pool.find_call(105));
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
