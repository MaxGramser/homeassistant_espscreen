#pragma once
// The air sensors on a board's second chip as sensors of the screen (docs/SECOND_CHIP.md, "The sensors"): CO2, the VOC
// index, temperature and humidity. The chip is asked every three seconds; chip_readings.h says what becomes of the
// answer.
#include <cstdint>

#include "chip_link.h"
#include "chip_readings.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"

namespace esphome::chip_link {

class ChipAir : public Component {
 public:
  void set_link(ChipLink *link) { this->link_ = link; }
  void set_sensor(uint8_t kind, sensor::Sensor *sensor) { this->sensors_[kind] = sensor; }
  // Before the API looks at the entities: which of them this screen has.
  float get_setup_priority() const override { return setup_priority::DATA; }
  void setup() override;
  void loop() override;
  void dump_config() override;
  // The loose sensor, in the app's words (chip_readings::plug), or nullptr.
  const char *plug() const { return chip_readings::plug(this->known_, this->last_.which); }

 protected:
  void heard_(const uint8_t *payload, size_t size);
  void publish_();

  ChipLink *link_{nullptr};
  sensor::Sensor *sensors_[chip_readings::KINDS]{};
  chip_readings::Pace paces_[chip_readings::KINDS];
  chip_readings::Readings last_;
  uint8_t known_{0}, shown_{0};
  uint32_t asked_{0}, heard_at_{0}, restart_at_{0};
  ESPPreferenceObject kept_;
};

}  // namespace esphome::chip_link
