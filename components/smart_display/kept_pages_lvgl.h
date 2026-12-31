// Pages kept whole: a page that leaves the glass keeps its cards, and brings them back (docs/KEPT_PAGES.md).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a kept page lacks, which kept_pages.h counts.
// What proves it: tests/test_kept_pages.cpp, web/wasm/test_kept_colour.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Pages kept whole: memory and the exchange of card sets (kept_pages.h) ----
inline void *kept_allocate(size_t bytes) {
#ifdef USE_ESP32
  return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
  return std::malloc(bytes);
#endif
}

inline void kept_free(void *memory) {
#ifdef USE_ESP32
  heap_caps_free(memory);
#else
  std::free(memory);
#endif
}

using kept_pages::KEEP_RESERVE;  // PSRAM another kept page may never take (kept_pages.h)
// How many pages the board keeps beside the one on the glass: none without PSRAM (the CYD), every other page with it,
// and no new set once PSRAM runs short of KEEP_RESERVE (the sets already made stay in use). A host build keeps none
// unless kept_limit asks for some, so the renders in tools/render stay what they were.
inline size_t kept_capacity() {
#ifdef USE_ESP32
  size_t room = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) ? kept_pages::MAX_KEPT : 0;
#elif defined(KEPT_PAGES_HOST)
  size_t room = kept_pages::MAX_KEPT;  // tools/render with KEPT_PAGES_HOST=1: the path a board with PSRAM takes
#else
  size_t room = 0;
#endif
  if (kept_limit >= 0) room = std::min<size_t>(kept_limit, kept_pages::MAX_KEPT);
  const unsigned pages = page_count();
  room = std::min<size_t>(room, pages > 1 ? pages - 1 : 0);
  size_t made = 0;
  while (made < room && kept_sets[made]) ++made;
  return room > made && psram_free() < KEEP_RESERVE ? made : room;
}

// A card and everything it made goes: what it drew, what its face kept, its objects.
inline void drop_card(Widgets &w) {
  end_extra(w);
  if (captured_slider && (captured_slider == w.slider || captured_slider == w.control_slider)) {
    captured_slider = nullptr;
    slider_changed = false;
  }
  if (w.tile) lv_obj_delete(w.tile);
  w = Widgets{};
}

// A kept set the board no longer needs (fewer pages, or a smaller limit) goes, cards and all.
inline void release_kept(size_t from) {
  for (size_t i = from; i < kept_sets.size(); ++i) {
    if (!kept_sets[i]) continue;
    for (auto &w : *kept_sets[i]) drop_card(w);
    kept_sets[i]->~CardSet();
    kept_free(kept_sets[i]);
    kept_sets[i] = nullptr;
    shelf.entries[i] = kept_pages::Shelf::Entry{};
  }
}

// Told when the grid changed (packages/core.yaml: the Screen layout sensor says so at once).
SD_GLOBAL std::function<void()> grid_changed;
// Another grid for the way the glass hangs now, sent by ESP Screens with a layout (firmware 0.53.0+,
// page_receiver.cpp): every card goes, the kept ones too, as each was measured in a cell of the old grid, and the cards
// of the new one are made, all under the loading screen the layout brings. The caller has closed what was open
// (cancel_layout_input). The screen keeps the grid for its next start and reports it in its hello.
inline void regrid(size_t columns, size_t rows) {
  if (columns == grid.columns && rows == grid.rows) return;
  shelf.forget();
  release_kept(0);
  for (auto &w : widgets) drop_card(w);
#ifdef SD_MOD_SECTIONS
  ::sections::forget();
#endif
  grid = Grid{columns, rows};
  chosen_grids[canvas_upright ? 1 : 0] = grid;
  save_grids();
  grid_cells();
  make_cells(cell_icon_font, cell_circle);
  ESP_LOGI("grid", "grid %u x %u (%s)", (unsigned) columns, (unsigned) rows,
           canvas_upright ? "standing up" : "lying down");
  if (grid_changed) grid_changed();
}

inline CardSet *new_card_set() {
  void *memory = kept_allocate(sizeof(CardSet));
  if (!memory) return nullptr;
  auto *set = new (memory) CardSet();
  const Widgets *like = nullptr;
  for (const auto &w : widgets)
    if (w.tile) {
      like = &w;
      break;
    }
  if (!like) {
    set->~CardSet();
    kept_free(memory);
    return nullptr;
  }
  for (size_t i = 0; i < CELLS_MAX; ++i)
    if (widgets[i].tile) make_card((*set)[i], i, *like);
  return set;
}

// `page` goes on the glass: its kept set comes back (or a set is made, or the page shown longest ago gives its cards
// up), and the cards on the glass go onto the shelf for the page leaving. What has to be drawn is in the answer.
inline kept_pages::Visit keep_page(int page, uint32_t leaving_synced) {
  shelf.capacity = kept_capacity();
  release_kept(shelf.capacity);
  auto visit = shelf.visit(page, applied_page, leaving_synced);
  if (visit.entry == kept_pages::NONE) return {};
  auto *&set = kept_sets[visit.entry];
  if (visit.build) {
    set = new_card_set();
    if (!set) {
      shelf.entries[visit.entry] = kept_pages::Shelf::Entry{};
      return {};
    }
    ESP_LOGI("kept", "cards made for another kept page (%u of %u), PSRAM free %u B", (unsigned) visit.entry + 1,
             (unsigned) shelf.capacity, (unsigned) psram_free());
  }
  for (size_t i = 0; i < CELLS_MAX; ++i) {
    std::swap(widgets[i], (*set)[i]);
    lv_obj_t *card = (*set)[i].tile;
    if (!card) continue;
    // A card on the shelf keeps the size the grid gave it, as its own: LVGL forgets a grid's size when a picture is
    // made or put in the card (lv_obj_refresh_self_size), and the grid passes over a hidden card, so one that got its
    // cover there fell back to its own 1 x 1 and the next round asked for a cover of that size (docs/KEPT_PAGES.md).
    lv_obj_set_size(card, lv_obj_get_width(card), lv_obj_get_height(card));
    lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);
  }
  return visit;
}

inline unsigned kept_count() { return (unsigned) shelf.pages(); }
// The picture a card's own face draws beside its picture object (a robot's map on its larger tile, the cover of a
// player that takes the page over), for the store's count.
inline lv_obj_t *face_picture(const Widgets &w) {
#ifdef SD_MOD_TAKEOVER
  if (auto *cover = media_show_view::picture(w)) return cover;
#endif
#ifdef SD_MOD_VACUUM_CARD
  return vacuum_face::picture(w);
#else
  (void) w;
  return nullptr;
#endif
}

// Nothing kept shows what it did (another layout): the sets stay for the pages to come, their cards drawn anew.
// What a card drew of its own goes now (its custom parts, their points, a calendar's events, a meter's texts): a card
// that next shows a tile without custom parts only hides them (hide_extra, made for paging a slot back and forth), so
// over a few layouts every kept card held a hidden one, and on a 4-inch Guition two pages added and taken away took
// the memory inside the chip from 49 to 20 KB until layouts were refused (2026-10-13). The card itself stays.
inline void forget_kept() {
  shelf.forget();
#ifdef SD_MOD_SECTIONS
  // A new layout's sections are drawn anew when their pages are placed.
  ::sections::forget();
#endif
  for (auto *set : kept_sets)
    if (set)
      for (auto &w : *set) {
        end_extra(w);
        w.index = grid.max_tiles();
        w.paint_again();
        w.art_key.clear();
#if LV_USE_IMAGE
        // Their pictures go with what they showed: a picture object still pointing at a copy counts as drawing it, and
        // the store frees nothing a card draws, so the old layout's pictures stayed beside the new ones until the set
        // showed another page (GitHub #183). The cards are drawn anew with their own.
        for (lv_obj_t *picture :
             {w.picture, w.drawn == Drawn::MEDIA ? w.parts[media_part::PICTURE] : nullptr, face_picture(w)})
          if (picture) {
            lv_image_set_src(picture, nullptr);
            lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);
          }
        plugin_host::picture_let_go(w, nullptr);
        w.cover_shown.clear();
#endif
      }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
