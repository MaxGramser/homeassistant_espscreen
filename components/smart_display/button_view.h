#pragma once
// A button tile on the glass (docs/BUTTON.md): its key, the push into its foot, and what stands on its face. Compiled on
// its own (button_view.cpp says why); runtime_tiles calls these.
#include <cstddef>
#include <string>
#include "lvgl.h"

namespace runtime_tiles {
struct Widgets;
struct Tile;
}

namespace button_view {
// The depth of a key's foot: a bold key (and pure white or black) stands a little higher on it.
int foot_of(bool strong);
// Lays out a button's icon, name and second line (`value`) on its key's face, in the card's content box; `title_height`
// becomes the height of the name's font, which a key two rows tall may take larger.
void layout(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, const std::string &value, int content_w, int content_h,
            int &title_height, int value_height);
// Its colours: no card around it, no card's shade under a finger, its words and icon in the ink its key reads with.
void paint(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, bool strong);
// The card's draw event (LV_EVENT_DRAW_MAIN_END) and its press (PRESSED, RELEASED, PRESS_LOST); user data: the slot.
void draw(lv_event_t *e);
void press(lv_event_t *e);
// A tap or a hold on button tile `index` (tile_tap_lvgl.h), and whether it waits for the second tap of Ask first.
void pressed(size_t index, bool hold);
bool asking(size_t index);
}  // namespace button_view
