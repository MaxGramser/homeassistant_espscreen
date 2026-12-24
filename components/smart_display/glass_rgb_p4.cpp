// An RGB panel on an ESP32-P4: more time for the refill of its bounce buffers.
//
// The panel reads the frame buffer through two bounce buffers in internal RAM, and an interrupt refills the one while
// the other goes out. ESPHome's mipi_rgb makes each ten lines, half a millisecond on an 800-pixel panel at 16 MHz, and
// a cache write-back holds the interrupts off for up to 0.6 ms (glass_dsi_refresh.cpp). One refill that comes too late
// loses its turn, and from then on every refill writes the buffer that is going out: the first line of each block is
// an old one, over the whole picture. On an ESP32-S3 the driver finds that at the next VBlank and starts its DMA again;
// on a P4 ESP-IDF has no such restart (esp_lcd_panel_rgb.c, RGB_LCD_NEEDS_SEPARATE_RESTART_LINK), so it stays until the
// screen restarts. Forty lines give a refill two milliseconds, for 128 KB of internal RAM on an 800-pixel panel.
//
// The wrap (-Wl,--wrap=esp_lcd_new_rgb_panel) is there only on a P4 with a mipi_rgb display (engine_build.py).
#include "esphome/core/defines.h"
#if defined(RGB_REFILL_P4)
#include <esp_lcd_panel_rgb.h>

static constexpr size_t REFILL_LINES = 40;

extern "C" esp_err_t __real_esp_lcd_new_rgb_panel(const esp_lcd_rgb_panel_config_t *config,
                                                  esp_lcd_panel_handle_t *made);
extern "C" esp_err_t __wrap_esp_lcd_new_rgb_panel(const esp_lcd_rgb_panel_config_t *config,
                                                  esp_lcd_panel_handle_t *made) {
  // The two buffers take turns, so a frame is an even number of them; a panel of another height keeps its own size.
  if (!config || config->bounce_buffer_size_px == 0 || config->timings.v_res % (2 * REFILL_LINES) != 0)
    return __real_esp_lcd_new_rgb_panel(config, made);
  esp_lcd_rgb_panel_config_t own = *config;
  own.bounce_buffer_size_px = config->timings.h_res * REFILL_LINES;
  return __real_esp_lcd_new_rgb_panel(&own, made);
}
#endif
