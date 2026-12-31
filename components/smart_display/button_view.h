#pragma once
// A button tile on the glass (docs/BUTTON.md): its key, the push into its edge, and what stands on its face. Compiled
// on its own (button_view.cpp says why); runtime_tiles calls these.
#include <cstddef>
#include <string>
#include "lvgl.h"

namespace runtime_tiles {
struct Widgets;
struct Tile;
}  // namespace runtime_tiles

namespace button_view {
// The depth of the low edge a key stands on, half a millimetre of glass (button_view.cpp).
int foot_of();
// Lays out a button's icon, name and second line (`value`) on its key's face, in the card's content box; `title_height`
// becomes the height of the name's font, which a key two rows tall may take larger.
void layout(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, const std::string &value, int content_w,
            int content_h);
// Its colours: no card around it, no card's shade under a finger, its words and icon in the ink its key reads with.
void paint(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, bool strong);
// The card's draw event (LV_EVENT_DRAW_MAIN_END) and its press (PRESSED, RELEASED, PRESS_LOST); user data: the slot.
void draw(lv_event_t *e);
void press(lv_event_t *e);
// Stands a sunk key up at once, its movement ended: a card that becomes another tile or goes onto the shelf
// (kept_pages_lvgl.h), where the movement would go on in the card that took its slot.
void stand(runtime_tiles::Widgets &w);
// The colour a line on a key's face stands on (a rolling name's soft ends, marquee_edges): the face, which the key
// draws itself under a card without a ground of its own, as it stands under a finger now. False for a line on any other
// card.
bool face_under(lv_obj_t *label, lv_color_t &ground);
// A tap or a hold someone chose for tile `index`, a button's or any other's (tile_tap_lvgl.h), and whether it waits for
// the second tap of Ask first.
void pressed(size_t index, bool hold);
bool asking(size_t index);
// "Tap again" over a card that shows no second line to say it on (a clock, a picture, a meter); taken away as soon as
// the card is drawn without a question. Called at the end of every card's drawing (render_slot).
void ask_sign(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t);
}  // namespace button_view
