#pragma once
// Two tiles that are what they show (module scene_tiles, docs/SCENES.md): a light's card filled with its light, as far
// as it is dimmed (the display Glow, light_glow.h), and a weather card that is the sky outside (the display Sky,
// weather_sky.h). A choice of the tile; every other display stays as it was. This says what runtime_tiles.h reaches of
// it; module_scene_tiles.cpp, a compilation unit of its own, paints them and takes the finger. A lite screen has
// neither, and the app sends it the standard tile. The same sky is a face of the screensaver's clock
// (docs/SCREENSAVER.md). The WebAssembly preview and the host tests have no defines.h.
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef SD_MOD_SCENE_TILES
#include <string>
#include "lvgl.h"

namespace runtime_tiles {
struct Widgets;
struct Tile;
struct SaverFace;
namespace scene_tiles {
// Whether this tile is drawn as one: its display says so, and the glass moves (a glass of ink has neither).
bool shows(const Tile &t);
// The part of the card that breathes while the lamp is waited for (wait_sign_lvgl.h): a sheet of glass over its icon,
// whose strength the icon is drawn at.
constexpr int SIGN = 1;
// Into the slot's extra layer, over the whole card; `value` is the tile's second line, in words.
void render(Widgets &w, const Tile &t, const std::string &value, int content_w, int content_h);
// A page took the glass: its skies go on at once, and the clouds are worked out before a page with one is opened.
void turned();
// The sky over the whole of the screensaver's glass, under what stands on it (SaverFace::SKY). Called again for every
// minute and every word of the app: the same sky goes on.
void saver(lv_obj_t *root, const SaverFace &face);
// The skies laid straight onto the glass so far, and the microseconds they took: LVGL's own count has none of them.
struct Laid {
  uint32_t pictures = 0, us = 0;
};

extern Laid laid;
// Every one on the glass, for the renders and a diagnosis: "clock=1 tag:kind:x,y,w,h:level:moves;...".
std::string describe();
}  // namespace scene_tiles
}  // namespace runtime_tiles
#endif
