#include "elecrow_parallel16.h"
#include "esphome/core/log.h"

namespace esphome::elecrow_parallel16 {

static const char *const TAG = "elecrow_parallel16";

ElecrowLGFX::ElecrowLGFX() {
  {
    auto config = this->bus_.config();
    config.port = 0;
    config.freq_write = 80000000;
    config.pin_wr = 18;
    config.pin_rd = 48;
    config.pin_rs = 45;
    config.pin_d0 = 47;
    config.pin_d1 = 21;
    config.pin_d2 = 14;
    config.pin_d3 = 13;
    config.pin_d4 = 12;
    config.pin_d5 = 11;
    config.pin_d6 = 10;
    config.pin_d7 = 9;
    config.pin_d8 = 3;
    config.pin_d9 = 8;
    config.pin_d10 = 16;
    config.pin_d11 = 15;
    config.pin_d12 = 7;
    config.pin_d13 = 6;
    config.pin_d14 = 5;
    config.pin_d15 = 4;
    this->bus_.config(config);
    this->panel_.setBus(&this->bus_);
  }

  {
    auto config = this->panel_.config();
    config.pin_cs = -1;
    config.pin_rst = -1;
    config.pin_busy = -1;
    config.memory_width = 320;
    config.memory_height = 480;
    config.panel_width = 320;
    config.panel_height = 480;
    config.offset_x = 0;
    config.offset_y = 0;
    config.offset_rotation = 2;
    config.dummy_read_pixel = 8;
    config.dummy_read_bits = 1;
    config.readable = true;
    config.invert = false;
    config.rgb_order = false;
    config.dlen_16bit = true;
    config.bus_shared = true;
    this->panel_.config(config);
  }
  this->setPanel(&this->panel_);
}

void ElecrowParallel16Display::set_dimensions(int width, int height) {
  this->width_ = width;
  this->height_ = height;
}

void ElecrowParallel16Display::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Elecrow 3.5-inch ILI9488 parallel16 display");
  this->tft_.begin();
  this->tft_.setRotation(1);
  this->tft_.fillScreen(0);
  ESP_LOGCONFIG(TAG, "  Dimensions: %dx%d", this->width_, this->height_);
}

void ElecrowParallel16Display::update() {
  // LVGL writes each changed block directly through draw_pixels_internal().
}

void ElecrowParallel16Display::fill(esphome::Color color) {
  const uint16_t rgb = lgfx::LGFXBase::color565(color.r, color.g, color.b);
  this->tft_.startWrite();
  this->tft_.setAddrWindow(0, 0, this->width_, this->height_);
  this->tft_.pushBlock(rgb, static_cast<uint32_t>(this->width_ * this->height_));
  this->tft_.endWrite();
}

void ElecrowParallel16Display::draw_absolute_pixel_internal(int x, int y, esphome::Color color) {
  const uint16_t rgb = lgfx::LGFXBase::color565(color.r, color.g, color.b);
  this->tft_.startWrite();
  this->tft_.writePixel(x, y, rgb);
  this->tft_.endWrite();
}

void ElecrowParallel16Display::draw_pixels_internal(int x_start, int y_start, int w, int h,
                                                     const uint8_t *ptr, display::ColorBitness bitness,
                                                     bool big_endian, int x_offset, int y_offset, int x_pad) {
  if (w <= 0 || h <= 0)
    return;

  if (rotation_ != display::DISPLAY_ROTATION_0_DEGREES || bitness != display::COLOR_BITNESS_565 ||
      this->is_clipping()) {
    display::Display::draw_pixels_internal(x_start, y_start, w, h, ptr, bitness, big_endian,
                                           x_offset, y_offset, x_pad);
    return;
  }

  const int stride = x_offset + w + x_pad;
  this->tft_.startWrite();
  for (int row = 0; row < h; ++row) {
    const auto *line = ptr + ((y_offset + row) * stride + x_offset) * 2;
    this->tft_.setAddrWindow(x_start, y_start + row, w, 1);
    this->tft_.writePixels(reinterpret_cast<const uint16_t *>(line), w, !big_endian);
  }
  this->tft_.endWrite();
}

int ElecrowParallel16Display::get_width_internal() {
  return this->width_;
}

int ElecrowParallel16Display::get_height_internal() {
  return this->height_;
}

void ElecrowParallel16Display::dump_config() {
  ESP_LOGCONFIG(TAG, "Elecrow 3.5-inch ILI9488 parallel16 display");
  ESP_LOGCONFIG(TAG, "  Dimensions: %dx%d", this->width_, this->height_);
  ESP_LOGCONFIG(TAG, "  WR: GPIO18  RD: GPIO48  DC/RS: GPIO45");
  ESP_LOGCONFIG(TAG, "  D0-D15: GPIO47,21,14,13,12,11,10,9,3,8,16,15,7,6,5,4");
}

}  // namespace esphome::elecrow_parallel16
