#pragma once
// How high the keys of a card are: three sizes, one for each thing a key can be. A card takes one of these and adds
// no size of its own, so two keys that do as much are as large on every card.
//
// It knows the look's scale (ui_scale.h) and nothing of LVGL or of a card. A key that grows with its room (the lock's,
// the - and + of a thermostat, a remote's) starts from one of these. A tile's own keys are a chip that grows on large
// glass (ui::grown_key). The test is tests/test_key_sizes.cpp; docs/RESPONSIVE.md, "Three sizes of key", has the table.
#include <algorithm>
#include "ui_scale.h"

namespace kit {
// What a card is about: the top bar's round keys, a cover's arrows, play, start and dock, OK. 11 mm on large glass,
// where the hand comes from further away.
inline int main_key() {
  return std::max({ui::px(ui::large() ? 60 : 40), ui::large_glass() ? ui::mm(11) : 0, ui::touch_min()});
}

// One of a list, a row as wide as the card: an option, a routine; and what stands beside the main key: next, previous.
inline int row_key() { return std::max(ui::px(ui::large() ? 52 : 36), ui::touch_min()); }
// One of a few beside each other: a mode, a period, a room; and the key on a tile.
inline int chip() { return std::max(ui::px(ui::large() ? 48 : 34), ui::touch_min()); }
// A row of choices on one track (kit::segments): a chip that small glass draws lower than a finger, for what the row is
// under needs the height more; the row takes the finger past its edges.
inline int choices() { return ui::px(ui::large() ? 48 : 34); }
}  // namespace kit
