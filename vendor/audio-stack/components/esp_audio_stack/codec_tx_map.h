#pragma once
#include <cstdint>
namespace esphome::esp_audio_stack {
// CodecDev map uses one-based logical channel numbers, four bits per slot.
inline bool codec_tx_mask(uint32_t map, uint8_t slots, uint16_t physical, uint8_t max_channel, uint16_t &logical) {
  logical = 0;
  if (!slots || slots > 8 || !physical || (physical >> slots) || max_channel > 16) return false;
  uint16_t result = 0;
  for (uint8_t slot = 0; slot < slots; ++slot) {
    if (!(physical & (1U << slot))) continue;
    const uint8_t channel = (map >> (4U * slot)) & 15U;
    if (!channel || channel > max_channel) return false;
    const uint16_t bit = 1U << (channel - 1U);
    if (result & bit) return false;
    result |= bit;
  }
  logical = result;
  return true;
}
}
