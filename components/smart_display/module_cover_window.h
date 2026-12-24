#pragma once
// A cover drawn as a window (module cover_window, docs/COVERS.md): the picture behind one window on the glass, for the
// styles Window and Real. cover_scene.h works the pixels out, this keeps them in PSRAM and hands them to LVGL; what a
// window shows and how it moves is cover_view_lvgl.h's. A lite screen has neither and draws its covers flat.
#include <cstdint>
#include "cover_look.h"
#include "lvgl.h"

namespace cover_window {
struct Picture;
struct Shown {
  cover_look::Kind kind;
  cover_look::Way way;
  cover_look::Style style;
  cover_look::Light light;
  uint32_t fabric, ground;  // the cloth's own colour (0: the style's), and the colour of the card under it
  int radius;
  float covered, tilt, velocity, phase;
  bool slats = false;  // the slats alone, from near by: what turns them
  bool quick = false;  // it moves on a large glass: drawn a little coarser, and whole again at rest
};

// What the caller lays over the picture: where the moving edge stands, in pixels of the picture, and the rings.
struct Marks {
  cover_look::Track track;
  float middle = 0;  // the handle's place across the way it moves
  float gauge = 0, gauge_from = 0,
        gauge_to = 0;                // the rail beside the slats their handle runs along (its width, 0 for none)
  float line_from = 0, line_to = 0;  // the opening the target's line crosses
  int ring = 0, ring_y = 0, rings = 0;
  float ring_x[40]{};
};

// Draws it in `area`; makes the picture on the first call and again when its size, light or look changed. False when
// the board has no memory left for it: the caller then draws the cover flat. `marks` is filled either way it returns
// true.
bool draw(Picture *&p, lv_layer_t *layer, const lv_area_t &area, const Shown &shown, Marks &marks);
// Where its edge runs at a size, without drawing.
Marks marks(int w, int h, const Shown &shown);
// Which parts of the picture are others from one moment to the next, in pixels of it: how many (of two at most), or -1
// for all of it. A large glass is spared what did not change: the view between two halves, the wall.
int changed(int w, int h, const Shown &before, const Shown &now, lv_area_t *parts);
void release(Picture *&p);
}  // namespace cover_window
