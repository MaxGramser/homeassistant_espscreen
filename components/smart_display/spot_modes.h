#pragma once
// The choice a thermostat's key on the console opens (docs/PAGES.md "The console and the widget column"): off and every
// mode the device has, as round keys on a card over the page, close to the ring they are for. One tap sets it and the
// card goes. What it knows nothing of: the ring, which only says where its key stands.
#include <cstddef>

#include "rect.h"

namespace spot_modes {
// Opens for the tile at `index`, its card near the key `foot` on the glass (mode_menu.h says where). False where there
// is nothing to choose between; a tap on the key then does what the device's power key does.
bool open(size_t index, const ui::Rect &foot);
void close();
bool visible();
// The tile was drawn again: the choice shows what it says now.
void follow(size_t index);
}  // namespace spot_modes
