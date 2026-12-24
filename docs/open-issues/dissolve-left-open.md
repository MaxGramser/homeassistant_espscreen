# What the photo dissolve left open

Since 2026-12-13 (docs/MOTION.md, "A dissolve"; `components/smart_display/dissolve.cpp`).

## What we know

- Measured on a Guition 4.3 (ESP32-P4) and a Guition 4848S040 (ESP32-S3). On the S3 a tap took the screensaver away before,
  during and after a dissolve and while a photo was decoded.
- A review found that a dissolve without room for its two looks left LVGL's count of who keeps it quiet
  (`lv_display_enable_invalidation`) two too high, for good. Fixed the same day: the calls come in pairs, only when both
  looks were taken.

## Open

1. **No test on a PC holds that count.** `dissolve.cpp` is built only where a picture engine is (an ESP32-P4 or an
   ESP32-S3), so neither the C++ tests nor the host render run it. The experiment: give the host render the CPU's mix
   (`picture_mix.h`) and a frame buffer behind `glass::frame_buffer()`, run a dissolve that has no memory, and check that
   `lv_display_is_invalidation_enabled` is false inside the next `screen_motion::quietly`.
2. **A tap during a real dissolve on an ESP32-P4** has not been tried on glass, only breaking one off by an action.
3. **A 10-inch glass** has 2.7 times the pixels of the 4.3. How long a step takes there was never measured; by the pixels
   alone it would be 25 to 30 ms. Without memory for it the photo changes at once.

## Pointers

`take()`, `end()` and `drawn_over()` in `dissolve.cpp`; `picture_engine::mix`; `tests/test_picture_mix.cpp`.
