#pragma once
// What the air sensors of a SenseCAP Indicator say and mean (docs/SECOND_CHIP.md, "The sensors"): the check each of
// their words carries, the numbers in an answer, and whether the loose sensor sits in the wrong port. Pure: the bus and
// the times are air.cpp. tests/test_chip_air.cpp proves it.
#include <cstddef>
#include <cstdint>

namespace air {

// Sensirion's and Aosong's sensors check with the same CRC-8: polynomial 0x31, from 0xFF.
inline uint8_t crc8(const uint8_t *data, size_t length) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = static_cast<uint8_t>((crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1);
  }
  return crc;
}

// Sensirion's words: two bytes, the high one first, and their check. False when one of them came damaged.
inline bool words(const uint8_t *bytes, size_t count, uint16_t *out) {
  for (size_t i = 0; i < count; ++i, bytes += 3) {
    if (crc8(bytes, 2) != bytes[2]) return false;
    out[i] = static_cast<uint16_t>((bytes[0] << 8) | bytes[1]);
  }
  return true;
}
inline void put_word(uint8_t *out, uint16_t word) {
  out[0] = static_cast<uint8_t>(word >> 8);
  out[1] = static_cast<uint8_t>(word);
  out[2] = crc8(out, 2);
}

// A temperature in hundredths of a degree and a relative humidity in hundredths of a percent.
struct Climate {
  int32_t temperature = 0, humidity = 0;
};

// The SCD41's: a temperature word from -45 to 130 degrees, a humidity word from 0 to 100 %.
constexpr Climate scd41_climate(uint16_t t, uint16_t rh) {
  return {static_cast<int32_t>((17500u * t + 32767u) / 65535u) - 4500, static_cast<int32_t>((10000u * rh + 32767u) / 65535u)};
}
// The same the other way, as the SGP40 wants them for its correction.
constexpr uint16_t sgp40_temperature(int32_t hundredths) {
  const int32_t t = hundredths < -4500 ? -4500 : hundredths > 13000 ? 13000 : hundredths;
  return static_cast<uint16_t>((static_cast<uint32_t>(t + 4500) * 65535u) / 17500u);
}
constexpr uint16_t sgp40_humidity(int32_t hundredths) {
  const int32_t rh = hundredths < 0 ? 0 : hundredths > 10000 ? 10000 : hundredths;
  return static_cast<uint16_t>((static_cast<uint32_t>(rh) * 65535u) / 10000u);
}

// The AHT20's seven bytes: its state (bit 7: still measuring), 20 bits of humidity, 20 of temperature (-50 to 150
// degrees) and their check. False for an answer that is damaged or not ready.
inline bool aht20_climate(const uint8_t *b, Climate &out) {
  if ((b[0] & 0x80) || crc8(b, 6) != b[6]) return false;
  const uint32_t rh = (static_cast<uint32_t>(b[1]) << 12) | (static_cast<uint32_t>(b[2]) << 4) | (b[3] >> 4);
  const uint32_t t = (static_cast<uint32_t>(b[3] & 0x0F) << 16) | (static_cast<uint32_t>(b[4]) << 8) | b[5];
  out.humidity = static_cast<int32_t>((static_cast<uint64_t>(rh) * 10000u + (1u << 19)) >> 20);
  out.temperature = static_cast<int32_t>((static_cast<uint64_t>(t) * 20000u + (1u << 19)) >> 20) - 5000;
  return true;
}

// The loose sensor in the port for analog sensors: its board pulls both of that port's lines up to the supply. An
// empty port floats at a fifth of the scale (measured on a D1Pro: 210 of 1023 empty, 1010 with the sensor in it).
constexpr uint16_t PULLED_UP = 3800;  // of 4095
constexpr bool in_other_port(uint16_t line0, uint16_t line1) { return line0 >= PULLED_UP && line1 >= PULLED_UP; }

}  // namespace air
