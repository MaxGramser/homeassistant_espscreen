#include "waveshare_7c_io.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include <algorithm>

namespace esphome::waveshare_7c_io {

static const uint8_t IO_EXTENSION_DIRECTION = 0x02;
static const uint8_t IO_EXTENSION_IO_OUTPUT_ADDR = 0x03;
static const uint8_t IO_EXTENSION_IO_INPUT_ADDR = 0x04;
static const uint8_t IO_EXTENSION_PWM_ADDR = 0x05;

ESPHOME_LOG_TAG(TAG, "waveshare_7c_io");

void WaveshareIOCH32V003Component::setup() {
  this->mode_mask_ = 0x007F;  // EXIO0..6: original internal startup; EXIO7..15: input
  this->output_mask_ = 0x0077; // EXIO3 amplifier OFF; other internal levels unchanged

  bool step1 = this->write_gpio_outputs_();
  bool step2 = step1 && this->write_gpio_modes_();

  if (!step1 || !step2) {
    this->mark_failed(LOG_STR("Failed to initialize Waveshare IO expander"));
    return;
  }

  this->disable_loop();
}

void WaveshareIOCH32V003Component::pin_mode(uint8_t pin, gpio::Flags flags) {
  if (pin > 15) return;
  // bits: 0 = input, 1 = output
  if (flags == gpio::FLAG_INPUT) {
    // Clear mode mask bit
    this->mode_mask_ &= ~(1 << pin);
    this->enable_loop();
  } else if (flags == gpio::FLAG_OUTPUT) {
    // Set mode mask bit
    this->mode_mask_ |= 1 << pin;
  }
  this->write_gpio_modes_();
}

void WaveshareIOCH32V003Component::loop() { this->reset_pin_cache_(); }

void WaveshareIOCH32V003Component::dump_config() {
  ESP_LOGCONFIG(TAG, "WaveshareIO:");
  LOG_I2C_DEVICE(this)
}

void WaveshareIOCH32V003Component::set_pwm_value(uint8_t value) {
  if (this->is_failed())
    return;

  // The safe PWM range is enforced by write_pwm_level(), as in the original Waveshare IO
  // library function "void IO_EXTENSION_Pwm_Output(uint8_t Value)".
  this->status_comm_result(this->write_byte(IO_EXTENSION_PWM_ADDR, value), LOG_STR("Failed to set PWM duty cycle"));
}

void WaveshareIOCH32V003Component::write_pwm_level(float state, uint8_t min_value, uint8_t max_value) {
  auto pwm_value = static_cast<uint8_t>(state * 255.0f);
  uint8_t final_pwm_value = std::clamp(pwm_value, min_value, max_value);
  if (final_pwm_value != pwm_value) {
    ESP_LOGVV(TAG, "Clamping PWM value %u to safe range [%u, %u]", pwm_value, min_value, max_value);
  }
  this->set_pwm_value(final_pwm_value);
}

bool WaveshareIOCH32V003Component::write_gpio_modes_() {
  if (this->is_failed())
    return false;
  return this->status_comm_result(this->write_byte_16_le(IO_EXTENSION_DIRECTION, this->mode_mask_),
                                  LOG_STR("Failed to write mode register"));
}

bool WaveshareIOCH32V003Component::write_gpio_outputs_() {
  if (this->is_failed())
    return false;
  return this->status_comm_result(this->write_byte_16_le(IO_EXTENSION_IO_OUTPUT_ADDR, this->output_mask_),
                                  LOG_STR("Failed to write output register"));
}

bool WaveshareIOCH32V003Component::digital_read_hw(uint8_t pin) {
  if (this->is_failed())
    return false;

  uint16_t data = 0;
  if (!this->status_comm_result(this->read_byte_16_le(IO_EXTENSION_IO_INPUT_ADDR, &data),
                                LOG_STR("Failed to read input register")))
    return false;
  this->input_port_ = data;
  return true;
}

void WaveshareIOCH32V003Component::digital_write_hw(uint8_t pin, bool value) {
  if (this->is_failed())
    return;

  if (pin > 15) return;
  assign_bits(this->output_mask_, uint16_t(1U << pin), value);

  uint16_t data = this->output_mask_;
  this->status_comm_result(this->write_byte_16_le(IO_EXTENSION_IO_OUTPUT_ADDR, data),
                           LOG_STR("Failed to write output register"));
}

// Vendor 7C protocol: 0x02/0x03/0x04 each carry a 16-bit little-endian port.
bool WaveshareIOCH32V003Component::configure_external(uint16_t modes, uint16_t levels) {
  if (this->is_failed() || ((modes | levels) & ~EXTERNAL_MASK)) return false;
  // Release only outputs which will become inputs. Existing outputs stay driven;
  // new outputs are enabled only after preloading the new output latch.
  this->mode_mask_ &= uint16_t(~EXTERNAL_MASK | modes);
  if (!this->write_gpio_modes_()) return false;
  const uint16_t before = output_mask_;
  output_mask_ = (before & ~EXTERNAL_MASK) | levels;
  if (!write_gpio_outputs_()) {
    output_mask_ = before;
    return false;
  }
  this->mode_mask_ = (this->mode_mask_ & ~EXTERNAL_MASK) | modes;
  if (!this->write_gpio_modes_()) {
    // Best-effort return to inputs after an uncertain I2C failure.
    this->mode_mask_ &= ~EXTERNAL_MASK;
    this->write_gpio_modes_();
    return false;
  }
  this->enable_loop();
  this->reset_pin_cache_();
  return true;
}

bool WaveshareIOCH32V003Component::configure_external_pin(uint8_t pin, bool output, bool level) {
  if (this->is_failed() || pin < 7 || pin > 14) return false;
  uint16_t bit = uint16_t(1U << pin);
  if (!output) {
    this->mode_mask_ &= ~bit;
    if (!this->write_gpio_modes_()) return false;
    this->enable_loop();
  } else {
    const uint16_t before = output_mask_;
    assign_bits(output_mask_, bit, level);
    if (!write_gpio_outputs_()) {
      output_mask_ = before;
      return false;
    }
    this->mode_mask_ |= bit;
    if (!this->write_gpio_modes_()) {
      this->mode_mask_ &= ~bit;
      this->write_gpio_modes_();
      return false;
    }
  }
  this->reset_pin_cache_();
  return true;
}

bool WaveshareIOCH32V003Component::write_external(uint8_t pin, bool level) {
  if (this->is_failed() || pin < 7 || pin > 14 || !(this->mode_mask_ & (1U << pin))) return false;
  // Hibás kérést később egy háttérfény- vagy PA-írás se ismételjen meg.
  const uint16_t before = output_mask_;
  assign_bits(output_mask_, uint16_t(1U << pin), level);
  reset_pin_cache_();
  if (write_gpio_outputs_()) return true;
  output_mask_ = before;
  return false;
}

bool WaveshareIOCH32V003Component::read_port(uint16_t &levels) {
  if (this->is_failed()) return false;
  return this->status_comm_result(this->read_byte_16_le(IO_EXTENSION_IO_INPUT_ADDR, &levels),
                                  LOG_STR("Failed to read 16-bit port"));
}

bool WaveshareIOCH32V003Component::prepare_sd_card() {
  if (this->is_failed()) return false;
  this->output_mask_ |= (1U << 4);
  if (!this->write_gpio_outputs_()) return false;
  this->mode_mask_ |= (1U << 4);
  return this->write_gpio_modes_();
}

float WaveshareIOCH32V003Component::get_setup_priority() const { return setup_priority::IO; }

}  // namespace esphome::waveshare_7c_io

ESPHOME_EXPANDER_PIN_SUMMARY(esphome::waveshare_7c_io::WaveshareIOCH32V003Component, "EXIO%u via WaveshareIO")
