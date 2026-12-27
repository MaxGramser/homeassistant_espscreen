#pragma once
// A screen's passport (docs/PREBUILT.md): what makes a prebuilt firmware one particular screen. A firmware GitHub built
// is the same for everyone, so its name, first network, keys, language and the way it hangs stand beside it in the
// flash, in a block of their own that only an installation over USB writes. The firmware reads the block at every start
// and has no code that writes it; an update over Wi-Fi replaces the firmware and leaves the block alone.
//
// The block lies in the 16 KB between the PHY data and the first update slot, which ESPHome's partition table leaves
// unused on every board with 8 MB of flash or more (docs/FLASH_LAYOUT.md has the 4 MB boards, which have none).
// The app writes it: screen_manager/app/passport.py has the other half of this format, and a test holds the two
// together.
//
// This header reads bytes and knows no ESPHome; passport.cpp hands what it read to ESPHome's components.
// Its tests: tests/test_passport.cpp, and tests/test_passport.py with the app's half.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace passport {

constexpr uint32_t ADDRESS = 0xC000;  // where it stands in the flash
constexpr size_t SIZE = 4096;         // one erase block of it
constexpr char MAGIC[8] = {'T', 'E', 'S', 'S', 'P', 'A', 'S', '1'};
constexpr size_t HEAD = 8 + 4 + 4;  // the magic, the length of the fields and their CRC-32, little endian

// A field is its number, its length in one byte and its bytes. A number this firmware does not know is passed over, so
// a newer app can say more to an older firmware.
enum Field : uint8_t {
  NAME = 1,
  FRIENDLY_NAME,
  WIFI_SSID,
  WIFI_PASSWORD,
  WIFI_MARK,
  API_KEY,
  OTA_PASSWORD,
  HOTSPOT_SSID,
  HOTSPOT_PASSWORD,
  LANGUAGE,
  UPRIGHT,
};

constexpr size_t KEY_BYTES = 32;

struct Passport {
  bool valid = false;
  std::string name, friendly_name, wifi_ssid, wifi_password, ota_password, hotspot_ssid, hotspot_password, language;
  uint8_t api_key[KEY_BYTES] = {};
  uint32_t wifi_mark = 0;  // wifi_keep_hash.py's mark of the network above, as a build of the screen's YAML makes it
  bool upright = false;
};

inline uint32_t crc32(const uint8_t *data, size_t length) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

inline uint32_t word(const uint8_t *at) {
  return (uint32_t) at[0] | (uint32_t) at[1] << 8 | (uint32_t) at[2] << 16 | (uint32_t) at[3] << 24;
}

// What `block` says; `valid` false for anything but a whole passport: erased flash, a damaged one, one without a name,
// a network or its keys. Half a passport is none: a screen never starts with a part of someone else's.
inline Passport parse(const uint8_t *block, size_t size) {
  if (size < HEAD || memcmp(block, MAGIC, sizeof(MAGIC)) != 0) return {};
  const uint32_t length = word(block + 8);
  if (length > size - HEAD || crc32(block + HEAD, length) != word(block + 12)) return {};
  Passport out;
  bool key = false, mark = false;
  for (size_t at = HEAD, end = HEAD + length; at < end;) {
    if (end - at < 2 || end - at - 2 < block[at + 1]) return {};
    const uint8_t field = block[at], count = block[at + 1];
    const uint8_t *value = block + at + 2;
    const std::string text(reinterpret_cast<const char *>(value), count);
    at += 2 + count;
    switch (field) {
      case NAME: out.name = text; break;
      case FRIENDLY_NAME: out.friendly_name = text; break;
      case WIFI_SSID: out.wifi_ssid = text; break;
      case WIFI_PASSWORD: out.wifi_password = text; break;
      case OTA_PASSWORD: out.ota_password = text; break;
      case HOTSPOT_SSID: out.hotspot_ssid = text; break;
      case HOTSPOT_PASSWORD: out.hotspot_password = text; break;
      case LANGUAGE: out.language = text; break;
      case UPRIGHT: out.upright = count == 1 && value[0] == 1; break;
      case WIFI_MARK:
        if (count != 4) return {};
        out.wifi_mark = word(value);
        mark = true;
        break;
      case API_KEY:
        if (count != KEY_BYTES) return {};
        memcpy(out.api_key, value, KEY_BYTES);
        key = true;
        break;
      default: break;
    }
  }
  // A network name holds 32 bytes and a password 64 (the radio's own limits), a hotspot's password 8 or more.
  out.valid = key && mark && !out.name.empty() && !out.friendly_name.empty() && !out.wifi_ssid.empty() &&
              out.wifi_ssid.size() <= 32 && out.wifi_password.size() <= 64 && !out.ota_password.empty() &&
              !out.hotspot_ssid.empty() && out.hotspot_ssid.size() <= 32 && out.hotspot_password.size() >= 8 &&
              out.hotspot_password.size() <= 63;
  return out.valid ? out : Passport{};
}

#ifdef USE_PASSPORT
// This screen's, read from the flash the first time anything asks.
const Passport &the();
// A prebuilt firmware without a passport: it joins no network and says to install it again over USB.
inline bool missing() { return !the().valid; }
// Whether the screen is built "in" this language: the one a build of its YAML would take (screen_text::choose).
bool speaks(const char *code);
#else
inline bool missing() { return false; }
#endif

}  // namespace passport
