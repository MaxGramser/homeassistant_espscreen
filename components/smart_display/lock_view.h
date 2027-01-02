#pragma once
// The screen's lock on the glass (docs/LOCK.md): what the rest of the firmware asks it and tells it. The rules are
// glass_lock.h's, where things stand lock_layout.h's, the drawing lock_view.cpp's.
#include <cstdint>
#include <string>
#include <vector>

namespace lock_view {
// Once at boot, before the first page: what the flash remembers, and the lock's place among the views.
void start();
// Every 250 ms: the wait that counts down, and what was typed and left.
void tick(uint32_t now);

// ---- From Tessera ----
void choose(bool screen, std::vector<uint64_t> pages);            // what locks (the op "lock")
bool set_code(const std::string &salt, const std::string &hash);  // both empty: no code any more

// ---- From the standby ----
bool lock();     // the screen rests: everything with a lock closes; true when something of it was open
void arrange();  // standby or calibration began or ended: whether the lock takes the finger now

// ---- What is closed ----
bool has_code();
bool screen_closed();  // the whole screen: a finger on a page, a key and a swipe do nothing but ask the code
bool page_closed(int page);
bool tile_closed(size_t index);  // the screen, or the page this tile stands on
bool page_locks(int page);       // it has a lock, open or not: it is never built ahead or kept
// A view above the lock (a ring, an alert, the alarm) is about to change something in the house. True: the screen is
// locked, its keypad is there now, and the tap does nothing.
bool code_first();
// A code is being asked anywhere on the glass: where a finger lands is then told to no log.
bool code_asked();

// Another look, light or dark: what stands is drawn in it.
void restyle();
// A page is being placed (place_page): `turned` says which goes on the glass, so the one that was opened locks behind
// it, and `page_placed` that it stands there: its keypad comes in the place of its tiles, or goes.
void turned(int page);
void page_placed(int page);
}  // namespace lock_view
