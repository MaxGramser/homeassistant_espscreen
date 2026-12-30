// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_chip_air.cpp -o /tmp/test_chip_air && /tmp/test_chip_air
// What the air sensors of a SenseCAP Indicator say (air_words.h): the numbers of their data sheets come out, a damaged
// answer does not, and the loose sensor in the wrong port is told from an empty one.
#include "../chips/indicator-rp2040/src/air_words.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace air;

int main() {
  {  // Sensirion's own example of the check: 0xBEEF gives 0x92.
    const uint8_t beef[] = {0xBE, 0xEF};
    assert(crc8(beef, 2) == 0x92);
  }
  {  // The SCD41's data sheet: 500 ppm, 25 degrees, 37 %. One changed bit and the whole answer is dropped.
    uint8_t b[] = {0x01, 0xF4, 0x33, 0x66, 0x67, 0xA2, 0x5E, 0xB9, 0x3C};
    uint16_t w[3];
    assert(words(b, 3, w) && w[0] == 500);
    const Climate c = scd41_climate(w[1], w[2]);
    assert(c.temperature == 2500 && c.humidity == 3700);
    b[4] ^= 1;
    assert(!words(b, 3, w));
  }
  {  // The ends of the scale do not run over, and the SGP40 gets back what the SCD41 measured.
    assert(scd41_climate(0, 0).temperature == -4500 && scd41_climate(0xFFFF, 0xFFFF).temperature == 13000);
    assert(scd41_climate(0xFFFF, 0xFFFF).humidity == 10000);
    assert(std::abs(int(sgp40_temperature(2500)) - 0x6666) <= 1 && sgp40_humidity(5000) == 0x7FFF);
    assert(sgp40_humidity(20000) == 0xFFFF && sgp40_temperature(-9999) == 0 && sgp40_temperature(20000) == 0xFFFF);
  }
  {  // The SGP40's measurement with its standard correction, as its data sheet writes it.
    uint8_t b[6];
    put_word(b, 0x8000);
    put_word(b + 3, 0x6666);
    const uint8_t want[] = {0x80, 0x00, 0xA2, 0x66, 0x66, 0x93};
    assert(std::memcmp(b, want, 6) == 0);
  }
  {  // The AHT20: half of both scales is 50 % and 50 degrees; busy or damaged is no reading.
    uint8_t b[7] = {0x1C, 0x80, 0x00, 0x08, 0x00, 0x00, 0};
    b[6] = crc8(b, 6);
    Climate c;
    assert(aht20_climate(b, c) && c.humidity == 5000 && c.temperature == 5000);
    b[0] |= 0x80;
    b[6] = crc8(b, 6);
    assert(!aht20_climate(b, c));
    b[0] = 0x1C;
    assert(!aht20_climate(b, c));  // the check of the busy answer
    uint8_t cold[7] = {0x1C, 0x00, 0x00, 0x00, 0x00, 0x00, 0};
    cold[6] = crc8(cold, 6);
    assert(aht20_climate(cold, c) && c.temperature == -5000 && c.humidity == 0);
  }
  {  // The other port, as measured: 1007 and 1012 of 1023 with the sensor in it, 214 and 198 empty.
    assert(in_other_port(1007 * 4, 1012 * 4) && !in_other_port(214 * 4, 198 * 4) && !in_other_port(1023 * 4, 500 * 4));
  }
  std::puts("test_chip_air: ok");
  return 0;
}
