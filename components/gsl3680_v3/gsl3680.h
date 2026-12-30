#pragma once

#include "esphome/core/application.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/i2c/i2c.h"
#include "esphome/components/touchscreen/touchscreen.h"
#include "esphome/core/hal.h"

#include "gsl3680_firmware.h"
#include "gsl_point_id.h"

namespace esphome {
namespace gsl3680 {

#define TOUCH_MAX_POINTS 5

constexpr static const char *const TAG = "touchscreen.gsl3680";

class GSL3680 : public touchscreen::Touchscreen, public i2c::I2CDevice {
    public:
        void setup() override;
        void dump_config() override;
        void update_touches() override;

        void set_interrupt_pin(InternalGPIOPin *pin) { this->interrupt_pin_ = pin; }
        void set_reset_pin(InternalGPIOPin *pin) { this->reset_pin_ = pin; }

    protected:
        InternalGPIOPin *interrupt_pin_{};
        InternalGPIOPin *reset_pin_{};
        static constexpr int ATTEMPTS = 3;
        // Where the start is: its try, which of the two ways it takes, the step, and what the last try failed with.
        int attempt_{0};
        bool second_way_{false};
        const char *stage_{"not started"};
        esphome::i2c::ErrorCode error_{esphome::i2c::ERROR_OK};
        // size_t width_ = 1280;
        // size_t height_ = 800;
        // esp_lcd_touch_handle_t tp_{};
        // esp_lcd_panel_io_handle_t tp_io_handle_{};

        esphome::i2c::ErrorCode reset();
        esphome::i2c::ErrorCode init();
        esphome::i2c::ErrorCode read_configuration();
        esphome::i2c::ErrorCode clear_registers();
        esphome::i2c::ErrorCode load_firmware();
        void compare_firmware();
        void pulse_reset(uint32_t low_ms, uint32_t high_ms);
        esphome::i2c::ErrorCode start();
        esphome::i2c::ErrorCode read_ram();
};

}
}
