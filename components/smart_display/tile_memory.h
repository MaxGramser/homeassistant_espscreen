#pragma once
// What the tiles of a layout cost in the memory inside the chip, and how much of it this screen has for them
// (firmware 0.34.0+). The screen says both in its hello reply, so the app and the editor can tell before saving whether a
// layout fits, and show how full the screen is, instead of finding out from a screen that restarts (docs/TILE_MEMORY.md).
//
// Why the memory inside the chip: everything else has room. A board with PSRAM keeps the tile list, the cards and the
// pictures there (megabytes free on every bench board); what grows with every tile and stays inside is the text of its
// state and what only some tiles carry (a forecast, a player's sources, a thermostat's modes). A board without PSRAM
// keeps all of it inside.
//
// Pure arithmetic, free of LVGL and ESPHome, so tests/test_tile_memory.cpp checks it on a PC.
// Also held by tests/test_tile_memory.py: every type states a price, and the add-on prices a tile as the screen does.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include "tile_catalogue.h"

namespace tile_memory {
// What a tile costs here comes from the tile catalogue (catalogue/<type>.yaml `memory`, generated into tile_catalogue.h),
// the one place every type states it, so a new type cannot leave the budget guessing: what one tile of the type keeps in
// the memory inside the chip, measured on a board with PSRAM, where the tile itself and its block of extras live in PSRAM.
// A board without PSRAM keeps those inside the chip too, so it pays their size on top, which only the firmware knows
// (sizeof(Tile), sizeof(Extra)): the screen says it in its hello, and the add-on and the editor count with the same rule
// (core.tile_cost, web/src/model/memory.ts; tests/fixtures/memory-conformance.json holds the cases all three answer).
struct Board {
  bool psram = true;
  uint32_t tile_bytes = 0, extra_bytes = 0, page_bytes = 0;
};
inline std::string domain_of(const std::string &entity) { return entity.substr(0, entity.find('.')); }
// The catalogue's entry for a tile's entity or type: a screen card with a price of its own (the energy card), else its
// type's; a type it does not know (none should reach a screen) costs as the dearest.
inline const tile_catalogue::Memory &entry(const std::string &what) {
  for (const auto &m : tile_catalogue::CARDS)
    if (what == m.domain) return m;
  const std::string domain = domain_of(what);
  const tile_catalogue::Memory *dearest = &tile_catalogue::MEMORY[0];
  for (const auto &m : tile_catalogue::MEMORY) {
    if (domain == m.domain) return m;
    if (m.bytes > dearest->bytes) dearest = &m;
  }
  return *dearest;
}
// What one tile costs inside the chip: its type's bytes, what its own choices add (a tap that runs its own action, a
// second line set to one of its values), and on a board without PSRAM the tile itself and, where it keeps one, its block
// of extras.
inline uint32_t cost(const std::string &what, bool action, bool line, const Board &board) {
  const auto &m = entry(what);
  uint32_t bytes = m.bytes + (action ? tile_catalogue::ACTION_BYTES : 0) + (line ? tile_catalogue::LINE_BYTES : 0);
  if (!board.psram) bytes += board.tile_bytes + ((m.extras || action || line) ? board.extra_bytes : 0);
  return bytes;
}
// What one page costs: what it keeps (its title), what each item of its top bar that shows an entity keeps (its text),
// what each of its sections keeps (on a screen that draws them: any other gets none), and on a board without PSRAM the
// page's own record (sizeof(page_protocol::Page)), which holds its bar.
inline uint32_t page_cost(unsigned entity_items, unsigned sections, const Board &board) {
  return tile_catalogue::PAGE_BYTES + entity_items * tile_catalogue::BAR_TEXT_BYTES + sections * tile_catalogue::SECTION_BYTES +
         (board.psram ? 0 : board.page_bytes);
}
// A tile's own choices as the cost counts them: the tap option "action", and a second line "attr:<name>".
inline bool own_action(const std::string &tap) { return tap == "action"; }
inline bool own_line(const std::string &subtitle) { return subtitle.compare(0, 5, "attr:") == 0; }

// Below this much free inside the chip a state still sets a tile's state, but no tile gets a new block of extras
// (Tile::set_extra): tiles turn plainer instead of the screen restarting, and the app is told (`short`). A screen may
// dip under it for a moment and nobody sees it: only a state that arrives in that moment goes without its extras.
inline constexpr size_t LOW_WATER = 16 * 1024;
// The least a screen should have left at its worst moment: what the room for tiles is measured against (Worst). Not
// the low water: that is where a screen starts to spare memory, a moment it passes through and comes back from. This is
// where it would stop working. Every plain allocation takes memory inside the chip, and one that finds no block is an
// abort; with half of what is free in the largest block, 8 KB free leaves one of 4 KB, which a state's text and the
// link's buffers still fit. A screen that had been down to 4.2 KB was still running when it reported (2026-11-24), and a
// 4-inch board with a 480 x 480 glass that three more API clients than Home Assistant's took to 5.9 KB went on too
// (2026-11-29); its ordinary evening leaves it 18 to 23 KB. A judgement, not a measurement: nobody ran a screen into
// the ground to find the line.
inline constexpr size_t FLOOR = 8 * 1024;

// The screen's worst moment since it started: the least it had free inside the chip, and what its tiles took then
// (2026-11-29). The room for tiles follows from it: what the tiles could take before that worst moment would touch the
// floor.
//
// Before, the room was what is free at rest less a fixed reserve of 40 KB, for the dips a screen was expected to have: a
// layout that lands, a picture that loads, a link that reconnects. No board has those dips alike. A 4-inch board with a
// 480 x 480 glass rests at 35 to 55 KB free whatever is on it, so the reserve alone was more than it had: a layout that
// ran well for weeks read as 200 % of its room (docs/open-issues/little-memory-inside-on-480-glass.md), while another
// board that had been down to 12 KB read as 73 %. So the dips are no longer assumed. The heap keeps its own low mark
// since boot, exactly, and that mark is the screen's own account of its busiest moment, dips included.
//
// The tiles' cost is kept from the moment the mark fell, not from now: the worst moment may recur, and a layout that
// grew since then would lower it by what it grew. A low from before any tile was there (cost 0) counts in full for the
// same reason. A restart begins the account anew, as every update does.
struct Worst {
  size_t lowest = 0, cost = 0;
  bool seen = false;
  // Whether `lowest_since_boot` is a new low: the caller prices the tiles only then.
  bool falls(size_t lowest_since_boot) const { return !seen || lowest_since_boot < lowest; }
  void see(size_t lowest_since_boot, size_t cost_now) {
    if (!falls(lowest_since_boot)) return;
    lowest = lowest_since_boot;
    cost = cost_now;
    seen = true;
  }
  // What the tiles may take in all: at the worst moment `lowest` was free with `cost` of tiles in place.
  size_t room() const {
    const size_t total = lowest + cost;
    return seen && total > FLOOR ? total - FLOOR : 0;
  }
};

// How long a layout settles before the screen says its room (firmware 0.51.0). The first minute after a start or a new
// layout is where the worst moment usually is: Home Assistant sends every state at once, the cards are built and the
// pages prepared. A room said before that minute is over would shrink under the editor's eyes, so until then the screen
// says nothing about it and the editor shows that it is measuring.
inline constexpr uint32_t SETTLE_MS = 60000;

// Whether a layout has settled: a whole layout in place (`landed`, the moment it landed, 0 for none yet) for SETTLE_MS.
// The clock may wrap.
inline bool settled(uint32_t now, uint32_t landed) { return landed && now - landed >= SETTLE_MS; }
}  // namespace tile_memory
