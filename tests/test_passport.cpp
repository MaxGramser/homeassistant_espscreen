// A prebuilt firmware's passport (passport.h): what the app wrote is what the screen reads, and anything less than a
// whole passport is none. The block comes from screen_manager/app/passport.py (tests/test_passport.py passes its file).
#include "components/smart_display/passport.h"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace passport;

static void seal(std::vector<uint8_t> &block, uint32_t length) {
  const uint32_t crc = crc32(block.data() + HEAD, length);
  for (int i = 0; i < 4; ++i) block[8 + i] = length >> (8 * i), block[12 + i] = crc >> (8 * i);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    puts("passport: tests/test_passport.py runs this with the app's block");
    return 0;
  }
  std::vector<uint8_t> block(SIZE);
  FILE *file = fopen(argv[1], "rb");
  assert(file && fread(block.data(), 1, SIZE, file) == SIZE);
  fclose(file);

  const Passport own = parse(block.data(), SIZE);
  assert(own.valid);
  assert(own.name == "keuken" && own.friendly_name == "Küche \xF0\x9F\x8D\xB3" && own.language == "nl" && own.upright);
  assert(own.wifi_ssid == "Home" && own.wifi_password == "secret" && own.wifi_mark != 0);
  assert(own.ota_password == "ota-secret" && own.hotspot_ssid == "Tessera Keuken" && own.hotspot_password == "hotspot-secret");
  for (size_t i = 0; i < KEY_BYTES; ++i) assert(own.api_key[i] == i);

  // Erased flash, and one flipped bit anywhere in what is written, is no passport.
  assert(!parse(std::vector<uint8_t>(SIZE, 0xFF).data(), SIZE).valid);
  assert(!parse(std::vector<uint8_t>(SIZE, 0x00).data(), SIZE).valid);
  const uint32_t length = word(block.data() + 8);
  for (size_t at = 0; at < HEAD + length; ++at) {
    auto bad = block;
    bad[at] ^= 0x10;
    assert(!parse(bad.data(), SIZE).valid);
  }
  // A length past the block, and a field past the end, read nothing outside it.
  auto bad = block;
  bad[10] = 0xFF;
  assert(!parse(bad.data(), SIZE).valid);
  bad = block;
  bad[HEAD + 1] = 0xFF;
  seal(bad, 20);
  assert(!parse(bad.data(), SIZE).valid);
  // Whole, but without its last fields: a name alone starts nothing.
  bad = block;
  seal(bad, 2 + block[HEAD + 1]);
  assert(!parse(bad.data(), SIZE).valid);
  // A field a newer app writes is passed over.
  auto newer = block;
  newer[HEAD + length] = 200, newer[HEAD + length + 1] = 1, newer[HEAD + length + 2] = 7;
  seal(newer, length + 3);
  assert(parse(newer.data(), SIZE).valid);
  puts("passport ok");
}
