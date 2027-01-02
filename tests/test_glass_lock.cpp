// The screen's lock, run: components/smart_display/glass_lock.h. Who gets in, who does not, how long a wrong code makes
// wait, and what a restart, a new layout and a change in Tessera do to all of that. With an argument it prints hashes
// for tests/test_glass_lock.py, which holds them against Python's hashlib and the app's own.
#define THEME_TEST
#include "components/smart_display/glass_lock.h"
#include "components/smart_display/lock_layout.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace glass_lock;

static const std::string SALT_HEX = "000102030405060708090a0b0c0d0e0f";
static std::string hex(const sha256::Digest &digest) {
  std::string out;
  char two[3];
  for (uint8_t b : digest) {
    std::snprintf(two, sizeof two, "%02x", b);
    out += two;
  }
  return out;
}
static std::string hash_hex(const std::string &code) {
  Salt salt;
  assert(from_hex(SALT_HEX, salt));
  return hex(hash_of(salt, code));
}

static Saved flash;  // what a restart finds
static int writes = 0;
constexpr uint64_t HALL = 0x11, OFFICE = 0x22, GARDEN = 0x33;

static Lock made(bool screen, std::vector<uint64_t> pages, const char *code = "2580") {
  flash = {};
  Lock lock;
  lock.save = [](const Saved &saved) {
    flash = saved;
    ++writes;
  };
  lock.restore(flash, 0);
  if (code) assert(lock.set_code(SALT_HEX, hash_hex(code)));
  lock.choose(screen, pages);
  lock.on_glass(HALL);
  writes = 0;
  return lock;
}
static Answer type(Lock &lock, const char *code, uint32_t now) {
  Answer last = Answer::NOTHING;
  for (; *code; ++code) last = lock.digit(*code - '0', now);
  return last;
}
static Lock restarted(uint32_t now) {
  Lock lock;
  lock.save = [](const Saved &saved) {
    flash = saved;
    ++writes;
  };
  lock.restore(flash, now);
  return lock;
}

static void the_waits_grow() {
  const struct { unsigned failures; uint32_t minutes; } want[] = {
      {0, 0},  {1, 0},  {3, 0},  {4, 1},   {5, 1},   {6, 3},   {7, 3},   {8, 5},   {9, 5},    {10, 10},
      {12, 10}, {13, 20}, {15, 20}, {16, 45}, {19, 45}, {20, 90}, {24, 90}, {25, 180}, {29, 180}, {30, 360},
      {500, 360}};
  for (const auto &w : want) assert(wait_seconds(w.failures) == w.minutes * 60);
  for (unsigned i = 1; i < 60; ++i) assert(wait_seconds(i) >= wait_seconds(i - 1));
}

static void nothing_locks_without_a_code() {
  auto lock = made(true, {OFFICE}, nullptr);
  lock.rest();
  lock.on_glass(OFFICE);
  assert(!lock.screen_closed() && !lock.page_closed(OFFICE) && !lock.page_locks(OFFICE));
  assert(type(lock, "0000", 1) == Answer::NOTHING && writes == 0);
  // And nor does a code alone: what it locks is chosen apart.
  auto code = made(false, {});
  code.rest();
  assert(!code.screen_closed() && !code.page_closed(HALL));
}

static void the_whole_screen() {
  auto lock = made(true, {});
  assert(!lock.screen_closed());  // it locks at its next rest, not under the finger of who turned it on
  lock.rest();
  assert(lock.screen_closed());
  lock.on_glass(GARDEN);  // Home Assistant opens a page: still locked
  assert(lock.screen_closed());
  assert(lock.digit(2, 1) == Answer::MORE && lock.typed() == 1);
  lock.erase();
  lock.erase();
  assert(lock.typed() == 0);
  assert(type(lock, "2580", 1) == Answer::RIGHT && !lock.screen_closed() && lock.typed() == 0);
  assert(writes == 0);  // the right code with nothing counted costs the flash nothing
  assert(type(lock, "2580", 2) == Answer::NOTHING);
  lock.rest();
  assert(lock.screen_closed());
  lock.choose(false, {});  // turned off in Tessera: open at once
  assert(!lock.screen_closed());
}

static void one_page() {
  auto lock = made(false, {OFFICE});
  assert(!lock.page_closed(HALL) && lock.page_closed(OFFICE));
  assert(type(lock, "2580", 1) == Answer::NOTHING);  // the hall asks nothing, so nothing can be tried there
  lock.on_glass(OFFICE);
  assert(type(lock, "2580", 1) == Answer::RIGHT && !lock.page_closed(OFFICE));
  lock.on_glass(OFFICE);  // a card that closed, a page drawn again, a new layout with the same page
  lock.on_glass(0);       // while a layout is on its way no page has a name
  lock.on_glass(OFFICE);
  assert(!lock.page_closed(OFFICE));
  lock.on_glass(HALL);  // left, whoever turned it
  assert(lock.page_closed(OFFICE));
  lock.on_glass(OFFICE);
  assert(lock.page_closed(OFFICE));
  type(lock, "2580", 2);
  lock.rest();  // at rest it locks where it stands
  assert(lock.page_closed(OFFICE));
}

static void each_page_asks_for_itself() {
  auto lock = made(true, {OFFICE, GARDEN});
  lock.rest();
  lock.on_glass(OFFICE);
  assert(type(lock, "2580", 1) == Answer::RIGHT);
  assert(!lock.screen_closed() && !lock.page_closed(OFFICE) && lock.page_closed(GARDEN));
  lock.on_glass(GARDEN);
  assert(lock.page_closed(GARDEN) && lock.page_closed(OFFICE));
}

static void a_switch_turned_under_someone() {
  auto lock = made(false, {});
  lock.on_glass(OFFICE);
  lock.choose(false, {OFFICE});
  assert(lock.page_closed(OFFICE));
  type(lock, "2580", 1);
  lock.choose(false, {OFFICE, GARDEN});  // another page's switch leaves this one open
  assert(!lock.page_closed(OFFICE));
  lock.choose(false, {GARDEN});
  lock.choose(false, {OFFICE, GARDEN});  // off and on again: it asks
  assert(lock.page_closed(OFFICE));
}

static void half_a_code_is_never_carried_along() {
  auto lock = made(false, {OFFICE, GARDEN});
  lock.on_glass(OFFICE);
  lock.digit(2, 1);
  lock.digit(5, 1);
  lock.typed_wipe();  // the pad went, or another page came
  assert(type(lock, "80", 1) == Answer::MORE && lock.typed() == 2);
  lock.rest();
  assert(lock.typed() == 0);
}

static void wrong_codes_wait() {
  auto lock = made(true, {});
  lock.rest();
  uint32_t now = 1000;
  for (int i = 1; i <= 3; ++i) {
    assert(type(lock, "0000", now) == Answer::WRONG);
    assert(flash.failures == i && writes == i && !lock.waits(now));
  }
  assert(type(lock, "0000", now) == Answer::WRONG && lock.wait_left_s(now) == 60);
  // While it waits not even the right code goes in, and a try costs the flash nothing.
  assert(type(lock, "2580", now + 59000) == Answer::NOTHING && lock.typed() == 0 && writes == 4);
  now += 60000;
  assert(!lock.waits(now) && type(lock, "0000", now) == Answer::WRONG && lock.wait_left_s(now) == 60);
  now += 60000;
  assert(type(lock, "0000", now) == Answer::WRONG && lock.wait_left_s(now) == 180);
  now += 180000;
  assert(type(lock, "2580", now) == Answer::RIGHT && lock.failures() == 0 && flash.failures == 0);
  lock.rest();
  assert(type(lock, "0000", now) == Answer::WRONG && !lock.waits(now));  // it starts from nothing again
}

static void the_count_is_one_for_the_screen_and_every_page() {
  auto lock = made(true, {OFFICE, GARDEN});
  lock.rest();
  type(lock, "0000", 1);
  type(lock, "0000", 1);
  lock.on_glass(OFFICE);
  type(lock, "0000", 1);
  lock.on_glass(GARDEN);
  type(lock, "0000", 1);
  assert(lock.failures() == 4 && lock.waits(1));
}

static void pulling_the_plug_wins_nothing() {
  auto lock = made(true, {});
  lock.rest();
  for (int i = 0; i < 4; ++i) type(lock, "0000", 1);
  lock = restarted(5);
  assert(lock.screen_closed() && lock.failures() == 4 && lock.wait_left_s(5) == 60);  // in full again
  assert(type(lock, "2580", 30000) == Answer::NOTHING);
  lock = restarted(7);
  assert(lock.wait_left_s(7) == 60);
  assert(type(lock, "2580", 7 + 60000) == Answer::RIGHT);
  // An unlocked screen that restarts is locked; so is a page that was open.
  lock = restarted(9);
  assert(lock.screen_closed());
  lock.choose(true, {OFFICE});
  lock.on_glass(OFFICE);
  assert(lock.page_closed(OFFICE));
}

static void a_code_from_tessera() {
  auto lock = made(true, {OFFICE});
  lock.rest();
  for (int i = 0; i < 5; ++i) type(lock, "0000", uint32_t(1 + i * 60000));
  lock.digit(2, 600000);
  assert(lock.set_code(SALT_HEX, hash_hex("1470")));
  assert(lock.failures() == 0 && lock.typed() == 0 && flash.failures == 0);
  assert(lock.screen_closed());  // it stays locked, and opens with the new one alone
  assert(type(lock, "2580", 600000) == Answer::WRONG);
  assert(type(lock, "1470", 600000) == Answer::RIGHT);
  // What is no salt and hash changes nothing.
  for (const char *bad : {"", "00", "zz0102030405060708090a0b0c0d0e0f", "000102030405060708090A0B0C0D0E0F"})
    assert(!lock.set_code(bad, hash_hex("9999")));
  assert(!lock.set_code(SALT_HEX, "ff"));
  lock.rest();
  assert(type(lock, "1470", 600000) == Answer::RIGHT);
  lock.rest();
  lock.clear_code();
  lock.on_glass(OFFICE);
  assert(!lock.code() && !lock.screen_closed() && !lock.page_closed(OFFICE) && !flash.code);
  const Saved empty;
  assert(flash.hash == empty.hash && flash.salt == empty.salt);  // no trace of it in flash
  lock = restarted(1);
  assert(!lock.screen_closed());
}

static void a_wait_that_ended_stays_ended() {
  // millis() comes round after 49 days: without tick() the end of a wait would lie ahead again after 25.
  auto lock = made(true, {});
  lock.rest();
  for (int i = 0; i < 4; ++i) type(lock, "0000", 1000);
  lock.tick(61001);
  assert(!lock.waits(61001));
  for (uint32_t day = 1; day < 49; ++day) assert(!lock.waits(61001 + day * 86400000u));
}

// Every shape of glass: each key a finger's size, all of it on the glass or on its card, and nothing over anything else.
static bool inside(const ui::Rect &r, int w, int top, int bottom) {
  return r.x >= 0 && r.y >= top && r.right() <= w && r.bottom() <= bottom;
}
static bool apart(const ui::Rect &a, const ui::Rect &b) {
  return a.empty() || b.empty() || a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y;
}
static void every_glass() {
  struct Glass { const char *name; bool large; int dpi, w, h; };
  const Glass glasses[] = {
      {"CYD", false, 143, 320, 240},       {"CYD standing", false, 143, 240, 320},  {"3.5 inch", false, 165, 480, 320},
      {"3.5 standing", false, 165, 320, 480}, {"square 4 inch", true, 170, 480, 480}, {"4.3 inch", true, 217, 800, 480},
      {"4.3 standing", true, 217, 480, 800}, {"7 inch", true, 133, 800, 480},        {"7 inch wide", true, 170, 1024, 600},
      {"7 standing", true, 170, 600, 1024},  {"8 inch", true, 189, 1280, 800},       {"8 standing", true, 189, 800, 1280},
      {"10 inch", true, 149, 1280, 800},     {"10 standing", true, 149, 800, 1280}};
  for (const auto &g : glasses) {
    ui::configure(g.dpi, g.large ? "standard" : "compact", g.w, g.h);
    alarm_panel::Metrics m;
    m.large = g.large;
    m.touch = ui::touch_min();
    m.text_h = ui::px(g.large ? 25 : 16);
    m.icon_h = ui::px(g.large ? 42 : 28);
    m.side = ui::px(g.large ? 20 : 10);
    const int bar = ui::px(g.large ? 64 : 36), foot = g.h - ui::px(g.large ? 72 : 32);  // the page's bar and its foot
    // The locked screen, and a page that locks: under its bar, or on a card where the glass has the room.
    for (const bool page : {false, true}) {
      const bool card = page && lock_layout::on_card();
      const int top = page && !card ? bar : 0, bottom = page ? foot : g.h;
      const auto l = card ? lock_layout::card(m, g.w, bottom, ui::px(32)) : lock_layout::open(m, g.w, top, bottom);
      const int w = card ? l.card.w : g.w, y0 = card ? 0 : top, y1 = card ? l.card.h : bottom;
      if (card) assert(inside(l.card, g.w, 0, bottom));
      for (const auto *part : {&l.sign, &l.name, &l.dots, &l.line}) {
        if (!part->empty() && !inside(*part, w, y0, y1)) {
          std::printf("%s, %s: a part at %d,%d %dx%d of %d, %d..%d\n", g.name, page ? "page" : "screen", part->x, part->y, part->w,
                      part->h, w, y0, y1);
          assert(false);
        }
        for (const auto *other : {&l.sign, &l.name, &l.dots, &l.line}) assert(other == part || apart(*part, *other));
      }
      for (int i = 0; i < 12; ++i) {
        const auto &key = l.keys[i];
        if (!inside(key, w, y0, y1) || key.h < m.least_key() || key.w < m.least_key()) {
          std::printf("%s, %s: key %d at %d,%d %dx%d of %d, %d..%d\n", g.name, page ? "page" : "screen", i, key.x, key.y, key.w,
                      key.h, w, y0, y1);
          assert(false);
        }
        for (const auto *part : {&l.sign, &l.name, &l.dots, &l.line}) assert(apart(key, *part));
        for (int j = 0; j < i; ++j) assert(apart(key, l.keys[j]));
      }
    }
  }
}

int main(int argc, char **argv) {
  if (argc > 1) {
    for (int i = 1; i < argc; ++i) std::printf("%s\n", hash_hex(argv[i]).c_str());
    for (size_t n = 0; n <= sha256::ONE_BLOCK; ++n) {
      const std::string text(n, char('a' + n % 26));
      std::printf("%s\n", hex(sha256::of(reinterpret_cast<const uint8_t *>(text.data()), n)).c_str());
    }
    return 0;
  }
  the_waits_grow();
  nothing_locks_without_a_code();
  the_whole_screen();
  one_page();
  each_page_asks_for_itself();
  a_switch_turned_under_someone();
  half_a_code_is_never_carried_along();
  wrong_codes_wait();
  the_count_is_one_for_the_screen_and_every_page();
  pulling_the_plug_wins_nothing();
  a_code_from_tessera();
  a_wait_that_ended_stays_ended();
  every_glass();
  std::printf("glass lock: all rules hold\n");
}
