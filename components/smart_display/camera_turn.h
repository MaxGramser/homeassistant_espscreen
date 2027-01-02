#pragma once
// How far the screen's own camera turns its picture to stand upright, clockwise (plugin API 0.19,
// tessera::camera_turn), worked out from three facts: how the board mounts the sensor against the glass (`orientation`,
// CAMERA_ORIENTATION in the board file: what its picture needs while the screen lies down as built,
// packages/core.yaml), LVGL's rotation now
// (`turn`, glass::turn, clockwise) and the rotation that lays the glass out lying down (`landscape`,
// ROTATION_LANDSCAPE). The camera looks at who stands before the glass, so it hangs as the glass does: when the pages
// turn on the glass to stand upright, its picture turns as far, the same way. The answer is 0, 90, 180 or 270. Pure, so
// a PC tests it (tests/test_camera_turn.cpp).
namespace camera_turn {

inline int degrees(int orientation, int turn, int landscape) {
  const int all = (((orientation + turn - landscape) % 360) + 360) % 360;
  return all / 90 * 90;
}

}  // namespace camera_turn
