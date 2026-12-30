#include "gsl3680.h"

namespace esphome {
namespace gsl3680 {

#define STOP_ON_I2C_ERROR(code, value) code = value; if (code != esphome::i2c::ERROR_OK) { ESP_LOGE(TAG, "I2C Error: %d", code); return code; }

void GSL3680::setup() {

    ESP_LOGD(TAG, "Setup start");
    this->x_raw_max_ = this->swap_x_y_? this->get_display()->get_native_height(): this->get_display()->get_native_width() ;
    this->y_raw_max_ = this->swap_x_y_? this->get_display()->get_native_width() : this->get_display()->get_native_height();

    this->reset_pin_->pin_mode(esphome::gpio::FLAG_OUTPUT);
    this->reset_pin_->setup();

    // The start every V2 and V3 had until firmware 0.83.0 first: a chip that runs on it keeps it. The other one is for
    // the chips that take their firmware that way and never run it (README.md, "The start").
    auto err = esphome::i2c::ERROR_UNKNOWN;
    for (this->attempt_ = 1; this->attempt_ <= ATTEMPTS; this->attempt_++) {
        this->second_way_ = this->attempt_ > 1;
        err = this->init();
        if (err == esphome::i2c::ERROR_OK) break;
        ESP_LOGW(TAG, "The touch chip did not start at try %d of %d: %s, error %d", this->attempt_, ATTEMPTS,
                 this->stage_, err);
    }
    if (err != esphome::i2c::ERROR_OK) {
        this->error_ = err;
        this->mark_failed(LOG_STR("The touch chip did not start"));
        return;
    }

    this->interrupt_pin_->pin_mode(gpio::FLAG_INPUT | gpio::FLAG_PULLUP);
    this->interrupt_pin_->setup();
    this->attach_interrupt_(this->interrupt_pin_, gpio::INTERRUPT_FALLING_EDGE);

    gsl_DataInit(gsl_config_data_id);
    ESP_LOGI(TAG, "Setup complete");
}

void GSL3680::dump_config() {
    if (this->is_failed()) {
        ESP_LOGCONFIG(TAG, "GSL3680 touchscreen: FAILED at %s (error %d)", this->stage_, this->error_);
        ESP_LOGCONFIG(TAG, "  Take the screen off power, its battery too, and start it again");
        return;
    }
    ESP_LOGCONFIG(TAG, "GSL3680 touchscreen: running, started at try %d", this->attempt_);
}

esphome::i2c::ErrorCode GSL3680::init() {
    auto err = esphome::i2c::ERROR_OK;

    // The second way resets by the pin here alone: a reset after clear_registers() can lose the finger count.
    this->pulse_reset(this->second_way_ ? 20 : 5, this->second_way_ ? 20 : 10);
    this->stage_ = "bus check";
    STOP_ON_I2C_ERROR(err, this->read_configuration());
    this->stage_ = "finger count";
    STOP_ON_I2C_ERROR(err, this->clear_registers());
    this->stage_ = "reset";
    if (!this->second_way_) this->pulse_reset(20, 20);
    STOP_ON_I2C_ERROR(err, this->reset());
    this->stage_ = "firmware";
    STOP_ON_I2C_ERROR(err, this->load_firmware());
    if (this->second_way_) this->compare_firmware();
    this->stage_ = "start";
    STOP_ON_I2C_ERROR(err, this->start());
    this->stage_ = "running marker";
    STOP_ON_I2C_ERROR(err, this->read_ram());

    return err;
}

void GSL3680::pulse_reset(uint32_t low_ms, uint32_t high_ms) {
    this->reset_pin_->digital_write(false);
    esphome::delay(low_ms);
    this->reset_pin_->digital_write(true);
    esphome::delay(high_ms);
}

esphome::i2c::ErrorCode GSL3680::reset() {
    auto err = esphome::i2c::ERROR_OK;
    uint8_t write_buf[4];

    write_buf[0] = 0x88;
    STOP_ON_I2C_ERROR(err, this->write_register(0xe0, (uint8_t *)&write_buf, 1));
    esphome::delay(10);
    write_buf[0] = 0x04;
    STOP_ON_I2C_ERROR(err, this->write_register(0xe4, (uint8_t *)&write_buf, 1));
    esphome::delay(10);

    write_buf[0] = 0x00;
    write_buf[1] = 0x00;
    write_buf[2] = 0x00;
    write_buf[3] = 0x00;
    STOP_ON_I2C_ERROR(err, this->write_register(0xbc, (uint8_t *)&write_buf, 4));
    esphome::delay(10);

    ESP_LOGD(TAG, "Reset complete");
    return err;

}

esphome::i2c::ErrorCode GSL3680::read_configuration() {
    auto err = esphome::i2c::ERROR_OK;

    uint8_t buf[4];
    uint8_t write[4] = {0x12, 0x34, 0x56, 0x00};

    esphome::delay(50);
    STOP_ON_I2C_ERROR(err, this->read_register(0xf0, (uint8_t *)&buf, 4));
    ESP_LOGD(TAG, "Read configuration #1: %x, %x, %x, %x", buf[0], buf[1], buf[2], buf[3]);
    esphome::delay(20);
    STOP_ON_I2C_ERROR(err, this->write_register(0xf0, (uint8_t *)&write, 4));
    esphome::delay(20);
    STOP_ON_I2C_ERROR(err, this->read_register(0xf0, (uint8_t *)&buf, 4));
    esphome::delay(20);
    ESP_LOGD(TAG, "Read configuration #2: %x, %x, %x, %x", buf[0], buf[1], buf[2], buf[3]);
    if (buf[0] != write[0]) {
        ESP_LOGE(TAG, "Invalid configuration byte returned, got 0x%x, expected 0x12", buf[0]);
        return esphome::i2c::ERROR_UNKNOWN;
    }
    return err;
}

esphome::i2c::ErrorCode GSL3680::clear_registers() {
    // The second way sets how many fingers the chip follows in 0x80, 3 for this panel's firmware (Linux's silead.c writes
    // it there too). The first way is the vendor's own: 1 to 0x88.
    uint8_t clear_reg_regs[4] = {0xe0, 0x88, 0xe4, 0xe0};
    uint8_t clear_reg_data[4] = {0x88, 0x01, 0x04, 0x00};
    if (this->second_way_) {
        clear_reg_regs[1] = 0x80;
        clear_reg_data[1] = 0x03;
    }

    auto err = esphome::i2c::ERROR_OK;

    for (int i = 0; i < 4; i++) {
        STOP_ON_I2C_ERROR(err, this->write_register(clear_reg_regs[i], (uint8_t *)&clear_reg_data[i], 1));
        esphome::delay(20);
    }
    ESP_LOGD(TAG, "Clear registers complete");
    return err;

}

esphome::i2c::ErrorCode GSL3680::load_firmware() {
    ESP_LOGD(TAG,"Load firmware start");
    uint8_t addr;
    uint8_t wrbuf[4];
    uint16_t source_len = sizeof(GSLX680_FW) / sizeof(struct fw_data);
    auto err = esphome::i2c::ERROR_OK;

    for(int i = 0; i < source_len; i++) {
        addr = GSLX680_FW[i].offset;
        wrbuf[0] = (uint8_t)(GSLX680_FW[i].val & 0x000000ff);
        wrbuf[1] = (uint8_t)((GSLX680_FW[i].val & 0x0000ff00) >> 8);
        wrbuf[2] = (uint8_t)((GSLX680_FW[i].val & 0x00ff0000) >> 16);
        wrbuf[3] = (uint8_t)((GSLX680_FW[i].val & 0xff000000) >> 24);
        // The second way writes the page (0xf0) with four bytes too: some chips acknowledge one byte and stay on the
        // page they had.
        STOP_ON_I2C_ERROR(err, this->write_register(addr, wrbuf, addr == 0xf0 && !this->second_way_ ? 1 : 4));
        if (i % 256 == 0) App.feed_wdt();
    }
    ESP_LOGD(TAG,"Load firmware complete");
    return err;
}

// Reads the firmware back before the chip starts, for the log alone: a chip can refuse to be read, or read a word back
// differently, and run well. read_ram() is what says whether it runs.
void GSL3680::compare_firmware() {
    uint32_t page = 0;
    int words = 0, different = 0;
    uint8_t buf[4];

    for (const auto &word : GSLX680_FW) {
        if (word.offset == 0xf0) {
            page = word.val;
            for (int i = 0; i < 4; i++) buf[i] = (uint8_t)(page >> (i * 8));
            if (this->write_register(0xf0, buf, 4) != esphome::i2c::ERROR_OK) break;
            esphome::delay(1);
            App.feed_wdt();
            continue;
        }
        const auto err = this->read_register(word.offset, buf, 4);
        if (err != esphome::i2c::ERROR_OK) {
            ESP_LOGW(TAG, "The firmware cannot be read back: error %d after %d words", err, words);
            return;
        }
        words++;
        const uint32_t got = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) |
                             ((uint32_t)buf[3] << 24);
        if (got != word.val && different++ == 0)
            ESP_LOGW(TAG, "Firmware page 0x%x word 0x%x reads 0x%x, not 0x%x", (unsigned)page, (unsigned)word.offset,
                     (unsigned)got, (unsigned)word.val);
    }
    ESP_LOGW(TAG, "Firmware read back: %d of %d words differ", different, words);
}

esphome::i2c::ErrorCode GSL3680::start() {
    uint8_t write_buf[1] = {0x00};
    uint8_t addr = 0xe0;

    auto err = esphome::i2c::ERROR_OK;
    STOP_ON_I2C_ERROR(err, this->write_register(addr, (uint8_t *)&write_buf, 1));
    esphome::delay(10);
    ESP_LOGD(TAG,"Start chipset complete");

    return err;

}

// The chip writes 5a over 0xb0 once its firmware runs. It gets 300 ms for it.
esphome::i2c::ErrorCode GSL3680::read_ram() {
    uint8_t buf[4];

    auto err = esphome::i2c::ERROR_OK;
    for (int attempt = 0; attempt < 10; attempt++) {
        esphome::delay(30);
        App.feed_wdt();
        STOP_ON_I2C_ERROR(err, this->read_register(0xb0, buf, 4));
        ESP_LOGD(TAG, "Read RAM: %x, %x, %x, %x", buf[0], buf[1], buf[2], buf[3]);
        if (buf[0] == 0x5a && buf[1] == 0x5a && buf[2] == 0x5a && buf[3] == 0x5a) return err;
    }
    ESP_LOGE(TAG, "The firmware does not run: read RAM %x, %x, %x, %x, expected 5a, 5a, 5a, 5a", buf[0], buf[1], buf[2],
             buf[3]);
    return esphome::i2c::ERROR_UNKNOWN;
}


void GSL3680::update_touches() {
    uint8_t touch_data[24];
    struct gsl_touch_info cinfo{};

    auto err = this->read_register(0x80, (uint8_t *)&touch_data, 24);
    if (err != esphome::i2c::ERROR_OK) {
        ESP_LOGE(TAG, "I2C error in update_touches");
        return;
    }
    ESP_LOGV(TAG, "update_touches: %x %x %x %x %x %x %x %x", touch_data[0], touch_data[1], touch_data[2], touch_data[3], touch_data[4], touch_data[5], touch_data[6], touch_data[7]);

    // Byte 0 is the number of fingers; each finger takes four bytes from byte 4 on, room for five.
    uint8_t finger = touch_data[0] & 0x0f;
    if (finger > TOUCH_MAX_POINTS)
        finger = TOUCH_MAX_POINTS;
    for (uint8_t i = 0; i < finger; i++) {
        const uint8_t *point = touch_data + 4 + i * 4;
        cinfo.y[i] = (point[1] << 8) | point[0];
        cinfo.x[i] = ((point[3] & 0x0f) << 8) | point[2];
        cinfo.id[i] = (point[3] & 0xf0) >> 4;
    }
    cinfo.finger_num = finger;

    gsl_alg_id_main(&cinfo);
    unsigned int mask = gsl_mask_tiaoping();

    if ((mask > 0) && (mask < 0xffffffff)) {
        uint8_t buf[4] = {0xa, 0x0, 0x0, 0x0};
        this->write_register(0xf0, (uint8_t *)&buf, 4);
        buf[0] = (uint8_t)(mask & 0xff);
        buf[1] = (uint8_t)((mask >> 8) & 0xff);
        buf[2] = (uint8_t)((mask >> 16) & 0xff);
        buf[3] = (uint8_t)((mask >> 24) & 0xff);
        this->write_register(0x8, (uint8_t *)&buf, 4);
    }

    ESP_LOGV(TAG, "update_touches: touch [%d] %dx%d (%d)", cinfo.finger_num, cinfo.x[0], cinfo.y[0], mask);

    if (cinfo.finger_num >= 1) {
        // Report only the first finger: a second one resting on the glass must not swallow the tap
        this->add_raw_touch_position_(0, cinfo.x[0], cinfo.y[0]);
    }
}

}
}
