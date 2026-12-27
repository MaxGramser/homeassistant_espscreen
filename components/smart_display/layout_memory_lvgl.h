// The memory the tiles take: what a layout costs, what is left, and what goes first when it runs short
// (docs/TILE_MEMORY.md).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what one tile costs (tile_memory.h).
// What proves it: tests/test_tile_memory.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline size_t psram_free() {
#ifdef USE_ESP32
  return heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
#else
  return SIZE_MAX;
#endif
}

// ---- The memory the tiles take (tile_memory.h, firmware 0.34.0+) ----
// Whether this board has PSRAM: the sum of its regions, which walks no heap (rgb-heap-walk-glitch: never walk the PSRAM
// heap while an RGB panel is lit).
inline bool has_psram() {
#ifdef USE_ESP32
  return heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
#else
  return false;
#endif
}

// This board as tile_memory prices a tile: whether it has PSRAM, and the size of a tile and of its block of extras,
// which a board without PSRAM keeps inside the chip.
inline tile_memory::Board memory_board() {
  return {has_psram(), sizeof(Tile), sizeof(Extra), sizeof(page_protocol::Page)};
}

// What the tiles of the layout on the screen cost inside the chip, by the tile catalogue's prices (tile_memory.h).
inline size_t layout_cost() {
  const auto board = memory_board();
  size_t sum = 0;
  for (size_t i = 0; i < model.count && i < model.tiles.size(); ++i) {
    const auto &t = model.tiles[i];
    // A plugin's tile costs what its plugin says (its manifest's memory), and keeps its options and data as extras.
    if (t.is_plugin()) sum += plugin_host::bytes(t.entity) + (board.psram ? 0 : board.tile_bytes + board.extra_bytes);
    else
      sum += tile_memory::cost(t.entity, tile_memory::own_action(t.tap), tile_memory::own_line(t.subtitle),
                               t.button && !t.is_button(), board);
  }
  // And its pages: a page's title, each item of its top bar that shows an entity (a text or a moment), its sections.
  for (const auto &page : model.page_data.records) {
    unsigned entities = 0;
    for (size_t i = 0; i < page.bar.count && i < page.bar.items.size(); ++i)
      entities += page.bar.items[i].kind == header_bar::Kind::text || page.bar.items[i].kind == header_bar::Kind::ago;
#ifdef SD_MOD_SECTIONS
    const unsigned sections = unsigned(page.sections.size());
#else
    const unsigned sections = 0;
#endif
    sum += tile_memory::page_cost(entities, sections, board);
  }
  return sum;
}

// The tile list and the page records keep the room of the most they held (layout_memory: a smaller layout reuses it),
// so after a big layout that room is out of the free heap without being in use. Where they live inside the chip (no
// PSRAM) it counts as room for tiles: the next layout takes it without asking the heap.
inline size_t spare_tiles() {
  if (has_psram()) return 0;
  const size_t tiles = model.tiles.capacity() > model.count ? model.tiles.capacity() - model.count : 0;
  const auto &pages = model.page_data.records;
  return tiles * sizeof(Tile) +
         (pages.capacity() > pages.size() ? pages.capacity() - pages.size() : 0) * sizeof(page_protocol::Page);
}

inline tile_memory::Window memory_window;
inline uint32_t memory_sampled_at = 0;
// When a tile last went without its extras for want of memory (page_receiver.cpp), 0 for never.
inline uint32_t memory_short_at = 0;
// When the layout on the screen landed (page_receiver.cpp), 0 while there is none: the room is sampled only once it has
// settled (tile_memory::SETTLE_MS).
inline uint32_t layout_landed_at = 0;
// One sample a minute, and only with a whole layout in place that has settled: halfway through a transfer, and in the
// first minute after one, the heap says nothing about what the screen has.
inline void sample_memory(uint32_t now) {
  if (!heap_room || !tile_memory::sample_due(now, layout_landed_at, memory_window.known(), memory_sampled_at)) return;
  if (transfer.begun && !transfer.active) return;
  memory_sampled_at = now;
  memory_window.add(tile_memory::room(heap_room() + spare_tiles(), layout_cost()));
}

// Whether the screen knows its room yet (firmware 0.51.0): until the first sample it reports none, and the app shows
// that it is still measuring instead of a room of nothing.
inline bool memory_known(uint32_t now) {
  sample_memory(now);
  return memory_window.known();
}

inline size_t memory_room(uint32_t now) {
  sample_memory(now);
  return memory_window.least();
}

// The room this moment, unsettled: what a screen that had to turn a layout down says before it ever had a sample.
inline size_t memory_room_now() {
  return heap_room ? tile_memory::room(heap_room() + spare_tiles(), layout_cost()) : 0;
}

// Short of memory in the last ten minutes: the app says so beside the screen in the editor.
inline bool memory_short(uint32_t now) { return memory_short_at && now - memory_short_at < 600000; }
// Short of memory with a layout in place (page_receiver.cpp): the tiles off the glass give up their extras, which their
// next state brings back (the app sends every tile again at its keepalive), so the Wi-Fi link and the API keep room to
// breathe. An alarm and a lock keep theirs (coded()): without it they would ask for no code. Once a minute at most: a
// screen that stays short should not spend its loop on it.
inline uint32_t shed_at = 0;
inline void shed_extras() {
  const uint32_t now = esphome::millis();
  if (shed_at && now - shed_at < 60000) return;
  shed_at = std::max<uint32_t>(1, now);
  TileSet shown;
  for (const auto &w : widgets)
    if (w.tile && w.index < shown.size()) shown.set(w.index);
  size_t freed = 0;
  for (size_t i = 0; i < model.count && i < model.tiles.size(); ++i)
    if (!shown.test(i) && model.tiles[i].extra_ptr() && !model.tiles[i].coded()) {
      model.tiles[i].set_extra(Extra());
      ++freed;
    }
  ESP_LOGW("memory", "short of memory: %u tiles off the glass let go of their extras, %u B free", (unsigned) freed,
           (unsigned) (heap_room ? heap_room() : 0));
}

// A transfer that ran out of memory halfway (page_receiver.cpp): the tiles taken so far go, so the memory comes back
// and the screen says it has no layout instead of a half one, and the next hello starts afresh.
inline void abandon_layout() {
  ESP_LOGW("memory", "layout refused halfway: %u B free inside the chip", (unsigned) (heap_room ? heap_room() : 0));
  cancel_layout_input();
  model.begin(0, 1, "");
  transfer.begun = false;
  layout_landed_at = 0;
  memory_short_at = std::max<uint32_t>(1, esphome::millis());
  refresh_all(redraw_log::Why::layout_dropped_for_memory);
}

// The reply to a hello or a ping carries the memory figures (packages/core.yaml); a tile's state does not need them.
inline bool reply_memory = false;
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
