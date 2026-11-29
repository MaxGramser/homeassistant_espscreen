// What a layout costs inside the chip and the room a screen has for it (tile_memory.h, firmware 0.34.0+). The prices come
// from the tile catalogue (catalogue/<type>.yaml `memory`, tile_catalogue.h); the cases every reader answers alike are in
// tests/fixtures/memory-conformance.json, checked here, in tests/test_tile_memory.py and in web/tests/memory.spec.ts.
#include "../components/smart_display/tile_memory.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

// A tiny reader for the fixture's flat lines: {"domain": "...", "action": true, "line": false, "psram": true, "tile": 524,
// "extra": 1056, "cost": 1234}, one case per line between the brackets.
static std::string field(const std::string &line, const std::string &name) {
  const auto at = line.find("\"" + name + "\": ");
  if (at == std::string::npos) return "";
  auto start = at + name.size() + 4, end = line.find_first_of(",}", start);
  std::string value = line.substr(start, end - start);
  if (!value.empty() && value.front() == '"') value = value.substr(1, value.size() - 2);
  return value;
}

int main() {
  using namespace tile_memory;
  const Board psram{true, 524, 1056, 336}, inside{false, 524, 1056, 336};
  // A type the catalogue names costs its own; a board without PSRAM pays the tile and, where it keeps one, its extras.
  const auto &weather = entry("weather"), &sw = entry("switch");
  assert(weather.extras && !sw.extras);
  assert(cost("weather", false, false, psram) == weather.bytes);
  assert(cost("weather", false, false, inside) == weather.bytes + 524u + 1056u);
  assert(cost("switch", false, false, inside) == sw.bytes + 524u);
  // A tile's own action or line adds its bytes, and a block of extras where its type keeps none.
  assert(cost("switch", true, false, psram) == sw.bytes + tile_catalogue::ACTION_BYTES);
  assert(cost("switch", false, true, inside) == sw.bytes + tile_catalogue::LINE_BYTES + 524u + 1056u);
  // An unknown type costs as the dearest one.
  uint32_t dearest = 0;
  for (const auto &m : tile_catalogue::MEMORY) dearest = std::max<uint32_t>(dearest, m.bytes);
  assert(cost("nonsense", false, false, psram) == dearest);
  assert(own_action("action") && !own_action("toggle") && own_line("attr:battery") && !own_line("text:Hi") && !own_line("auto"));
  assert(domain_of("light.kitchen") == "light" && domain_of("screen.page_12") == "screen");
  // A page: its title, each entity item of its bar, and on a board without PSRAM its record.
  assert(page_cost(0, 0, psram) == tile_catalogue::PAGE_BYTES);
  assert(page_cost(3, 0, inside) == tile_catalogue::PAGE_BYTES + 3u * tile_catalogue::BAR_TEXT_BYTES + 336u);
  // A section (module sections) keeps its place in two lists, its title and its summary inside the chip.
  assert(page_cost(0, 2, psram) == tile_catalogue::PAGE_BYTES + 2u * tile_catalogue::SECTION_BYTES);
  // The room for tiles follows from the screen's worst moment: the least it had free, and what its tiles took then.
  // Nothing seen is no room, said by nobody (the screen says it is measuring).
  const size_t KB = 1024;
  Worst w;
  assert(!w.seen && w.room() == 0 && w.falls(100 * KB));
  // A 4-inch board with a 480 x 480 glass, as measured on 2026-11-29 with 13,204 bytes of tiles: 23,316 bytes at its
  // lowest once its pages were turned and its cards opened, and 11,980 a quarter of an hour later. The tiles fill
  // 46 % of what they may take, then 77 %: the screen that read as 200 %, and ran well.
  w.see(23316, 13204);
  assert(w.seen && w.lowest == 23316 && w.cost == 13204 && w.room() == 23316 + 13204 - FLOOR);
  assert(13204 * 100 / w.room() == 46);
  // The mark only falls: a look that finds it where it was, or higher, changes nothing, also when the tiles changed.
  assert(!w.falls(23316) && !w.falls(30 * KB));
  w.see(30 * KB, 40 * KB);
  assert(w.lowest == 23316 && w.cost == 13204);
  // A new low is the new worst moment, with the tiles as they are then.
  assert(w.falls(11980));
  w.see(11980, 13204);
  assert(w.room() == 11980 + 13204 - FLOOR && 13204 * 100 / w.room() == 77);
  // A layout that grew by 5 KB and lowered the mark by as much has the same room and takes more of it.
  Worst grown = w;
  grown.see(11980 - 5120, 13204 + 5120);
  assert(grown.room() == w.room());
  // A low from before any tile was there counts in full: it may come again with the tiles in place.
  Worst early;
  early.see(30 * KB, 0);
  assert(early.room() == 22 * KB);
  // A screen that has been below the floor has no room left, and one that was at it has what its tiles took. The low
  // water is no such line: a screen passes it and comes back.
  Worst tight, edge, dipped;
  tight.see(4 * KB, 3 * KB);
  edge.see(FLOOR, 9 * KB);
  dipped.see(LOW_WATER - 4 * KB, 9 * KB);
  assert(tight.room() == 0 && edge.room() == 9 * KB && dipped.room() == 13 * KB && FLOOR < LOW_WATER);
  // The screen says its room once a layout has settled (firmware 0.51.0): not before one landed, not in its first
  // minute. The clock may wrap.
  assert(!settled(500000, 0));
  assert(!settled(100000, 100000) && !settled(100000 + SETTLE_MS - 1, 100000) && settled(100000 + SETTLE_MS, 100000));
  const uint32_t late = UINT32_MAX - 1000;
  assert(!settled(late + 30000, late) && settled(late + SETTLE_MS, late));
  // Every case the three readers answer alike.
  std::ifstream in("tests/fixtures/memory-conformance.json");
  assert(in && "run from the repository root");
  std::string line;
  unsigned cases = 0;
  while (std::getline(in, line)) {
    const bool page = line.find("\"page_entities\"") != std::string::npos;
    if (!page && line.find("\"domain\"") == std::string::npos) continue;
    const Board board{field(line, "psram") == "true", static_cast<uint32_t>(std::stoul(field(line, "tile"))),
                      static_cast<uint32_t>(std::stoul(field(line, "extra"))), static_cast<uint32_t>(std::stoul(field(line, "page")))};
    const uint32_t want = static_cast<uint32_t>(std::stoul(field(line, "cost")));
    // A screen keeps the sections of a page only when it draws them (the add-on sends none to any other).
    const unsigned sections = page && field(line, "sections") == "true" ? static_cast<unsigned>(std::stoul(field(line, "page_sections"))) : 0;
    const uint32_t got = page ? page_cost(static_cast<unsigned>(std::stoul(field(line, "page_entities"))), sections, board)
                              : cost(field(line, "domain"), field(line, "action") == "true", field(line, "line") == "true", board);
    if (got != want) { std::printf("%s: %u, the fixture says %u\n", line.c_str(), got, want); return 1; }
    ++cases;
  }
  assert(cases > 50);
  return 0;
}
