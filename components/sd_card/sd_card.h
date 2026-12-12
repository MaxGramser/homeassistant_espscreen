#pragma once
// The SD slot of a board (docs/SD_CARD.md): the one that answers the questions of sd_files.h. A task of its own brings
// the card up, notices that it went or came, and lists, reads and decodes; the main loop only hands the answers over.
//
// What it knows: the slot's pins, SPI, FAT and Espressif's JPEG decoder. What it does not: plugins, places, LVGL.
// Proof: the bench (docs/SD_CARD.md, "Tried"); its rules without hardware are photo_fit.h and sd_files.h, each with a test.
#ifdef USE_ESP32
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include <driver/sdspi_host.h>
#include <ff.h>
#include <sdmmc_cmd.h>
#include "esphome/core/component.h"
#include "esphome/components/smart_display/psram_task.h"
#include "esphome/components/smart_display/sd_files.h"

namespace esphome::sd_card {

class SdCard : public Component, public sd_files::Slot {
 public:
  void setup() override { sd_files::slot = this; }
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_pins(int clk, int cmd, int data0, int data3) { clk_ = clk; cmd_ = cmd; data0_ = data0; data3_ = data3; }
  void set_detect_pin(int pin) { detect_ = pin; }
  void set_power_pin(int pin) { power_ = pin; }
  void set_ldo_channel(int channel) { ldo_ = channel; }
  void set_spi_host(int host) { host_ = host; }

  sd_files::State state() override;
  uint32_t mounts() const override { return mounts_; }
  void submit(std::shared_ptr<sd_files::Job> job) override;

 protected:
  static void run(void *self) { static_cast<SdCard *>(self)->work_(); }
  void wanted_now_();       // someone asks for the card: the task runs, and looks for a card
  [[noreturn]] void work_();
  bool power_up_();
  esp_err_t card_up_();     // the card on its bus, its answers checked
  void what_is_it_();       // a card without a file system this reads: what it holds, in the log
  bool inserted_() const;   // by the detect pin; true on a board without one
  void mount_();
  void unmount_(sd_files::State why);
  bool answers_();          // the card that is up still answers
  void answer_(sd_files::Job &job);
  void list_(sd_files::Job &job, const std::string &below, int depth);
  // A file's bytes in PSRAM with a 0 after them, nullptr when it did not come (job.outcome says why).
  uint8_t *read_(sd_files::Job &job, size_t most, size_t reserve, size_t *size);
  bool in_pieces_(sd_files::Job &job, size_t wanted, size_t *length);
  void photo_(sd_files::Job &job);
  std::string drive_(const std::string &path) const;

  int clk_ = -1, cmd_ = -1, data0_ = -1, data3_ = -1, detect_ = -1, power_ = -1, ldo_ = 0, host_ = 2;
  std::atomic<sd_files::State> state_{sd_files::State::STARTING};
  std::atomic<uint32_t> mounts_{0}, asked_at_{0};
  bool started_ = false;
  psram_task::Task task_;
  std::mutex lock_;         // over the two lists
  std::vector<std::shared_ptr<sd_files::Job>> todo_, done_;
  // The task's own.
  bool powered_ = false, bus_ = false;
  sdspi_dev_handle_t device_ = -1;
  sdmmc_card_t *card_ = nullptr;
  FATFS *fat_ = nullptr;
  uint8_t drive_number_ = 0xFF;
};

}  // namespace esphome::sd_card
#endif
