// The air sensors on a board's second chip as sensors of the screen (chip_air.h).
#include "chip_air.h"

#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::chip_link {

namespace {
const char *const TAG = "chip_air";
constexpr uint32_t ASK_MS = 3000;
// A chip that said nothing for this long has no readings: it restarts, or went away.
constexpr uint32_t SILENT_MS = 30000;
// Before the restart that shows new sensors: long enough for the app to hear that the chip's firmware is on.
constexpr uint32_t RESTART_MS = 8000;
constexpr uint32_t KEPT = 0x54414952;  // "TAIR"
}  // namespace

void ChipAir::setup() {
  this->kept_ = global_preferences->make_preference<uint8_t>(KEPT, true);
  if (!this->kept_.load(&this->known_)) this->known_ = 0;
  this->shown_ = this->known_;
  for (uint8_t kind = 0; kind < chip_readings::KINDS; ++kind) {
    if (this->sensors_[kind] != nullptr) this->sensors_[kind]->set_internal(!chip_readings::shown(this->shown_, static_cast<chip_readings::Kind>(kind)));
  }
  this->link_->on_readings([this](const uint8_t *payload, size_t size) { this->heard_(payload, size); });
}

void ChipAir::loop() {
  const uint32_t now = millis();
  if (this->restart_at_ != 0 && static_cast<int32_t>(now - this->restart_at_) >= 0) {
    ESP_LOGI(TAG, "Restarting once, to show the sensors that were found in Home Assistant");
    this->restart_at_ = 0;
    App.safe_reboot();
    return;
  }
  if (now - this->asked_ < ASK_MS) return;
  this->asked_ = now;
  if (this->link_->senses()) this->link_->send(chip_protocol::SENSE, nullptr, 0);
  if (this->heard_at_ != 0 && now - this->heard_at_ >= SILENT_MS) {
    this->heard_at_ = 0;
    this->last_ = {};
    this->publish_();
  }
}

void ChipAir::heard_(const uint8_t *payload, size_t size) {
  if (!chip_readings::parse(payload, size, this->last_)) return;
  this->heard_at_ = millis() | 1;
  const uint8_t known = chip_readings::learned(this->known_, this->last_.which);
  if (known != this->known_) {
    this->known_ = known;
    // Written now: the restart, or someone pulling the plug, comes soon after.
    if (this->kept_.save(&this->known_)) global_preferences->sync();
    if (!chip_readings::shows_the_same(known, this->shown_)) this->restart_at_ = (millis() + RESTART_MS) | 1;
  }
  this->publish_();
}

void ChipAir::publish_() {
  for (uint8_t kind = 0; kind < chip_readings::KINDS; ++kind) {
    auto *sensor = this->sensors_[kind];
    if (sensor == nullptr || sensor->is_internal()) continue;
    if (this->paces_[kind].now(this->last_.value[kind], millis())) sensor->publish_state(this->last_.value[kind]);
  }
}

void ChipAir::dump_config() {
  const char *plug = this->plug();
  ESP_LOGCONFIG(TAG, "Air sensors of the second chip: CO2 %s, VOC %s, loose temperature sensor %s", YESNO(this->known_ & chip_protocol::READS_CO2),
                YESNO(this->known_ & chip_protocol::READS_VOC), plug != nullptr ? plug : "none");
}

}  // namespace esphome::chip_link
