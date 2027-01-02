#pragma once
// The screen's lock (docs/LOCK.md): one code of four digits that a screen asks before it can be used. Two things can be
// behind it, each by its own choice in Tessera: the whole screen, which locks whenever it comes to rest, and single
// pages, which ask the code when they are opened and lock again as soon as they are left.
//
// The rules alone, free of LVGL and ESPHome: what is locked now, what a digit does, how long a wrong code makes wait,
// and what a restart must remember. lock_view.cpp draws it and binds `save`. tests/test_glass_lock.cpp runs it,
// and tests/test_glass_lock.py holds its wiring.
//
// The code itself is nowhere. Tessera sends a salt and a slow hash of the code over its own connection to the screen
// (never through Home Assistant, whose database keeps what passes), and the screen hashes what a finger types and
// compares. Four digits can always be found by someone who reads the flash over USB; docs/LOCK.md says so.
//
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "code_lockout.h"
#include "sha256.h"

namespace glass_lock {
constexpr unsigned DIGITS = 4;
// The pad after the last finger: what was typed goes and the pad of a locked screen with it, and a page that nobody
// gave the code for makes way for the Home page.
constexpr uint32_t FORGET_MS = 30000, LEAVE_MS = 60000;

// ---- The wait after wrong codes ----
// Everyone may mistype three times. From there it grows to hours: 10,000 codes take years, and someone who simply
// forgot sets a new one in Tessera.
struct Wait {
  unsigned failures;  // from this many wrong codes in a row
  uint32_t minutes;
};

constexpr Wait WAITS[] = {{0, 0}, {4, 1}, {6, 3}, {8, 5}, {10, 10}, {13, 20}, {16, 45}, {20, 90}, {25, 180}, {30, 360}};
inline uint32_t wait_seconds(unsigned failures) {
  uint32_t minutes = 0;
  for (const auto &step : WAITS)
    if (failures >= step.failures) minutes = step.minutes;
  return minutes * 60;
}

// ---- The code's hash ----
constexpr size_t SALT = 16;
constexpr int ROUNDS =
    1000;  // screen_manager/app/screen_lock.py does the same; tests/test_glass_lock.py holds them equal
using Salt = std::array<uint8_t, SALT>;

inline sha256::Digest hash_of(const Salt &salt, const std::string &code) {
  uint8_t block[SALT + sizeof(sha256::Digest)];
  std::memcpy(block, salt.data(), SALT);
  const size_t size = std::min(code.size(), sizeof(sha256::Digest));
  std::memcpy(block + SALT, code.data(), size);
  auto digest = sha256::of(block, SALT + size);
  for (int i = 1; i < ROUNDS; ++i) {
    std::memcpy(block + SALT, digest.data(), digest.size());
    digest = sha256::of(block, sizeof(block));
  }
  std::memset(block, 0, sizeof(block));
  return digest;
}

// Hex as Tessera sends it; false, and nothing changed, for anything else.
template <size_t N>
bool from_hex(const std::string &text, std::array<uint8_t, N> &out) {
  if (text.size() != 2 * N) return false;
  std::array<uint8_t, N> read{};
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (v < 0) return false;
    read[i / 2] = uint8_t(read[i / 2] << 4 | v);
  }
  out = read;
  return true;
}

// What the screen keeps through a restart and a power cut. Which pages are locked comes with every layout's session,
// before its pages, so a page is never on the glass without it.
struct Saved {
  uint8_t code = 0, screen = 0;  // a code is set; the whole screen locks
  uint16_t failures = 0;
  Salt salt{};
  sha256::Digest hash{};
};

enum class Answer : uint8_t {
  NOTHING,  // no digit now: a wait runs, or nothing is locked
  MORE,     // typed; the code is not whole yet
  RIGHT,
  WRONG,
};

class Lock {
 public:
  void (*save)(const Saved &) = nullptr;  // to flash, done before it returns

  // ---- From Tessera ----
  // At the start: what was saved. A screen that locks starts locked, and a wait starts again in full, so pulling the
  // plug never shortens one.
  void restore(const Saved &saved, uint32_t now) {
    saved_ = saved;
    lockout_.resume(saved.failures, wait_seconds(saved.failures), now);
    rest();
  }
  // A new code: the count and the wait of the old one go with it. What is locked stays locked, and opens with it.
  bool set_code(const std::string &salt, const std::string &hash) {
    Saved next = saved_;
    if (!from_hex(salt, next.salt) || !from_hex(hash, next.hash)) return false;
    next.code = 1;
    forget_failures(next);
    return true;
  }
  // No code any more: everything is open.
  void clear_code() {
    Saved next;
    next.screen = saved_.screen;
    forget_failures(next);
    screen_closed_ = false;
    opened_ = 0;
  }
  // Which of the two Tessera wants. The whole screen locks from its next rest and opens at once when the choice goes;
  // a page locks at once, also under someone who stands there.
  void choose(bool screen, std::vector<uint64_t> pages) {
    if (screen != (saved_.screen != 0)) {
      saved_.screen = screen;
      store();
    }
    if (!screen) screen_closed_ = false;
    // Chosen anew, a page that was open asks the code: whoever turned the switch means it.
    if (opened_ && !std::count(pages_.begin(), pages_.end(), opened_)) opened_ = 0;
    pages_ = std::move(pages);
  }

  // ---- What is locked ----
  bool code() const { return saved_.code; }
  bool screen() const { return saved_.screen; }
  bool screen_closed() const { return code() && screen_closed_; }
  bool page_locks(uint64_t id) const { return code() && id && std::count(pages_.begin(), pages_.end(), id); }
  bool page_closed(uint64_t id) const { return page_locks(id) && id != opened_; }

  // The screen comes to rest: it locks, and so does a page that was opened. True when one of them was open.
  bool rest() {
    const bool was_open = code() && ((saved_.screen && !screen_closed_) || opened_);
    typed_wipe();
    screen_closed_ = code() && saved_.screen;
    opened_ = 0;
    return was_open;
  }
  // `id` is the page on the glass now; 0 while there is none to name (a layout on its way). Another page than the one
  // that was opened: that one is left, and locks.
  void on_glass(uint64_t id) {
    if (!id || id == page_) return;
    page_ = id;
    if (!screen_closed()) typed_wipe();  // half a code of one page is not carried to the next
    if (opened_ != id) opened_ = 0;
  }

  // ---- The pad ----
  unsigned typed() const { return unsigned(typed_.size()); }
  bool waits(uint32_t now) const { return lockout_.locked(now); }
  uint32_t wait_left_s(uint32_t now) const { return lockout_.remaining_s(now); }
  unsigned failures() const { return lockout_.failures; }
  void tick(uint32_t now) { lockout_.tick(now); }

  // A digit. The fourth is the whole code: right opens what is on the glass, the screen and the page that stands there;
  // wrong is counted in flash before anyone hears of it.
  Answer digit(int value, uint32_t now) {
    if (value < 0 || value > 9 || waits(now) || !(screen_closed() || page_closed(page_))) return Answer::NOTHING;
    typed_ += char('0' + value);
    if (typed_.size() < DIGITS) return Answer::MORE;
    const bool right = hash_of(saved_.salt, typed_) == saved_.hash;
    typed_wipe();
    if (!right) {
      lockout_.fail(now);
      saved_.failures = uint16_t(std::min<uint32_t>(lockout_.failures, 1000));
      store();
      return Answer::WRONG;
    }
    if (lockout_.failures) {
      Saved next = saved_;
      forget_failures(next);
    }
    screen_closed_ = false;
    if (page_locks(page_)) opened_ = page_;
    return Answer::RIGHT;
  }
  void erase() {
    if (typed_.empty()) return;
    typed_.back() = '\0';
    typed_.pop_back();
  }
  // No copy of a digit stays behind.
  void typed_wipe() {
    for (char &c : typed_) c = '\0';
    typed_.clear();
  }

 private:
  Saved saved_;
  code_lockout::Lockout lockout_{wait_seconds};
  std::string typed_;
  std::vector<uint64_t> pages_;
  bool screen_closed_ = false;
  uint64_t page_ = 0, opened_ = 0;

  void store() {
    if (save) save(saved_);
  }
  void forget_failures(Saved next) {
    typed_wipe();
    lockout_.success();
    next.failures = 0;
    saved_ = next;
    store();
  }
};

// The screen's one lock.
inline Lock &the() {
  static Lock one;
  return one;
}
}  // namespace glass_lock
