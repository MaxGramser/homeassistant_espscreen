#pragma once
// One picture that turns into the next (docs/MOTION.md, "A dissolve"): a part of the glass mixes from what it shows
// into what it is about to show, on the glass itself, where LVGL would draw both pictures again for every step.
//
// What it knows: LVGL's objects, the glass and the picture engine's mix. What it does not: photos, plugins, boards. On
// a screen whose engine cannot mix (neither an ESP32-P4 nor an ESP32-S3 with pictures), or that cannot now, the change
// is made at once.
#include <cstdint>
#include <functional>
#include "lvgl.h"

namespace dissolve {

// Makes `change`, which gives `part` its next look, and lets the glass go over to it in `ms`. `part` is opaque all over
// (a picture in its place); `within` is the object that holds it and what lies over it (a clock, a line of words),
// which goes along. On the main loop. Another one that runs is finished first.
void run(lv_obj_t *part, lv_obj_t *within, uint32_t ms, const std::function<void()> &change);
// The one that runs stands at its end at once: before something else writes the glass past LVGL.
void finish();

}  // namespace dissolve
