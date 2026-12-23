#pragma once

#include "esphome/components/i2c/i2c.h"
#include "esphome/components/touchscreen/touchscreen.h"
#include "esphome/core/component.h"

namespace esphome::gt1151 {

class GT1151Touchscreen final : public touchscreen::Touchscreen, public i2c::I2CDevice {
 public:
  void setup() override;
  void dump_config() override;

 protected:
  static constexpr uint16_t PRODUCT_ID_REGISTER = 0x8140;
  static constexpr uint16_t TOUCH_STATUS_REGISTER = 0x814E;
  static constexpr uint8_t MAX_TOUCHES = 5;

  void update_touches() override;
};

}  // namespace esphome::gt1151
