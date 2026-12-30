// The air sensors of a SenseCAP Indicator (air.h).
#include "air.h"

#include "air_words.h"
#include "chip_protocol.h"
#include "hardware/adc.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

extern "C" {
#include "sensirion_gas_index_algorithm.h"
}

namespace air {
namespace {

// As Seeed wired them: the sensors and the I2C port on one bus, behind one switch for their power, and the other port
// on two analog inputs.
constexpr uint SDA = 20, SCL = 21, POWER = 18, ANALOG0 = 26, ANALOG1 = 27;
constexpr uint8_t SCD41 = 0x62, SGP40 = 0x59, AHT20 = 0x38;
// The slow speed of the bus: the loose sensor has a cable.
constexpr uint BUS_HZ = 100000;
constexpr uint WORD_US = 4000;  // the longest answer, nine bytes, takes one
constexpr uint32_t OFF_MS = 200, WAKE_MS = 1200, LOOK_MS = 5000, FRESH_MS = 30000, SILENT_MS = 60000;

uint32_t now_ms() { return to_ms_since_boot(get_absolute_time()); }
bool due(uint32_t at) { return static_cast<int32_t>(now_ms() - at) >= 0; }

bool write(uint8_t address, const uint8_t *bytes, size_t length) {
  return i2c_write_timeout_us(i2c0, address, bytes, length, false, WORD_US) == static_cast<int>(length);
}
bool command(uint8_t address, uint16_t word) {
  const uint8_t bytes[2] = {static_cast<uint8_t>(word >> 8), static_cast<uint8_t>(word)};
  return write(address, bytes, sizeof bytes);
}
bool read(uint8_t address, uint8_t *bytes, size_t length) {
  return i2c_read_timeout_us(i2c0, address, bytes, length, false, WORD_US) == static_cast<int>(length);
}

// One sensor: whether it answers, what it does next and when, and when it last gave a reading.
struct Sensor {
  bool there = false;   // it answers
  bool known = false;   // it answered once since the start
  bool has = false;     // it gave a reading
  uint8_t step = 0;     // 0: look for it
  uint8_t missed = 0;   // words in a row it did not take
  uint32_t next = 0, read_at = 0;
  void then(uint8_t to, uint32_t ms) {
    step = to;
    next = now_ms() + ms;
  }
  void reading() {
    has = true;
    missed = 0;
    read_at = now_ms();
  }
  // A word that went wrong: tried again at the next turn of `to`; after five it counts as gone and is looked for.
  void failed(uint8_t to, uint32_t ms) {
    if (++missed >= 5) {
      there = has = false;
      missed = 0;
      then(0, LOOK_MS);
    } else {
      then(to, ms);
    }
  }
  bool fresh() const { return has && now_ms() - read_at < FRESH_MS; }
};

Sensor co2, voc, loose;
uint16_t co2_ppm = 0;
int32_t voc_index = 0;
Climate inside, outside;
GasIndexAlgorithmParams voc_params;

enum Power : uint8_t { OFF, WAKING, ON } power = OFF;
uint32_t power_at = 0, answered_at = 0;

// All three lose their power for a moment, so they start from a known state, also after a restart of this chip alone,
// and a sensor that holds the bus lets go of it.
void power_off() {
  gpio_put(POWER, false);
  power = OFF;
  power_at = now_ms() + OFF_MS;
  i2c_init(i2c0, BUS_HZ);
  co2.there = co2.has = voc.there = voc.has = loose.there = loose.has = false;
}

// The SCD41 measures by itself every five seconds; it is asked each second whether there is something new.
void run_co2() {
  if (!due(co2.next)) return;
  uint8_t b[9];
  uint16_t w[3];
  switch (co2.step) {
    case 0:  // one that measures already takes no other word than this: stop
      return command(SCD41, 0x3F86) ? co2.then(4, 550) : co2.then(0, LOOK_MS);
    case 4:  // start measuring
      if (!command(SCD41, 0x21B1)) return co2.then(0, LOOK_MS);
      co2.there = co2.known = true;
      return co2.then(1, 5000);
    case 1:  // is there a new one?
      return command(SCD41, 0xE4B8) ? co2.then(2, 2) : co2.failed(1, 1000);
    case 2:
      if (!read(SCD41, b, 3) || !words(b, 1, w)) return co2.failed(1, 1000);
      if ((w[0] & 0x07FF) == 0) return co2.then(1, 1000);
      return command(SCD41, 0xEC05) ? co2.then(3, 2) : co2.failed(1, 1000);
    default:
      if (!read(SCD41, b, 9) || !words(b, 3, w)) return co2.failed(1, 1000);
      if (w[0] != 0) {
        co2_ppm = w[0];
        inside = scd41_climate(w[1], w[2]);
        co2.reading();
      }
      return co2.then(1, 1000);
  }
}

// The SGP40 is read once a second, which is what Sensirion's algorithm is made for, corrected with the temperature and
// humidity where it sits: the SCD41's beside it. The index is 0 for the first minute, while it has nothing to say yet.
void run_voc() {
  if (!due(voc.next)) return;
  uint8_t b[8] = {0x26, 0x0F};
  uint16_t raw;
  if (voc.step == 0) {
    if (!command(SGP40, 0x3682)) return voc.then(0, LOOK_MS);  // its serial number, to hear whether it is there
    GasIndexAlgorithm_init(&voc_params, GasIndexAlgorithm_ALGORITHM_TYPE_VOC);
    voc_index = 0;
    voc.there = voc.known = true;
    return voc.then(1, 1000);
  }
  if (voc.step == 1) {
    put_word(b + 2, co2.fresh() ? sgp40_humidity(inside.humidity) : 0x8000);
    put_word(b + 5, co2.fresh() ? sgp40_temperature(inside.temperature) : 0x6666);
    if (!write(SGP40, b, sizeof b)) return voc.failed(1, 1000);
    return voc.then(2, 35);
  }
  if (!read(SGP40, b, 3) || !words(b, 1, &raw)) return voc.failed(1, 965);
  GasIndexAlgorithm_process(&voc_params, raw, &voc_index);
  voc.reading();
  voc.then(1, 965);
}

// The AHT20, every five seconds. It may come and go: it is a plug.
void run_loose() {
  if (!due(loose.next)) return;
  constexpr uint8_t START[3] = {0xBE, 0x08, 0x00}, MEASURE[3] = {0xAC, 0x33, 0x00};
  uint8_t b[7];
  if (loose.step == 0) {
    if (!write(AHT20, START, sizeof START)) return loose.then(0, 1000);
    loose.there = loose.known = true;
    return loose.then(1, 50);
  }
  if (loose.step == 1) return write(AHT20, MEASURE, sizeof MEASURE) ? loose.then(2, 100) : loose.failed(1, 200);
  if (!read(AHT20, b, sizeof b) || !aht20_climate(b, outside)) return loose.failed(1, 200);
  loose.reading();
  loose.then(1, 4900);
}

}  // namespace

void setup() {
  gpio_init(POWER);
  gpio_set_dir(POWER, GPIO_OUT);
  gpio_set_function(SDA, GPIO_FUNC_I2C);
  gpio_set_function(SCL, GPIO_FUNC_I2C);
  gpio_pull_up(SDA);
  gpio_pull_up(SCL);
  adc_init();
  adc_gpio_init(ANALOG0);
  adc_gpio_init(ANALOG1);
  power_off();
}

void loop() {
  if (power != ON) {
    if (!due(power_at)) return;
    if (power == OFF) {
      gpio_put(POWER, true);
      power = WAKING;
      power_at = now_ms() + WAKE_MS;
      return;
    }
    power = ON;
    answered_at = now_ms();
    co2.then(0, 0);
    voc.then(0, 0);
    loose.then(0, 0);
  }
  run_co2();
  run_voc();
  run_loose();
  // The built-in sensors were there and everything is silent: a plug that went in at a bad moment can leave one of them
  // holding the bus. Only their power brings it back.
  if (!(co2.known || voc.known) || co2.there || voc.there || loose.there) answered_at = now_ms();
  else if (now_ms() - answered_at >= SILENT_MS) power_off();
}

void readings(uint8_t *out) {
  using namespace chip_protocol;
  uint16_t line[2];
  for (uint i = 0; i < 2; ++i) {
    adc_select_input(i);
    line[i] = adc_read();
  }
  out[0] = static_cast<uint8_t>((co2.known ? READS_CO2 : 0) | (voc.known ? READS_VOC : 0) | (loose.there ? READS_CLIMATE : 0) |
                                (!loose.there && in_other_port(line[0], line[1]) ? OTHER_PORT : 0));
  put16(out + 1, co2.fresh() ? co2_ppm : 0);
  put16(out + 3, voc.fresh() ? static_cast<uint16_t>(voc_index) : 0);
  put16(out + 5, loose.fresh() ? static_cast<uint16_t>(outside.temperature) : NO_TEMPERATURE);
  put16(out + 7, loose.fresh() ? static_cast<uint16_t>(outside.humidity) : NO_HUMIDITY);
}

}  // namespace air
