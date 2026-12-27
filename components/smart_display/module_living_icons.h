#pragma once
// Icons that move on the glass (module living_icons, docs/MOTION.md "An icon that moves"): a label of one icon comes to
// life while what it stands for is at work, and the chosen mode's pill slides along a thermostat's bar. living_icon.h
// has the drawings; this says which label moves, when, and gives them to LVGL. A lite screen has neither: its icons are
// the font's and its pill stands where it was chosen.
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef SD_MOD_LIVING_ICONS
#include <cstdint>
#include <string>
#include "lvgl.h"

namespace living_icons {
// `label` holds one icon. While `runs` it moves; when it stops, the icon finishes what it was doing and stands. A label
// with an icon that has no drawings of its own keeps its letter. Called with every paint of a card; a call that changes
// nothing costs a look in a short list.
void dress(lv_obj_t *label, bool runs);
// Whether this screen's pill slides: else a mode's own key carries its colour.
bool slides();
// The pill of a thermostat's bar stands under `keys[chosen]` (-1: no mode), slid there from where it was. It is drawn
// by `track`, behind the keys, and the keys' icon and word take `on` as it comes under them, `off` beside it.
void pill(lv_obj_t *track, const std::string &entity, lv_obj_t *const *keys, int count, int chosen, uint32_t colour,
          uint32_t on, uint32_t off);
}  // namespace living_icons
#endif
