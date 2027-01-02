#pragma once
// A scene's tile in the colours of its lamps (module scene_tiles, docs/SCENES.md): the display Disc gives them to the
// disc its sign stands on, the display Colours to the whole card. It stays the standard tile in every size: the same
// places, words and controls. This only lays the colours under them (scene_colours.h) and gives the words the ink that
// reads there (ground_ink.h). module_scene_colours.cpp, a unit of its own, does both.
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef SD_MOD_SCENE_TILES
#include <cstdint>
#include "lvgl.h"

namespace runtime_tiles {
struct Widgets;
struct Tile;
namespace scene_tiles {
enum Coat : uint8_t { PLAIN, DISC, CARD };
// What of this card takes its scene's colours. Plain where the app knows no colours of it (a scene of a Hue bridge),
// where Home Assistant does not answer, and on a card that is drawn as something else.
Coat coat_of(const Widgets &w, const Tile &t);
// After the card is laid out and painted as any other (paint_card): its colours and its ink, or neither.
void dress(Widgets &w, const Tile &t);
// Whether the colours lie over this whole card: no band of one colour goes over them (media_card_lvgl.h).
bool coloured(const lv_obj_t *card);
}  // namespace scene_tiles
}  // namespace runtime_tiles
#endif
