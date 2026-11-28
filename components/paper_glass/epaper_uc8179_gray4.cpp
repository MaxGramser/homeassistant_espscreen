// The reTerminal E1001's panel in four greys (epaper_uc8179_gray4.h).
#include "esphome/core/defines.h"
#ifdef USE_EPAPER_UC8179_GRAY4
#include "epaper_uc8179_gray4.h"

#include <algorithm>

#include "esphome/components/epaper_spi/colorconv.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::epaper_spi {

static const char *const TAG = "epaper_spi.uc8179_gray4";

static constexpr uint8_t CMD_BOOSTER = 0x06;
// The temperature that picks the panel's waveform of four greys (Waveshare's EPD_7IN5_V2_Init_4Gray).
static constexpr uint8_t GREYS_TEMPERATURE = 0x5F;

uint8_t EPaperUC8179Gray4::plane_byte(uint8_t first, uint8_t second, bool new_plane) {
  uint8_t out = 0;
  for (const uint8_t source : {first, second}) {
    for (int shift = 6; shift >= 0; shift -= 2) {
      const uint8_t grey = (source >> shift) & 0x03;
      // A 1 is dark. The new plane: black and dark (0, 1). The old plane: black and light (0, 2).
      const bool dark = new_plane ? grey < 2 : (grey & 1) == 0;
      out = static_cast<uint8_t>((out << 1) | (dark ? 1 : 0));
    }
  }
  return out;
}

void EPaperUC8179Gray4::fill(Color color) {
  if (this->get_clipping().is_set()) {
    EPaperBase::fill(color);
    return;
  }
  const uint8_t grey = color_to_gray4(color);
  this->buffer_.fill(static_cast<uint8_t>(grey | (grey << 2) | (grey << 4) | (grey << 6)));
  this->mark_all_drawn_();
}

void HOT EPaperUC8179Gray4::draw_pixel_at(int x, int y, Color color) {
  if (!this->rotate_coordinates_(x, y))
    return;
  const uint8_t grey = color_to_gray4(color);
  const size_t at = static_cast<size_t>(y) * this->row_width_ + x / 4;
  const uint8_t shift = static_cast<uint8_t>(6 - 2 * (x % 4));  // the first pixel in the high bits
  const uint8_t before = this->buffer_[at];
  this->buffer_[at] = static_cast<uint8_t>((before & ~(0x03 << shift)) | (grey << shift));
}

bool EPaperUC8179Gray4::initialise(bool partial) {
  EPaperBase::initialise(partial);  // the model's init sequence
  this->command(CMD_POWER_ON);
  // The busy line asserts a moment after power-on; the state machine waits for it before TRANSFER_DATA.
  this->next_delay_ = 100;
  return true;
}

bool HOT EPaperUC8179Gray4::transfer_data() {
  const uint32_t start_time = millis();
  // A plane is one bit a pixel: half the buffer's two. The old plane goes first, then the new one.
  const size_t plane_length = this->buffer_length_ / 2;
  const size_t total = 2 * plane_length;
  if (this->current_data_index_ == 0) {
    ESP_LOGV(TAG, "Four greys");
    // EPD_7IN5_V2_Init_4Gray, after power-on: the data's polarity, the booster, and the waveform of greys.
    this->cmd_data(CMD_CDI, {0x10, 0x07});
    this->cmd_data(CMD_BOOSTER, {0x27, 0x27, 0x18, 0x17});
    this->cmd_data(CMD_CCSET, {0x02});
    this->cmd_data(CMD_TSSET, {GREYS_TEMPERATURE});
  }
  uint8_t bytes[MAX_TRANSFER_SIZE];
  while (this->current_data_index_ < total) {
    const bool new_plane = this->current_data_index_ >= plane_length;
    const size_t in_plane = this->current_data_index_ - (new_plane ? plane_length : 0);
    if (in_plane == 0) {
      this->command(new_plane ? CMD_DTM2 : CMD_DTM1);
    }
    this->start_data_();
    const size_t count = std::min(MAX_TRANSFER_SIZE, plane_length - in_plane);
    for (size_t i = 0; i != count; i++) {
      const size_t source = 2 * (in_plane + i);
      bytes[i] = plane_byte(this->buffer_[source], this->buffer_[source + 1], new_plane);
    }
    this->write_array(bytes, count);
    this->disable();
    this->current_data_index_ += count;
    if (this->current_data_index_ < total && millis() - start_time > MAX_TRANSFER_TIME)
      return false;  // the main loop runs, and the transfer goes on where it stopped
  }
  this->current_data_index_ = 0;
  return true;
}

void EPaperUC8179Gray4::refresh_screen(bool /*partial*/) {
  ESP_LOGV(TAG, "Refresh in four greys");
  this->command(CMD_REFRESH);
  // The busy line asserts a moment after the refresh command; a poll before it would read the panel as idle.
  this->next_delay_ = 100;
}

void EPaperUC8179Gray4::power_off() { this->command(CMD_POWER_OFF); }

}  // namespace esphome::epaper_spi
#endif  // USE_EPAPER_UC8179_GRAY4
