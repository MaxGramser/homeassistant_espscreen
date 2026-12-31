// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_chip_readings.cpp -o /tmp/test_chip_readings && /tmp/test_chip_readings
// What a screen makes of its second chip's air sensors (chip_readings.h): the numbers and the missing ones, which
// entities it has, when it must restart for them, how often a reading goes out, and what is said of the loose sensor.
#include "../components/chip_link/chip_readings.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace chip_readings;

int main() {
  uint8_t p[READINGS_SIZE] = {READS_CO2 | READS_VOC | READS_CLIMATE};
  Readings r;
  {
    put16(p + 1, 786);
    put16(p + 3, 43);
    put16(p + 5, static_cast<uint16_t>(int16_t{-525}));
    put16(p + 7, 4790);
    assert(parse(p, sizeof p, r) && r.value[CO2] == 786 && r.value[VOC] == 43 && r.value[TEMPERATURE] == -5.25f && r.value[HUMIDITY] == 47.9f);
    assert(!parse(p, sizeof p - 1, r));
    put16(p + 1, 0);
    put16(p + 3, 0);
    put16(p + 5, NO_TEMPERATURE);
    put16(p + 7, NO_HUMIDITY);
    assert(parse(p, sizeof p, r));
    for (float value : r.value) assert(std::isnan(value));
  }
  {  // A D1 has none; a D1Pro gets all four at once, and the plug that goes in later needs no second restart.
    assert(!shown(0, CO2) && !shown(0, VOC) && !shown(0, TEMPERATURE) && !shown(0, HUMIDITY));
    const uint8_t pro = learned(0, READS_CO2 | READS_VOC | OTHER_PORT);
    assert(pro == (READS_CO2 | READS_VOC));
    for (uint8_t kind = 0; kind < KINDS; ++kind) assert(shown(pro, static_cast<Kind>(kind)));
    assert(!shows_the_same(0, pro) && shows_the_same(pro, learned(pro, READS_CLIMATE)));
    // Out again: still known.
    assert(learned(SENSORS, 0) == SENSORS);
    // A D1 with such a sensor bought for it.
    assert(shown(READS_CLIMATE, HUMIDITY) && !shown(READS_CLIMATE, CO2));
  }
  {
    assert(plug(0, 0) == nullptr && plug(0, OTHER_PORT) == nullptr);
    assert(!std::strcmp(plug(READS_CO2, 0), "missing") && !std::strcmp(plug(READS_CO2, OTHER_PORT), "other_port"));
    assert(!std::strcmp(plug(SENSORS, 0), "found") && !std::strcmp(plug(READS_CLIMATE, 0), "found"));
  }
  {  // At once when it comes or goes, else every half minute, also over the clock's turn.
    Pace pace;
    const uint32_t t = 0xFFFFF000u;
    assert(pace.now(NAN, t) && !pace.now(NAN, t + EVERY_MS * 2));
    assert(pace.now(800, t + 100) && !pace.now(801, t + 3100) && !pace.now(802, t + EVERY_MS + 99) && pace.now(803, t + EVERY_MS + 100));
    assert(pace.now(NAN, t + EVERY_MS + 200));
  }
  std::puts("test_chip_readings: ok");
  return 0;
}
