#pragma once
// A kind of card: what a tile's card is, as one row of the register (card_kinds_lvgl.h), and the room it is built in.
//
// A kind says when it stands, how it is built and what it needs around it; opening, painting, the back key and closing
// are the same for all of them (detail_show_lvgl.h). A card that is a whole page of its own (a calendar, a to-do list)
// gives `open` instead of `build` and draws its top bar itself.
//
// What it knows nothing of: any one card.
// What proves it: tests/test_card_kinds.py (every card in the register once).
#include <string>
#include "detail_bar.h"
#include "lvgl.h"
#include "overlay_card.h"
#include "runtime_model.h"
#include "ui_scale.h"

namespace runtime_tiles {
// The room a card is built in: its tile, the size its content has under the top bar, and that bar.
struct CardPage {
  Tile &t;
  unsigned index;              // the tile's, or SENSOR_DETAIL
  int columns, width, height;  // how many columns stand in `width`, which overlay_card::frame gave the card
  detail_bar::Bar bar;
  int pad = overlay_card::pad();
#if SCREEN_ROUND
  int top = std::max(ui::px(ui::large() ? 100 : 62), detail_bar::bottom() + ui::px(ui::large() ? 10 : 6));
#else
  int top = ui::px(ui::large() ? 100 : 62);  // where the content starts under a state line of its own
#endif
};

struct CardKind {
  bool (*shows)(const Tile &);
  // One of the two: the whole glass from `root` on, or the content of a card under the top bar that every card has.
  void (*open)(lv_obj_t *root, Tile &t, unsigned index) = nullptr;
  void (*build)(const CardPage &page) = nullptr;
  overlay_card::Kind room = overlay_card::controls;
  overlay_card::Kind (*room_for)(const Tile &) = nullptr;  // where the room depends on the tile
  int (*columns)(const Tile &) = nullptr;        // two where the stack asks for more height than the glass has
  std::string (*title)(const Tile &) = nullptr;  // the bar's words where they are not the tile's name
  bool own_state = false;                        // it draws its state itself: no line under the name
  void (*start)(const Tile &) = nullptr;         // it opens, and is not built again while it is open
  void (*tick)(Tile &) = nullptr;                // four times a second while it is open
  bool (*back)() = nullptr;                      // the back key went back inside the card; false: the card closes
  void (*forget)() = nullptr;                    // its objects are gone: another card is built, or itself again
  void (*closed)() = nullptr;                    // a card closed, whichever it was
};
}  // namespace runtime_tiles
