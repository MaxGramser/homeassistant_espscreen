#pragma once
// A finger from afar (docs/TESTING.md, "A finger from afar"): a tap, a hold or a drag on a real board without anybody
// at the glass, for a test that reads the glass back with glass_part. Only while Debug mode is on. It goes the way a
// real one goes: the shared touch input hears it (the standby, the tap guard, the edge swipe), and LVGL reads it from
// its input device in place of the panel. Knows nothing of tiles or pages. Proven by hand, on a board.
#include <algorithm>
#include "runtime_tiles.h"

namespace test_finger {
struct Path {
  int x, y, to_x, to_y;
  uint32_t ms, began;
};

inline Path path{};
inline lv_timer_t *timer = nullptr;  // while a finger is down
inline lv_indev_read_cb_t panel_read = nullptr;
inline lv_point_t at{};  // where it is, on the screen as LVGL has it
constexpr uint32_t STEP_MS = 20;
constexpr int CONTACT = 0;

inline void read(lv_indev_t *input, lv_indev_data_t *data) {
  panel_read(input, data);
  if (!timer) return;
  data->state = LV_INDEV_STATE_PRESSED;
  data->point = at;
}

inline void step(lv_timer_t *) {
  namespace input = runtime_tiles::touch_input;
  const uint32_t gone = std::min(lv_tick_elaps(path.began), path.ms);
  int x = path.x + (path.to_x - path.x) * int(gone) / int(path.ms);
  int y = path.y + (path.to_y - path.y) * int(gone) / int(path.ms);
  input::moved(x, y, CONTACT, 2);
  input::screen_point(x, y);
  at = {x, y};
  if (gone < path.ms) return;
  lv_timer_delete(timer);
  timer = nullptr;
  input::released();
}

// Down at (`x`, `y`), in a straight line to (`to_x`, `to_y`) in `ms`, and up. In the panel's own coordinates, as
// glass_part reads them.
inline void touch(int x, int y, int to_x, int to_y, int ms) {
  lv_indev_t *input = lv_indev_get_next(nullptr);
  if (!settings_screen::debug_mode || !input || timer) {
    ESP_LOGW("touch", "no finger from afar: %s", timer ? "one is down" : "Debug mode is off");
    return;
  }
  if (lv_indev_get_read_cb(input) != read) {
    panel_read = lv_indev_get_read_cb(input);
    lv_indev_set_read_cb(input, read);
  }
  path = {x, y, to_x, to_y, uint32_t(std::clamp(ms, 40, 5000)), lv_tick_get()};
  runtime_tiles::touch_input::pressed(x, y, CONTACT, false);
  runtime_tiles::touch_input::screen_point(x, y);
  at = {x, y};
  timer = lv_timer_create(step, STEP_MS, nullptr);
}
}  // namespace test_finger
