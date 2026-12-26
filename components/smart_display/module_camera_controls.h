#pragma once
// A camera's controls in its full view (module camera_controls, tier full; docs/CAMERA.md, "Controls"): what
// runtime_tiles.h reaches of it. The app finds what the camera's device is steered and switched with (camera_card.py)
// and sends it as the `cc` block of the camera's state message (camera_controls.h); the full view (camera_open) then
// lays a panel beside or under the picture: the directions as a pad, the zoom, the day and night mode, the saved
// positions and the camera's switches. The picture keeps a room of its own that nothing of LVGL lies over, since a
// live picture is written to the glass past LVGL (live_view.h), as the view of a ring does (the doorbell module).
// The rest is module_camera_controls.cpp, a compilation unit of its own; a lite screen has neither.
#include "esphome/core/defines.h"
#ifdef SD_MOD_CAMERA_CONTROLS
#include <string>
#include "lvgl.h"
#include "live_view.h"

namespace runtime_tiles {
namespace camera_panel {
// Whether a camera opened full screen gets the panel: its tile has the block, with something in it, and the panel on.
bool wanted(const std::string &entity);
// The view has its panel (from build to closing).
bool shown();
bool back();
bool resting();
bool opens_resting(
    const std::string &entity);  // a camera unavailable under its privacy mode opens into the privacy room  // the
                                 // privacy room holds the picture's room: no live stream there
int bar_keys();  // the keys it put at the right of the view's bar: the sound key and the spinner stand beside them
void bare(lv_obj_t *root,
          const std::string &entity);  // camera_open without the panel: fullscreen, its key back  // the bar's back
                                       // key: a page of the panel returns (true), else the view closes
void build(lv_obj_t *root, const std::string &entity);  // camera_open: the panel, under the top bar
live_view::Rect area();                                 // the room of its picture (live_area, camera_request)
void picture_shown(lv_obj_t *picture);                  // a still: into that room
void closing();                                         // camera_close: a held direction stops, the parts are gone
}  // namespace camera_panel
}  // namespace runtime_tiles
#endif
