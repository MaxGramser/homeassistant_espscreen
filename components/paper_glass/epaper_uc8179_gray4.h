#pragma once
// The reTerminal E1001's panel (a UC8179, the Waveshare 7.5-inch V2's) in four greys: the driver class of the epaper_spi
// model seeed-reterminal-e1001-gray4 (gray4.py; docs/PAPER.md, "Four greys"). Built only where a board names that
// model, which sets USE_EPAPER_UC8179_GRAY4.
//
// The buffer holds two bits a pixel, 0 for black to 3 for white, as ESPHome's own driver of four greys on the SSD1677
// does (color_to_gray4: the same four bands the paper glass's ink step writes the middles of). A refresh sends it as two
// planes of one bit, the old (DTM1, 0x10) and the new (DTM2, 0x13), a 1 being dark in each, after Waveshare's
// EPD_7IN5_V2_Display_4Gray:
//
//   grey        new  old
//   0 black      1    1
//   1 dark       1    0
//   2 light      0    1
//   3 white      0    0
//
// and picks the panel's waveform of greys by the temperature it is told (0x5F; EPD_7IN5_V2_Init_4Gray). That waveform
// has no partial form, so every refresh is a whole one: the model takes full_update_every 1 only.
#include "esphome/core/defines.h"
#ifdef USE_EPAPER_UC8179_GRAY4
#include "esphome/components/epaper_spi/epaper_spi_ultrachip.h"

namespace esphome::epaper_spi {

class EPaperUC8179Gray4 : public EPaperUltraChip {
 public:
  EPaperUC8179Gray4(const char *name, uint16_t width, uint16_t height, const uint8_t *init_sequence,
                    size_t init_sequence_length)
      : EPaperUltraChip(name, width, height, init_sequence, init_sequence_length, DISPLAY_TYPE_GRAYSCALE, 2) {}

  void fill(Color color) override;
  void draw_pixel_at(int x, int y, Color color) override;

 protected:
  bool initialise(bool partial) override;
  bool transfer_data() override;
  void refresh_screen(bool partial) override;
  void power_on() override {}  // sent at the end of initialise(): the waveform registers and the data must follow it
  void power_off() override;
  // One plane's byte for 8 pixels: from two bytes of the buffer, the new plane's bit or the old one's of each.
  static uint8_t plane_byte(uint8_t first, uint8_t second, bool new_plane);
};

}  // namespace esphome::epaper_spi
#endif  // USE_EPAPER_UC8179_GRAY4
