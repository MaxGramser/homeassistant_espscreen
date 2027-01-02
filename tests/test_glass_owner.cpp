// Who has the glass, run: components/smart_display/glass_owner.h. First the moments a person meets, by name; then every
// order in which the eight views can come and go, six steps deep, against the one rule: of what stands the highest is on
// the glass, the newest of its rank, and everything else that stands is hidden and knows it.
#include "components/smart_display/glass_owner.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace glass_owner;

static Owner o;
static bool visible[VIEWS];        // what each view was last told, or what its own claim said
static std::vector<std::string> turns;
static int rests = 0;

template <int V> static void turn(bool on) {
  assert(o.held(static_cast<View>(V)));  // only a view that stands is turned
  assert(visible[V] != on);              // and only when it changes
  visible[V] = on;
  turns.push_back(std::string(on ? "+" : "-") + name(static_cast<View>(V)));
}
static void fresh() {
  o = Owner{};
  for (auto &v : visible) v = false;
  turns.clear();
  rests = 0;
  o.turn[0] = turn<0>; o.turn[1] = turn<1>; o.turn[2] = turn<2>; o.turn[3] = turn<3>;
  o.turn[4] = turn<4>; o.turn[5] = turn<5>; o.turn[6] = turn<6>; o.turn[7] = turn<7>;
  o.came = [](uint32_t ms) { assert(ms == REST_MS); ++rests; };
}
static bool claim(View v, Rank r) {
  const bool on = o.claim(v, r);
  visible[static_cast<int>(v)] = on;
  return on;
}
static bool claim(View v) { return claim(v, rank_of(v)); }
static void claim_over(View v) {
  o.claim_over(v);
  visible[static_cast<int>(v)] = true;  // it always has the glass after it
}
static void release(View v) {
  visible[static_cast<int>(v)] = false;
  o.release(v);
}
using Turns = std::vector<std::string>;

static void the_alarm_over_everything() {
  // The washing machine's alert stands; someone comes in and types the code; the alert is there again.
  fresh();
  assert(claim(View::ALERT) && claim(View::ALARM));
  assert(turns == (Turns{"-an alert"}) && o.waits(View::ALERT));
  release(View::ALARM);
  assert(turns == (Turns{"-an alert", "+an alert"}) && o.on(View::ALERT));
  // Every other view the same, and whatever comes while the keypad stands waits.
  for (View v : {View::POPUP, View::LIST, View::CAMERA, View::LOCK, View::CALL, View::DOORBELL}) {
    fresh();
    claim(v);
    assert(claim(View::ALARM) && o.waits(v));
    release(View::ALARM);
    assert(o.on(v));
    fresh();
    claim(View::ALARM);
    assert(!claim(v) && turns.empty());
    release(View::ALARM);
    assert(o.on(v));
  }
}

static void a_locked_screen() {
  // What matters comes over the lock, and the lock is there again when it goes.
  for (View v : {View::ALERT, View::CALL, View::DOORBELL, View::ALARM}) {
    fresh();
    claim(View::LOCK);
    assert(claim(v) && o.waits(View::LOCK));
    release(v);
    assert(o.on(View::LOCK));
  }
  // What someone opened, or an automation opens, waits under it until the code is given.
  for (View v : {View::POPUP, View::LIST, View::CAMERA}) {
    fresh();
    claim(View::LOCK);
    assert(!claim(v) && o.on(View::LOCK));
    release(View::LOCK);
    assert(o.on(v));
  }
  // The picture behind an alert opens over the alert, but not on a locked screen: the alert covers no way in.
  fresh();
  claim(View::ALERT);
  assert(o.beside() == Rank::ALERT);
  claim(View::LOCK);
  assert(o.beside() == Rank::POPUP);
  // A key of a view above it asks the code: the lock takes that view's rank, its keypad comes over, and goes back.
  for (View v : {View::ALERT, View::CALL, View::DOORBELL, View::ALARM}) {
    fresh();
    claim(View::LOCK);
    claim(v);
    assert(claim(View::LOCK, o.rank(v)) && o.waits(v) && o.top() == View::LOCK);
    assert(!claim(View::LOCK, Rank::LOCK) && o.on(v));
    claim(View::LOCK, o.rank(v));
    release(View::LOCK);
    assert(o.on(v));
  }
  // That view ends under the keypad: the lock has its own rank again, and what comes next does not wait for it.
  for (View v : {View::ALERT, View::CALL, View::DOORBELL, View::ALARM}) {
    for (View next : {View::ALERT, View::CALL, View::DOORBELL, View::ALARM}) {
      fresh();
      claim(View::LOCK);
      claim(v);
      claim_over(View::LOCK);
      assert(o.on(View::LOCK) && o.waits(v) && o.rank(View::LOCK) == o.rank(v));
      release(v);
      assert(o.on(View::LOCK) && o.rank(View::LOCK) == Rank::LOCK);
      assert(claim(next) && o.waits(View::LOCK));
      release(next);
      assert(o.on(View::LOCK));
    }
  }
  // Two rings of the house under it: what waited lowest comes up as soon as the one it was typed over is gone.
  fresh();
  claim(View::LOCK);
  claim(View::CALL);
  claim(View::DOORBELL);
  claim_over(View::LOCK);
  release(View::DOORBELL);
  assert(o.on(View::CALL) && o.waits(View::LOCK));
  // Over the page alone there is nothing to borrow from.
  fresh();
  claim_over(View::LOCK);
  assert(o.on(View::LOCK) && o.rank(View::LOCK) == Rank::LOCK);
}

static void a_pile_comes_back_in_order() {
  fresh();
  claim(View::POPUP);
  claim(View::ALERT);
  claim(View::CALL);
  claim(View::DOORBELL);
  claim(View::ALARM);
  turns.clear();
  release(View::ALARM);
  release(View::DOORBELL);
  release(View::CALL);
  release(View::ALERT);
  assert(turns == (Turns{"+the doorbell", "+a call", "+an alert", "+a popup"}));
  release(View::POPUP);
  assert(!o.any() && turns.size() == 4);
  // What ends while it waits never comes back: a ring nobody answered while the code was typed.
  fresh();
  claim(View::ALERT);
  claim(View::DOORBELL);
  claim(View::ALARM);
  release(View::DOORBELL);
  turns.clear();
  release(View::ALARM);
  assert(turns == Turns{"+an alert"});
}

static void the_newest_of_a_rank() {
  // A camera someone opened, and a popup over it; the popup goes and the camera is there.
  fresh();
  claim(View::CAMERA);
  assert(claim(View::POPUP) && o.waits(View::CAMERA));
  release(View::POPUP);
  assert(o.on(View::CAMERA));
  // The camera of an alert's picture opens over that alert; the next alert comes over both.
  fresh();
  claim(View::ALERT);
  assert(o.beside() == Rank::ALERT && claim(View::CAMERA, o.beside()) && o.waits(View::ALERT));
  assert(claim(View::ALERT) && o.waits(View::CAMERA));
  release(View::ALERT);
  assert(o.on(View::CAMERA) && o.beside() == Rank::POPUP);
  // An alert that stands for a ring goes before a call, and behind it once the ring is off it.
  fresh();
  claim(View::CALL);
  assert(claim(View::ALERT, Rank::DOORBELL) && o.waits(View::CALL));
  o.claim(View::ALERT);
  assert(o.on(View::CALL) && o.waits(View::ALERT));
}

static void a_finger_rests() {
  // Every view that comes on the glass asks for a rest, one that waits does not, and the page that is left does not.
  fresh();
  claim(View::ALERT);
  assert(rests == 1);
  claim(View::ALARM);
  assert(rests == 2);
  claim(View::DOORBELL);
  assert(rests == 2);
  release(View::DOORBELL);
  assert(rests == 2);
  o.changed(View::ALERT);  // it waits: nothing changes under the finger
  assert(rests == 2);
  release(View::ALARM);
  assert(rests == 3);
  o.changed(View::ALERT);
  assert(rests == 4);
  release(View::ALERT);
  assert(rests == 4);
  // A camera a finger just opened over the page takes its first tap at once; one that is there again under that finger,
  // after an alert over it, does not.
  claim(View::CAMERA, o.beside());
  assert(rests == 4);
  claim(View::ALERT);
  release(View::ALERT);
  assert(rests == 6 && o.on(View::CAMERA));
  // The keypad someone opens from the alarm's tile takes the first digit at once; over another view it rests.
  fresh();
  o.claim(View::ALARM, Rank::ALARM, true);
  assert(rests == 0 && o.on(View::ALARM));
  o.release(View::ALARM);
  claim(View::ALERT);
  o.claim(View::ALARM, Rank::ALARM, true);
  assert(rests == 2);
  o.release(View::ALARM);
  o.release(View::ALERT);
  claim(View::ALARM);
  assert(rests == 4);  // the alert that came back, and a keypad that came by itself
}

static void a_turn_may_end_a_view() {
  // An alert that ends itself the moment it is turned, and one that ends as it makes way: the glass goes on to the next.
  fresh();
  o.turn[static_cast<int>(View::ALERT)] = [](bool) { o.release(View::ALERT); };
  claim(View::POPUP);
  o.claim(View::ALERT);
  o.claim(View::ALARM);
  assert(o.on(View::ALARM) && !o.held(View::ALERT));
  release(View::ALARM);
  assert(o.on(View::POPUP) && visible[0]);
  fresh();
  o.turn[static_cast<int>(View::ALERT)] = [](bool on) { if (on) o.release(View::ALERT); };
  claim(View::POPUP);
  o.claim(View::ALARM);
  o.claim(View::ALERT);
  o.release(View::ALARM);
  assert(o.on(View::POPUP) && visible[0] && !o.held(View::ALERT));
  // Released without a claim: nothing.
  fresh();
  o.release(View::CALL);
  assert(turns.empty() && !o.any());
}

// Every order, `deep` steps: claim or release of any view.
static long walked = 0;
struct Stood { bool held = false; Rank rank = Rank::POPUP; int when = 0; };
static void every_order(int deep, Stood (&stood)[VIEWS], int when) {
  ++walked;
  int best = -1;
  for (int i = 0; i < VIEWS; ++i)
    if (stood[i].held && (best < 0 || stood[i].rank > stood[best].rank || (stood[i].rank == stood[best].rank && stood[i].when > stood[best].when))) best = i;
  for (int i = 0; i < VIEWS; ++i) {
    const View v = static_cast<View>(i);
    assert(o.held(v) == stood[i].held);
    assert(o.on(v) == (i == best));
    assert(visible[i] == (i == best));
  }
  assert(o.any() == (best >= 0));
  if (!deep) return;
  const Owner kept = o;
  bool seen[VIEWS];
  for (int i = 0; i < VIEWS; ++i) seen[i] = visible[i];
  for (int i = 0; i < VIEWS; ++i) {
    const View v = static_cast<View>(i);
    const Stood was = stood[i];
    const int ranks = v == View::ALERT ? 2 : 1;  // an alert may stand for a ring
    for (int step = 0; step < ranks + 1; ++step) {
      o = kept;
      for (int k = 0; k < VIEWS; ++k) visible[k] = seen[k];
      if (step < ranks) {
        const Rank rank = step ? Rank::DOORBELL : rank_of(v);
        claim(v, rank);
        stood[i] = {true, rank, when};
      } else {
        if (!was.held) continue;
        release(v);
        stood[i] = {};
      }
      every_order(deep - 1, stood, when + 1);
      stood[i] = was;
    }
  }
  o = kept;
  for (int k = 0; k < VIEWS; ++k) visible[k] = seen[k];
}

int main() {
  the_alarm_over_everything();
  a_locked_screen();
  a_pile_comes_back_in_order();
  the_newest_of_a_rank();
  a_finger_rests();
  a_turn_may_end_a_view();
  fresh();
  Stood stood[VIEWS];
  every_order(6, stood, 1);
  std::printf("glass_owner ok, %ld orders\n", walked);
}
