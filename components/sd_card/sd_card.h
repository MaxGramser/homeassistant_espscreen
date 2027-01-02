#pragma once
// The SD slot of a board (docs/SD_CARD.md): the one that answers the questions of sd_files.h. A task of its own brings
// the card up, notices that it went or came, and lists, reads and decodes; the main loop only hands the answers over.
//
// What it knows: the slot's pins, SPI, FAT and Espressif's JPEG decoder. What it does not: plugins, places, LVGL.
// Proof: the bench (docs/SD_CARD.md, "Tried"); its rules without hardware are photo_fit.h and sd_files.h, each with a test.
#ifdef USE_ESP32
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <driver/sdspi_host.h>
#include <ff.h>
#include <sdmmc_cmd.h>
#include "esphome/core/component.h"
#include "esphome/components/smart_display/psram_task.h"
#include "esphome/components/smart_display/sd_files.h"
#include "fat_volume.h"

namespace esphome::sd_card {

class SdCard : public Component, public sd_files::Slot {
 public:
  void setup() override {
    if (prepare_ && !prepare_()) { mark_failed(); return; }
    volume_.gone = [this] { return !inserted_() || !answers_(); };
    volume_.on_changed = [this] { measure_(); };
    sd_files::slot = this;
  }
  void loop() override;
  void on_shutdown() override;  // the card is let go between two pieces of work, before the chip starts again
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_pins(int clk, int cmd, int data0, int data3) { clk_ = clk; cmd_ = cmd; data0_ = data0; data3_ = data3; }
  void set_detect_pin(int pin) { detect_ = pin; }
  void set_power_pin(int pin) { power_ = pin; }
  void set_ldo_channel(int channel) { ldo_ = channel; }
  void set_prepare(std::function<bool()> prepare) { prepare_ = prepare; }
  void set_native_sdmmc(bool native) { native_sdmmc_ = native; }
  std::function<bool()> prepare_;
  void set_spi_host(int host) { host_ = host; }

  sd_files::State state() override;
  uint32_t mounts() const override { return mounts_; }
  void submit(std::shared_ptr<sd_files::Job> job) override;
  // For storage_link (sd_files.h says what each is).
  sd_files::State seen() const override { return state_; }
  void look() override;
  storage::Space space() const override;
  uint32_t changes() const override { return changes_; }
  bool with(const std::function<void(storage::Volume &)> &work) override;

 protected:
  static void run(void *self) { static_cast<SdCard *>(self)->work_(); }
  void wanted_now_();       // someone asks for the card: the task runs, and looks for a card
  void start_();
  void wake_();
  void measure_();          // the room on the card, read from its file system
  bool stride_there_();     // the one piece of memory everything of the card goes through
  // A card nobody uses has its file system, its bus and that memory let go, 8 KB and more inside the chip, and keeps its
  // power: the slot goes on saying it is there. A look is then a word to it by hand, and work brings it back in 70 ms.
  void rest_();
  bool back_();
  enum class Word : uint8_t { SAME, NONE, OTHER };  // the card as it was left, no card, or one that started anew
  Word ask_by_hand_();
  void tear_down_();
  [[noreturn]] void work_();
  bool power_up_();
  bool bus_up_();
  void bus_down_();
  FRESULT open_file_system_();
  esp_err_t card_up_();     // the card on its bus, its answers checked
  void free_the_card_();    // out of a write the screen was cut off in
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
  std::atomic<uint32_t> mounts_{0}, asked_at_{0}, changes_{0};
  std::atomic<bool> look_now_{false}, started_{false}, stopping_{false}, stopped_{false};
  psram_task::Task task_;
  mutable std::mutex lock_;  // over the lists, the room and the task's start
  std::vector<std::shared_ptr<sd_files::Job>> todo_, done_;
  // Work for the card from another task, which waits in with() until it is done.
  struct Errand { const std::function<void(storage::Volume &)> *work; bool done = false, ran = false; };
  std::vector<Errand *> errands_;
  std::condition_variable errand_done_;
  storage::Space space_{};
  // The task's own.
  bool native_sdmmc_ = false, native_host_up_ = false, native_card_up_ = false;
  bool powered_ = false, bus_ = false;
  sdspi_dev_handle_t device_ = -1;
  sdmmc_card_t *card_ = nullptr;
  FATFS *fat_ = nullptr;
  fat_card::FatVolume volume_;
  uint8_t *stride_ = nullptr;
  bool measured_ = false, resting_ = false;
  uint32_t used_at_ = 0, measure_at_ = 0;
  sdmmc_cid_t cid_{};          // whose card it was when it was left
  uint8_t drive_number_ = 0xFF;
};

}  // namespace esphome::sd_card
#endif
