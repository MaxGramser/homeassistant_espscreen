#pragma once
// The preview probe (tests/fixtures/plugins/preview_probe/tessera-plugin.yaml): a tile and a card that say what only
// this code can say, for web/wasm/test_plugin_module.mjs.
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/number/number.h"
#include "esphome/components/select/select.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"
#include <string>
#include <vector>

namespace esphome::preview_probe {

class PreviewProbe : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void on_message(JsonObjectConst message) override;
  void ask();
  // What its entities hold and what it was answered, a text each.
  std::vector<std::string> held() const;

  void set_calendar(const std::string &value) { calendar_ = value; }
  void set_message(int index, text_sensor::TextSensor *value) { if (index == 0) message_ = value; }
  void set_days(sensor::Sensor *value) { days_ = value; }
  void set_open(binary_sensor::BinarySensor *value) { open_ = value; }
  void set_said(text_sensor::TextSensor *value) { said_ = value; }
  void set_bar(switch_::Switch *value) { bar_ = value; }
  void set_ahead(number::Number *value) { ahead_ = value; }
  void set_color(select::Select *value) { color_ = value; }

 private:
  std::string calendar_, answer_ = "unasked";
  uint32_t question_ = 0;
  text_sensor::TextSensor *message_ = nullptr, *said_ = nullptr;
  sensor::Sensor *days_ = nullptr;
  binary_sensor::BinarySensor *open_ = nullptr;
  switch_::Switch *bar_ = nullptr;
  number::Number *ahead_ = nullptr;
  select::Select *color_ = nullptr;
};

}  // namespace esphome::preview_probe
