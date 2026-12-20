#pragma once

#include "esphome/components/display/display_buffer.h"
#include <LovyanGFX.hpp>

namespace esphome::elecrow_parallel16 {

class ElecrowLGFX : public lgfx::LGFX_Device {
 public:
  ElecrowLGFX();

 private:
  lgfx::Panel_ILI9488 panel_;
  lgfx::Bus_Parallel16 bus_;
};

class ElecrowParallel16Display : public display::DisplayBuffer {
 public:
  void set_dimensions(int width, int height);
  void setup() override;
  void update() override;
  void dump_config() override;
  void fill(esphome::Color color) override;
  float get_setup_priority() const override { return setup_priority::HARDWARE; }
  display::DisplayType get_display_type() override { return display::DisplayType::DISPLAY_TYPE_COLOR; }

 protected:
  void draw_absolute_pixel_internal(int x, int y, esphome::Color color) override;
  void draw_pixels_internal(int x_start, int y_start, int w, int h, const uint8_t *ptr,
                            display::ColorBitness bitness, bool big_endian,
                            int x_offset, int y_offset, int x_pad) override;
  int get_width_internal() override;
  int get_height_internal() override;

 private:
  ElecrowLGFX tft_;
  int width_{480};
  int height_{320};
};

}  // namespace esphome::elecrow_parallel16
