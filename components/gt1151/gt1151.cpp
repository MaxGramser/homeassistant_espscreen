#include "gt1151.h"

#include <cctype>

#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::gt1151 {

static const char *const TAG = "gt1151.touchscreen";

static const uint8_t PRODUCT_ID[2] = {0x81, 0x40};
static const uint8_t TOUCH_STATUS[2] = {0x81, 0x4E};
static const uint8_t CLEAR_TOUCH_STATUS[3] = {0x81, 0x4E, 0x00};

#define ERROR_CHECK(err) \
  if ((err) != i2c::ERROR_OK) { \
    this->status_set_warning(LOG_STR(ESP_LOG_MSG_COMM_FAIL)); \
    return; \
  }

void GT1151Touchscreen::setup() {
  if (this->x_raw_max_ == 0 || this->y_raw_max_ == 0) {
    if (this->display_ != nullptr) {
      this->x_raw_max_ = this->display_->get_width();
      this->y_raw_max_ = this->display_->get_height();
    }
  }

  uint8_t id[11] = {0};
  auto err = this->write(PRODUCT_ID, sizeof(PRODUCT_ID));
  ERROR_CHECK(err);
  err = this->read(id, sizeof(id));
  ERROR_CHECK(err);

  uint16_t sum = 0;
  for (uint8_t byte : id)
    sum += byte;
  const bool plausible = sum != 0 && std::isalnum(static_cast<unsigned char>(id[0])) &&
                         std::isalnum(static_cast<unsigned char>(id[1])) &&
                         std::isalnum(static_cast<unsigned char>(id[2])) && id[10] != 0xFF;
  if (!plausible) {
    this->mark_failed(LOG_STR("Invalid GT1151 product ID"));
    return;
  }

  ESP_LOGI(TAG, "GT%c%c%c%c_%06X(Patch)_%04X(Mask)_%02X(SensorID)", id[0], id[1], id[2], id[3],
           (id[4] << 16) | (id[5] << 8) | id[6], (id[7] << 8) | id[8], id[10] & 0x0F);
}

void GT1151Touchscreen::update_touches() {
  this->skip_update_ = true;

  uint8_t status = 0;
  auto err = this->write(TOUCH_STATUS, sizeof(TOUCH_STATUS));
  ERROR_CHECK(err);
  err = this->read(&status, 1);
  ERROR_CHECK(err);

  if ((status & 0x80) == 0) {
    return;
  }

  const uint8_t count = status & 0x0F;
  if (count == 0) {
    this->write(CLEAR_TOUCH_STATUS, sizeof(CLEAR_TOUCH_STATUS));
    this->skip_update_ = false;
    return;
  }
  if (count > MAX_TOUCHES) {
    this->write(CLEAR_TOUCH_STATUS, sizeof(CLEAR_TOUCH_STATUS));
    return;
  }

  uint8_t data[1 + 8 * MAX_TOUCHES + 2] = {0};
  const size_t length = 1 + 8 * count + 2;
  err = this->write(TOUCH_STATUS, sizeof(TOUCH_STATUS));
  ERROR_CHECK(err);
  err = this->read(data, length);
  ERROR_CHECK(err);
  this->write(CLEAR_TOUCH_STATUS, sizeof(CLEAR_TOUCH_STATUS));

  uint8_t checksum = 0;
  for (size_t i = 0; i < length; i++)
    checksum += data[i];
  if (checksum != 0) {
    ESP_LOGW(TAG, "Checksum failed, ignoring this report");
    return;
  }

  this->skip_update_ = false;
  for (uint8_t i = 0; i < count; i++) {
    const size_t at = 1 + 8 * i;
    this->add_raw_touch_position_(data[at] & 0x0F, encode_uint16(data[at + 2], data[at + 1]),
                                  encode_uint16(data[at + 4], data[at + 3]));
  }
}

void GT1151Touchscreen::dump_config() {
  ESP_LOGCONFIG(TAG, "GT1151 Touchscreen:");
  LOG_I2C_DEVICE(this);
}

}  // namespace esphome::gt1151
