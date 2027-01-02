#pragma once

#include "esphome/components/gpio_expander/cached_gpio.h"
#include "esphome/components/i2c/i2c.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/components/gpio_expander/expander_gpio_pin.h"

namespace esphome::waveshare_7c_io {

class WaveshareIOCH32V003Component
    : public Component,
      public gpio_expander::CachedGpioExpander<uint16_t, 16>,
      public i2c::I2CDevice {
 public:
  WaveshareIOCH32V003Component() = default;

  void setup() override;
  void pin_mode(uint8_t pin, gpio::Flags flags);

  float get_setup_priority() const override;

  void dump_config() override;

  void loop() override;

  // Board-specific 7C extension, single owner of all 16 GPIO bits.
  static constexpr uint16_t EXTERNAL_MASK = 0x7F80;
  bool configure_external(uint16_t output_modes, uint16_t levels);
  bool configure_external_pin(uint8_t pin, bool output, bool level);
  bool write_external(uint8_t pin, bool level);
  bool read_port(uint16_t &levels);
  bool prepare_sd_card();
  uint16_t external_modes() const { return this->mode_mask_ & EXTERNAL_MASK; }
  uint16_t external_levels() const { return this->output_mask_ & EXTERNAL_MASK; }

  void set_pwm_value(uint8_t value);  // 0 - 255
  /// Write an output level, 0.0 to 1.0, clamped to the board's safe PWM range.
  void write_pwm_level(float state, uint8_t min_value, uint8_t max_value);

 protected:
  bool digital_read_hw(uint8_t pin) override;
  void digital_write_hw(uint8_t pin, bool value) override;
  bool digital_read_cache(uint8_t pin) override { return pin < 16 && (this->input_port_ & (uint16_t(1U) << pin)) != 0; }
  uint16_t input_port_{0};

  uint16_t mode_mask_{0x00};    // Mask for the pin mode - 1 means output, 0 means input
  uint16_t output_mask_{0x00};  // The mask to write as output state - 1 means HIGH, 0 means LOW

  bool write_gpio_modes_();
  bool write_gpio_outputs_();
};

using WaveshareIOCH32V003GPIOPin = gpio_expander::ExpanderGPIOPin<WaveshareIOCH32V003Component>;

}  // namespace esphome::waveshare_7c_io

ESPHOME_EXPANDER_PIN_SUMMARY_DECL(esphome::waveshare_7c_io::WaveshareIOCH32V003Component);
