#include "sd_card.h"
#ifdef USE_ESP32
#include <algorithm>
#include <cstring>
#include <diskio_impl.h>
#include <diskio_sdmmc.h>
#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <driver/spi_master.h>
#if defined(USE_ESP32_VARIANT_ESP32S3)
#include <driver/sdmmc_host.h>
#endif
#include <esp_heap_caps.h>
#include <esp_jpeg_dec.h>
#include <sd_protocol_defs.h>
#include <soc/soc_caps.h>
#if __has_include(<esp_ldo_regulator.h>)
#include <esp_ldo_regulator.h>
#endif
#include "esphome/core/hal.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "photo_fit.h"
#include "progressive.h"

// ESP-IDF's own (sdmmc_common.h, not among its public headers): tells a card that counts in bytes how long a block is.
extern "C" esp_err_t sdmmc_send_cmd_set_blocklen(sdmmc_card_t *card, sdmmc_csd_t *csd);

namespace esphome::sd_card {

using sd_files::Job;
using sd_files::Kind;
using sd_files::Outcome;
using sd_files::State;

static const char *const TAG = "sd_card";
// How long after the last question the task still looks whether a card came or went, and how often.
constexpr uint32_t WANTED_MS = 10000, LOOK_MS = 2000;
// How long after its last work the card is let go of.
constexpr uint32_t REST_MS = 2000;
// An empty slot without a detect pin is only known by asking a card that is not there, which takes a while and leaves
// ESP-IDF's own errors in the log: seldom.
constexpr uint32_t LOOK_EMPTY_MS = 10000;
// A read goes through this much memory inside the chip: the SPI's DMA writes there, and a whole run of sectors is one
// command. Straight into PSRAM ESP-IDF reads one sector a command.
constexpr size_t STRIDE = 8192;
// What a photo leaves free in PSRAM for everything else of the screen.
#if defined(USE_ESP32_VARIANT_ESP32P4)
constexpr size_t SPARE = 2u << 20;
#else
constexpr size_t SPARE = 1u << 20;  // 8 MB in all, of which about 4 are free
#endif
// The main loop's neighbour, never before it: the decoder runs a second or more without a pause.
constexpr UBaseType_t PRIORITY = 1;
constexpr uint32_t STACK = 8192;
#if defined(USE_ESP32_VARIANT_ESP32P4)
constexpr BaseType_t CORE = 1;  // away from LVGL (picture_engine's stream_core)
#else
constexpr BaseType_t CORE = 0;
#endif

void SdCard::dump_config() {
  if (native_sdmmc_) {
    ESP_LOGCONFIG(TAG, "SDMMC 1-bit: CLK GPIO%d, CMD GPIO%d, D0 GPIO%d", clk_, cmd_, data0_);
    return;
  }
  ESP_LOGCONFIG(TAG, "SD card:\n  CLK GPIO%d, CMD GPIO%d, D0 GPIO%d, D3 GPIO%d on SPI%d\n  Started when someone asks",
                clk_, cmd_, data0_, data3_, host_);
}

// ---- The main loop's side ----
void SdCard::wanted_now_() {
  const uint32_t now = millis();
  asked_at_ = now ? now : 1;
  start_();
}
void SdCard::start_() {
  if (started_) return;
  std::lock_guard<std::mutex> hold(lock_);  // the main loop and the link's task may both be the first
  if (started_) return;
  started_ = psram_task::start(task_, run, "sd_card", STACK, this, PRIORITY, CORE);
  if (!started_) ESP_LOGW(TAG, "No memory for the card's task");
}
void SdCard::wake_() {
  if (started_) xTaskNotifyGive(task_.handle);
}
void SdCard::look() {
  look_now_ = true;
  start_();
  wake_();
}
storage::Space SdCard::space() const {
  std::lock_guard<std::mutex> hold(lock_);
  return space_;
}
bool SdCard::with(const std::function<void(storage::Volume &)> &work) {
  wanted_now_();
  if (!started_) return false;
  Errand errand{&work};
  std::unique_lock<std::mutex> hold(lock_);
  if (stopped_) return false;
  errands_.push_back(&errand);
  hold.unlock();
  wake_();
  hold.lock();
  errand_done_.wait(hold, [&errand] { return errand.done; });
  return errand.ran;
}
State SdCard::state() {
  wanted_now_();
  return state_;
}
void SdCard::submit(std::shared_ptr<Job> job) {
  {
    std::lock_guard<std::mutex> hold(lock_);
    // Nobody waits for a dropped one: a screensaver that came and went a hundred times in a minute left a hundred folders
    // and photos in line behind the one being decoded, and the memory inside the chip ran out (2026-12-12).
    todo_.erase(std::remove_if(todo_.begin(), todo_.end(), [](const auto &j) { return j->dropped.load(); }), todo_.end());
    todo_.push_back(std::move(job));
  }
  wanted_now_();
  wake_();
}
void SdCard::on_shutdown() {
  if (!started_) return;
  stopping_ = true;
  wake_();
  // A piece of work is short, a photo is not: what has not stopped by then is cut off, and free_the_card_ is there for it.
  const uint32_t from = millis();
  while (!stopped_ && millis() - from < 1500) {
    App.feed_wdt();
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
void SdCard::loop() {
  if (!started_) return;
  std::vector<std::shared_ptr<Job>> ready;
  {
    std::lock_guard<std::mutex> hold(lock_);
    ready.swap(done_);
  }
  for (auto &job : ready)
    if (!job->dropped && job->done) job->done(*job);
}

// ---- The task's side ----
void SdCard::work_() {
  uint32_t looked = 0;
  for (;;) {
    if (stopping_) {
      unmount_(State::EMPTY);
      std::lock_guard<std::mutex> hold(lock_);
      for (auto *errand : errands_) errand->done = true;
      errands_.clear();
      errand_done_.notify_all();
      stopped_ = true;
    }
    if (stopped_) vTaskSuspend(nullptr);
    std::shared_ptr<Job> job;
    Errand *errand = nullptr;
    {
      std::lock_guard<std::mutex> hold(lock_);
      if (!todo_.empty()) {
        job = std::move(todo_.front());
        todo_.erase(todo_.begin());
      } else if (!errands_.empty()) {  // after every photo the glass waits for
        errand = errands_.front();
        errands_.erase(errands_.begin());
      }
    }
    const uint32_t now = millis();
    if (look_now_.exchange(false)) looked = 0;
    const bool wanted = !looked || job || now - asked_at_ < WANTED_MS;
    const uint32_t pause = card_ || resting_ || detect_ >= 0 ? LOOK_MS : LOOK_EMPTY_MS;
    if (wanted && (!looked || now - looked >= pause)) {
      looked = now ? now : 1;
      if (resting_) {
        const Word word = inserted_() ? ask_by_hand_() : Word::NONE;
        if (word != Word::SAME) {
          ESP_LOGI(TAG, word == Word::NONE ? "The card is gone" : "Another card, or the same one put back");
          unmount_(State::EMPTY);
        }
      }
      if (card_ && (!inserted_() || !answers_())) {
        ESP_LOGI(TAG, "The card is gone");
        unmount_(State::EMPTY);
      }
      // A card that could not be read is tried again once it was out: with a detect pin that is seen, else every look.
      if (!inserted_()) state_ = State::EMPTY;
      else if (!card_ && !resting_ && (state_ != State::UNREADABLE || detect_ < 0)) mount_();
    }
    if ((errand || (job && !job->dropped)) && resting_) back_();
    if (errand || job) used_at_ = millis();
    if (errand) {
      const bool run = card_ && stride_there_();
      if (run) (*errand->work)(volume_);
      std::lock_guard<std::mutex> hold(lock_);
      errand->ran = run;
      errand->done = true;
      errand_done_.notify_all();
      continue;
    }
    if (!job) {
      // Read when nothing waits for it: a large card of FAT32 takes seconds to count.
      if (card_ && !measured_ && static_cast<int32_t>(now - measure_at_) >= 0) measure_();
      if (!native_sdmmc_ && card_ && measured_ && !volume_.busy() && now - used_at_ >= REST_MS) rest_();
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
      continue;
    }
    if (!job->dropped) {
      if (card_) answer_(*job);
      else job->outcome = Outcome::MISSING;
      used_at_ = millis();
    }
    std::lock_guard<std::mutex> hold(lock_);
    done_.push_back(std::move(job));  // also a dropped one: what it holds is let go on the main loop
  }
}

bool SdCard::power_up_() {
  if (powered_) return true;
  if (detect_ >= 0) {
    gpio_set_direction(static_cast<gpio_num_t>(detect_), GPIO_MODE_INPUT);
    gpio_set_pull_mode(static_cast<gpio_num_t>(detect_), GPIO_PULLUP_ONLY);
  }
#if defined(SOC_GP_LDO_SUPPORTED) && __has_include(<esp_ldo_regulator.h>)
  if (ldo_ > 0) {
    esp_ldo_channel_handle_t channel = nullptr;  // kept for as long as the screen runs
    esp_ldo_channel_config_t config{};
    config.chan_id = ldo_;
    config.voltage_mv = 3300;
    const esp_err_t err = esp_ldo_acquire_channel(&config, &channel);
    if (err != ESP_OK) {
      ESP_LOGW(TAG, "Regulator %d for the slot's pins: %s", ldo_, esp_err_to_name(err));
      return false;
    }
  }
#endif
  if (power_ >= 0) {
    // Off first: a card that was left in the middle of something starts afresh.
    gpio_set_direction(static_cast<gpio_num_t>(power_), GPIO_MODE_OUTPUT);
    gpio_set_level(static_cast<gpio_num_t>(power_), 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(static_cast<gpio_num_t>(power_), 1);
  }
  vTaskDelay(pdMS_TO_TICKS(100));
  powered_ = true;
  return true;
}

bool SdCard::inserted_() const {
  return detect_ < 0 || !powered_ || gpio_get_level(static_cast<gpio_num_t>(detect_)) == 0;
}

bool SdCard::bus_up_() {
  if (bus_) return true;
  if (native_sdmmc_) {
#if defined(USE_ESP32_VARIANT_ESP32S3)
    bus_ = true;
    return true;
#else
    return false;
#endif
  }
  const auto host_id = static_cast<spi_host_device_t>(host_ - 1);  // SPI2_HOST is 1
  spi_bus_config_t bus{};
  bus.mosi_io_num = cmd_;
  bus.miso_io_num = data0_;
  bus.sclk_io_num = clk_;
  bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.max_transfer_sz = static_cast<int>(STRIDE);
  const esp_err_t err = spi_bus_initialize(host_id, &bus, SPI_DMA_CH_AUTO);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "SPI%d for the card: %s", host_, esp_err_to_name(err));
    return false;
  }
  // A slot wired for four data lines has pull-ups; these help one that has not.
  for (const int pin : {cmd_, data0_, data3_}) gpio_set_pull_mode(static_cast<gpio_num_t>(pin), GPIO_PULLUP_ONLY);
  bus_ = true;
  return true;
}
FRESULT SdCard::open_file_system_() {
  // The file system, read by FatFs itself: no path of the screen's firmware leads to the card but this component's.
  fat_ = static_cast<FATFS *>(heap_caps_calloc(1, sizeof(FATFS), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (!fat_ || ff_diskio_get_drive(&drive_number_) != ESP_OK) return FR_NOT_ENOUGH_CORE;
  ff_diskio_register_sdmmc(drive_number_, card_);
  return f_mount(fat_, drive_("").c_str(), 1);
}

void SdCard::mount_() {
  if (!power_up_()) { state_ = State::UNREADABLE; return; }
  if (!inserted_()) { state_ = State::EMPTY; return; }
  if (!bus_up_()) { state_ = State::UNREADABLE; return; }
  // An empty slot stays one while it is asked again: it neither blinks on the glass nor fills the log.
  const State was = state_;
  if (was != State::UNREADABLE && was != State::EMPTY) state_ = State::STARTING;
  const uint32_t began = millis();
  esp_err_t err = card_up_();
  if (err != ESP_OK) {
    tear_down_();
    free_the_card_();
    err = card_up_();
  }
  if (err != ESP_OK) {
    // Without a detect pin a slot that does not answer is most often an empty one.
    const State now = detect_ >= 0 ? State::UNREADABLE : State::EMPTY;
    if (was != now) ESP_LOGW(TAG, "No card that answers: %s", esp_err_to_name(err));
    unmount_(now);
    return;
  }
  const FRESULT mounted = open_file_system_();
  if (mounted == FR_NOT_ENOUGH_CORE) {
    ESP_LOGW(TAG, "No memory to read the card");
    unmount_(State::UNREADABLE);
    return;
  }
  if (mounted != FR_OK) {
    // Said once: nothing here formats a card, so it is the person's to do.
    if (state_ != State::UNREADABLE) {
      ESP_LOGW(TAG, "The card answers, but holds no FAT32 or exFAT that can be read (%d)", (int) mounted);
      what_is_it_();
    }
    unmount_(State::UNREADABLE);
    return;
  }
  measured_ = false;
  measure_at_ = used_at_ = millis();
  cid_ = card_->cid;
  ++mounts_;
  ++changes_;
  state_ = State::READY;
  ESP_LOGI(TAG, "Card %s of %llu MB, %s, ready in %u ms", card_->cid.name,
           static_cast<unsigned long long>(card_->csd.capacity) * card_->csd.sector_size >> 20,
           fat_->fs_type == FS_EXFAT ? "exFAT" : "FAT", (unsigned) (millis() - began));
}
// The screen can start again in the middle of a write (a crash, an update that could not wait), while the card has its power
// on: it goes on waiting for the rest of its block and answers nothing, until someone takes it out (2026-12-12, a restart a
// second into a file). So: the rest of a block, which the card throws away because its checksum is wrong (ESP-IDF switches
// that check on), the token that ends a write, and the command that ends a read.
void SdCard::free_the_card_() {
  if (native_sdmmc_) return;
  const auto cs = static_cast<gpio_num_t>(data3_);
  spi_device_interface_config_t config{};
  config.clock_speed_hz = 400000;
  config.spics_io_num = -1;
  config.queue_size = 1;
  spi_device_handle_t device = nullptr;
  if (spi_bus_add_device(static_cast<spi_host_device_t>(host_ - 1), &config, &device) != ESP_OK) return;
  gpio_set_direction(cs, GPIO_MODE_OUTPUT);
  const auto send = [device](const uint8_t *bytes, size_t size) {
    alignas(4) uint8_t out[64], in[64];
    std::memset(out, 0xFF, sizeof out);
    if (bytes) std::memcpy(out, bytes, size);
    spi_transaction_t t{};
    t.length = size * 8;
    t.tx_buffer = out;
    t.rx_buffer = in;
    return spi_device_polling_transmit(device, &t) == ESP_OK && in[size - 1] == 0xFF;
  };
  const auto ready = [&send] {
    for (int i = 0; i < 250; ++i) {
      if (send(nullptr, 8)) return;
      vTaskDelay(pdMS_TO_TICKS(2));
    }
  };
  gpio_set_level(cs, 0);
  for (int i = 0; i < 9; ++i) send(nullptr, 64);
  ready();
  static constexpr uint8_t END_OF_WRITE[] = {0xFF, 0xFD, 0xFF, 0xFF}, END_OF_READ[] = {0xFF, 0x4C, 0, 0, 0, 0, 0x61, 0xFF};
  send(END_OF_WRITE, sizeof END_OF_WRITE);
  ready();
  send(END_OF_READ, sizeof END_OF_READ);
  ready();
  gpio_set_level(cs, 1);
  send(nullptr, 16);
  spi_bus_remove_device(device);
}
esp_err_t SdCard::card_up_() {
  if (native_sdmmc_) {
#if defined(USE_ESP32_VARIANT_ESP32S3)
    if (native_host_up_) return ESP_ERR_INVALID_STATE;
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    host.flags |= SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = static_cast<gpio_num_t>(clk_);
    slot.cmd = static_cast<gpio_num_t>(cmd_);
    slot.d0 = static_cast<gpio_num_t>(data0_);
    slot.d1 = slot.d2 = slot.d3 = slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
    slot.cd = slot.wp = GPIO_NUM_NC;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_err_t err = host.init();
    if (err != ESP_OK) return err;
    native_host_up_ = true;
    err = sdmmc_host_init_slot(host.slot, &slot);
    if (err != ESP_OK) return err;
    card_ = static_cast<sdmmc_card_t *>(heap_caps_calloc(1, sizeof(sdmmc_card_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!card_) return ESP_ERR_NO_MEM;
    err = sdmmc_card_init(&host, card_);
    native_card_up_ = err == ESP_OK;
    if (native_card_up_ && sdmmc_host_set_cclk_always_on(host.slot, false) != ESP_OK)
      ESP_LOGW(TAG, "SDMMC clock gating unavailable");
    return err;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
  }
  const auto host_id = static_cast<spi_host_device_t>(host_ - 1);
  sdspi_device_config_t config = SDSPI_DEVICE_CONFIG_DEFAULT();
  config.gpio_cs = static_cast<gpio_num_t>(data3_);
  config.host_id = host_id;
  esp_err_t err = sdspi_host_init();
  if (err != ESP_OK) return err;
  sdspi_dev_handle_t handle = -1;
  err = sdspi_host_init_device(&config, &handle);
  if (err != ESP_OK) return err;
  device_ = handle;
  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = handle;
  card_ = static_cast<sdmmc_card_t *>(heap_caps_calloc(1, sizeof(sdmmc_card_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!card_) return ESP_ERR_NO_MEM;
  err = sdmmc_card_init(&host, card_);
  // A card of 2 GB or less counts its memory in bytes, a larger one in sectors, and the card says which twice: in its OCR
  // and by the version of its CSD. ESP-IDF goes by the OCR alone, and a 2 GB card was found whose OCR claims sectors while
  // it counts in bytes (2026-12-12): every sector but the first came from the wrong place, and the card seemed empty. The
  // CSD decides: its first version exists only for cards that count in bytes. Such a card also has to be told that a
  // block is 512 bytes, which ESP-IDF did not do for what it took for a large one.
  if (err == ESP_OK && card_->csd.csd_ver == SD_CSD_CSDVER_1_0 && (card_->ocr & SD_OCR_SDHC_CAP)) {
    ESP_LOGD(TAG, "The card says it counts in sectors, but is one that counts in bytes");
    card_->ocr &= ~SD_OCR_SDHC_CAP;
    err = sdmmc_send_cmd_set_blocklen(card_, &card_->csd);
  }
  return err;
}
void SdCard::what_is_it_() {
  auto *sector = static_cast<uint8_t *>(heap_caps_aligned_calloc(64, 1, 512, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (!sector) return;
  // What a formatter leaves in a first sector's name field: "MSDOS5.0", "EXFAT   ", "NTFS    ".
  const auto name = [&](uint32_t at) {
    std::string text(8, '.');
    if (sdmmc_read_sectors(card_, sector, at, 1) != ESP_OK) return std::string("unread");
    for (int i = 0; i < 8; ++i)
      if (sector[3 + i] >= 0x20 && sector[3 + i] < 0x7F) text[i] = static_cast<char>(sector[3 + i]);
    return text;
  };
  ESP_LOGW(TAG, "Its first sector says \"%s\"", name(0).c_str());
  uint8_t table[64];
  std::memcpy(table, sector + 446, sizeof table);
  const bool partitions = sector[510] == 0x55 && sector[511] == 0xAA;
  for (int i = 0; partitions && i < 4; ++i) {
    const uint8_t *entry = table + 16 * i;
    uint32_t at;
    std::memcpy(&at, entry + 8, 4);
    if (entry[4]) ESP_LOGW(TAG, "Partition %d, type %02x, says \"%s\"", i + 1, entry[4], name(at).c_str());
  }
  heap_caps_free(sector);
}
void SdCard::measure_() {
  const uint32_t began = millis();
  DWORD clusters = 0;
  FATFS *fat = nullptr;
  storage::Space space;
  if (f_getfree(drive_("").c_str(), &clusters, &fat) == FR_OK && fat) {
#if FF_MAX_SS != FF_MIN_SS
    const uint64_t cluster = static_cast<uint64_t>(fat->csize) * fat->ssize;
#else
    const uint64_t cluster = static_cast<uint64_t>(fat->csize) * FF_MAX_SS;
#endif
    space.mb = static_cast<uint32_t>((fat->n_fatent - 2) * cluster >> 20);
    space.free_mb = static_cast<uint32_t>(clusters * cluster >> 20);
    space.exfat = fat->fs_type == FS_EXFAT;
  } else {  // what was known stays, and it is tried again
    measured_ = false;
    measure_at_ = millis() + 5000;
    ESP_LOGW(TAG, "The room on the card could not be read");
    return;
  }
  measured_ = true;
  {
    std::lock_guard<std::mutex> hold(lock_);
    space_ = space;
  }
  ++changes_;
  ESP_LOGD(TAG, "%u of %u MB free, counted in %u ms", (unsigned) space.free_mb, (unsigned) space.mb, (unsigned) (millis() - began));
}
void SdCard::unmount_(State why) {
  if (card_ || resting_) {
    std::lock_guard<std::mutex> hold(lock_);
    space_ = {};
    ++changes_;
  }
  resting_ = false;
  tear_down_();
  bus_down_();
  state_ = why;
}
void SdCard::bus_down_() {
  if (native_sdmmc_) { bus_ = false; return; }
  if (bus_ && spi_bus_free(static_cast<spi_host_device_t>(host_ - 1)) == ESP_OK) bus_ = false;
}
bool SdCard::stride_there_() {
  if (!stride_) stride_ = static_cast<uint8_t *>(heap_caps_aligned_alloc(64, STRIDE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (stride_) volume_.use(drive_(""), stride_, STRIDE);
  return stride_ != nullptr;
}
void SdCard::rest_() {
  tear_down_();
  bus_down_();
  resting_ = true;
}
bool SdCard::back_() {
  const bool same = inserted_() && ask_by_hand_() == Word::SAME;
  resting_ = false;
  if (same && bus_up_() && card_up_() == ESP_OK && !std::memcmp(&card_->cid, &cid_, sizeof cid_) && open_file_system_() == FR_OK) return true;
  // Not the card it was: as if it was taken out, and one put in.
  resting_ = true;
  unmount_(State::EMPTY);
  mount_();
  return card_ != nullptr;
}
// CMD13 over the four wires, without a driver: a card that has been ready answers two zeros, one that lost its power in
// between says it is idle or does not know the command, and an empty slot leaves the line high.
SdCard::Word SdCard::ask_by_hand_() {
  const auto clk = static_cast<gpio_num_t>(clk_), cmd = static_cast<gpio_num_t>(cmd_), in = static_cast<gpio_num_t>(data0_), cs = static_cast<gpio_num_t>(data3_);
  gpio_set_level(clk, 0);
  gpio_set_level(cmd, 1);
  gpio_set_level(cs, 1);
  for (const gpio_num_t pin : {clk, cmd, cs}) { gpio_reset_pin(pin); gpio_set_level(pin, pin != clk); gpio_set_direction(pin, GPIO_MODE_OUTPUT); }
  gpio_reset_pin(in);
  gpio_set_direction(in, GPIO_MODE_INPUT);
  gpio_set_pull_mode(in, GPIO_PULLUP_ONLY);
  const auto byte = [&](uint8_t out) {
    uint8_t got = 0;
    for (int bit = 7; bit >= 0; --bit) {
      gpio_set_level(cmd, out >> bit & 1);
      esp_rom_delay_us(1);
      gpio_set_level(clk, 1);
      esp_rom_delay_us(1);
      got = static_cast<uint8_t>(got << 1 | gpio_get_level(in));
      gpio_set_level(clk, 0);
    }
    return got;
  };
  Word word = Word::NONE;
  for (int turn = 0; turn < 3 && word == Word::NONE; ++turn) {  // an answer may be lost on a long line
    byte(0xFF);
    gpio_set_level(cs, 0);
    byte(0xFF);
    for (const uint8_t b : {0x4D, 0x00, 0x00, 0x00, 0x00, 0x0D}) byte(b);
    uint8_t first = 0xFF;
    for (int i = 0; i < 9 && first == 0xFF; ++i) first = byte(0xFF);
    const uint8_t second = byte(0xFF);
    gpio_set_level(cs, 1);
    byte(0xFF);
    if (first != 0xFF) word = first == 0 && second == 0 ? Word::SAME : Word::OTHER;
  }
  // The wires as a driver leaves them: pulled up, so the card is not spoken to.
  for (const gpio_num_t pin : {cmd, cs, clk}) gpio_reset_pin(pin);
  return word;
}
void SdCard::tear_down_() {
  volume_.down();  // before the file system goes: it points into that
  heap_caps_free(stride_);
  stride_ = nullptr;
  if (drive_number_ != 0xFF) {
    f_mount(nullptr, drive_("").c_str(), 0);
    ff_diskio_unregister(drive_number_);
    drive_number_ = 0xFF;
  }
  heap_caps_free(fat_);
  fat_ = nullptr;
#if defined(USE_ESP32_VARIANT_ESP32S3)
  if (native_sdmmc_) {
    // ESP-IDF 5.5: card_ is caller-owned; release the host before freeing it.
    native_card_up_ = false;
    if (native_host_up_) {
      if (sdmmc_host_deinit() == ESP_OK) native_host_up_ = false;
      else ESP_LOGE(TAG, "SDMMC host teardown failed; restart required");
    }
  }
#endif
  if (device_ != -1) sdspi_host_remove_device(device_);
  device_ = -1;
  heap_caps_free(card_);
  card_ = nullptr;
}
bool SdCard::answers_() {
  // Twice: one answer may be lost on a long line.
  return sdmmc_get_status(card_) == ESP_OK || sdmmc_get_status(card_) == ESP_OK;
}
std::string SdCard::drive_(const std::string &path) const { return std::string(1, static_cast<char>('0' + drive_number_)) + ":" + path; }

static Outcome outcome_of(FRESULT result) {
  switch (result) {
    case FR_OK: return Outcome::DONE;
    case FR_NO_FILE: case FR_NO_PATH: case FR_INVALID_NAME: return Outcome::MISSING;
    default: return Outcome::FAILED;
  }
}

void SdCard::answer_(Job &job) {
  const uint32_t began = millis();
  switch (job.kind) {
    case Kind::LIST:
      list_(job, "", 0);
      std::sort(job.entries.begin(), job.entries.end(), [](const auto &a, const auto &b) { return a.name < b.name; });
      ESP_LOGD(TAG, "A folder: %u entries in %u ms", (unsigned) job.entries.size(), (unsigned) (millis() - began));
      break;
    case Kind::READ:
      job.data = read_(job, job.most, SPARE, &job.size);
      break;
    case Kind::PHOTO:
      photo_(job);
      break;
  }
}

void SdCard::list_(Job &job, const std::string &below, int depth) {
  const std::string base = job.path == "/" ? std::string() : job.path;
  std::vector<std::string> folders;
  {
    FF_DIR dir;
    const std::string path = base + (below.empty() ? "" : "/" + below);
    const FRESULT opened = f_opendir(&dir, drive_(path.empty() ? "/" : path).c_str());
    if (depth == 0) job.outcome = outcome_of(opened);
    if (opened != FR_OK) return;
    // A FILINFO holds a name of 255 letters: not on the stack of a walk four folders deep.
    auto info = std::make_unique<FILINFO>();
    while (job.entries.size() < job.most && !job.dropped) {
      const FRESULT read = f_readdir(&dir, info.get());
      if (read != FR_OK) { job.outcome = Outcome::FAILED; break; }
      if (!info->fname[0]) break;
      const std::string name = info->fname;
      if (sd_files::hidden(name) || (info->fattrib & (AM_HID | AM_SYS))) continue;
      const std::string full = below.empty() ? name : below + "/" + name;
      const bool folder = info->fattrib & AM_DIR;
      if (folder && job.deep && depth < sd_files::DEPTH_MAX) folders.push_back(full);
      if (folder ? !job.endings.empty() : !sd_files::ends_with(name, job.endings)) continue;
      if (base.size() + 1 + full.size() > sd_files::PATH_MAX_BYTES) continue;  // it could not be asked for
      job.entries.push_back({roomy::text(full), folder ? 0 : static_cast<uint32_t>(std::min<uint64_t>(info->fsize, UINT32_MAX)), folder});
    }
    f_closedir(&dir);
  }
  for (const auto &folder : folders)
    if (job.outcome == Outcome::DONE && job.entries.size() < job.most) list_(job, folder, depth + 1);
}

uint8_t *SdCard::read_(Job &job, size_t most, size_t reserve, size_t *size) {
  auto file = std::make_unique<FIL>();
  const FRESULT opened = f_open(file.get(), drive_(job.path).c_str(), FA_READ);
  job.outcome = outcome_of(opened);
  if (opened != FR_OK) return nullptr;
  // exFAT holds files larger than a size_t counts: such a one is too large, whatever its lower half says.
  const FSIZE_t exact = f_size(file.get());
  const size_t length = exact > most ? most + 1 : static_cast<size_t>(exact);
  uint8_t *data = nullptr, *const stride = stride_there_() ? stride_ : nullptr;
  bool whole = false;
  if (length > most || heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < length + reserve) {
    ESP_LOGW(TAG, "A file of %llu KB is too large for this screen now",
             static_cast<unsigned long long>(exact) >> 10);
  } else {
    data = static_cast<uint8_t *>(heap_caps_malloc(length + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    size_t at = 0;
    while (data && stride && at < length && !job.dropped) {
      UINT got = 0;
      if (f_read(file.get(), stride, static_cast<UINT>(std::min(STRIDE, length - at)), &got) != FR_OK || !got) break;
      std::memcpy(data + at, stride, got);
      at += got;
    }
    whole = data && stride && at == length;
  }
  f_close(file.get());
  if (!whole) {
    const bool shortage = length <= most && (!data || !stride);
    heap_caps_free(data);
    job.outcome = shortage ? Outcome::SHORT : Outcome::FAILED;
    return nullptr;
  }
  data[length] = 0;
  *size = length;
  return data;
}

// A decoder for one photo, closed as it goes out of scope.
struct Decoder {
  jpeg_dec_handle_t handle = nullptr;
  jpeg_dec_io_t io{};
  jpeg_dec_header_info_t header{};
  Decoder(uint8_t *data, size_t length, const photo_fit::Plan &plan, int turn) {
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;  // LVGL's own pixels
    config.scale.width = static_cast<uint16_t>(plan.scale_w);
    config.scale.height = static_cast<uint16_t>(plan.scale_h);
    config.rotate = turn == 90 ? JPEG_ROTATE_90D : turn == 180 ? JPEG_ROTATE_180D : turn == 270 ? JPEG_ROTATE_270D : JPEG_ROTATE_0D;
    if (jpeg_dec_open(&config, &handle) != JPEG_ERR_OK) { handle = nullptr; return; }
    io.inbuf = data;
    io.inbuf_len = static_cast<int>(length);
    if (jpeg_dec_parse_header(handle, &io, &header) != JPEG_ERR_OK) close();
  }
  ~Decoder() { close(); }
  void close() {
    if (handle) jpeg_dec_close(handle);
    handle = nullptr;
  }
};

using Memory = std::unique_ptr<uint8_t, decltype(&heap_caps_free)>;
static Memory memory(size_t bytes, size_t spare) {
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < bytes + spare) return {nullptr, heap_caps_free};
  return {static_cast<uint8_t *>(heap_caps_aligned_calloc(64, 1, (bytes + 63) & ~size_t(63), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)),
          heap_caps_free};
}

static const char *const NO_ROOM = "takes more memory than is free";
// A photo decoded for its place: upright, at about the place's size.
struct Decoded {
  Memory pixels{nullptr, heap_caps_free};
  int w = 0, h = 0;             // of the pixels
  int full_w = 0, full_h = 0;   // of the photo as it lies in the file
  bool contain = false;
  const char *why = nullptr;    // why there are none
  bool shortage = false;        // and whether that is the memory now
};
static bool stands_whole(const sd_files::Box &box, int w, int h, bool side) {
  return box.contain || (box.by_shape && !photo_fit::about(side ? h : w, side ? w : h, box.width, box.height));
}
// Espressif's decoder: baseline, scaled and turned on the way.
static bool baseline(uint8_t *file, size_t length, int turn, const sd_files::Box &box, size_t spare, Decoded &out) {
  {
    Decoder head(file, length, {}, 0);
    if (!head.handle) return false;
    out.full_w = head.header.width;
    out.full_h = head.header.height;
  }
  out.contain = stands_whole(box, out.full_w, out.full_h, turn % 180);
  const photo_fit::Plan plan = photo_fit::plan(out.full_w, out.full_h, turn, box.width, box.height, out.contain);
  Decoder decoder(file, length, plan, turn);
  int bytes = 0;
  if (!plan.w || plan.whole || !decoder.handle || jpeg_dec_get_outbuf_len(decoder.handle, &bytes) != JPEG_ERR_OK ||
      bytes < plan.w * plan.h * 2) {
    out.why = "cannot be brought to size";
    return true;
  }
  out.pixels = memory(bytes, spare);
  if (!out.pixels) { out.why = NO_ROOM; out.shortage = true; return true; }
  decoder.io.outbuf = out.pixels.get();
  if (jpeg_dec_process(decoder.handle, &decoder.io) != JPEG_ERR_OK) {
    out.pixels.reset();
    out.why = "breaks off while it decodes";
  }
  out.w = plan.w;
  out.h = plan.h;
  return true;
}
// Our own (progressive.h), at an eighth, a quarter, a half or whole: the least that fills the place (a little short is
// enlarged by place()), or what the memory holds. `open` gives it the file: whole from memory, where it takes a progressive
// one alone, or in pieces from the card.
using photo_fit::Progressive;
template<class Open> static bool own(Open open, const std::atomic<bool> &stop, int turn, const sd_files::Box &box, size_t spare, Decoded &out) {
  const Memory room = memory(sizeof(Progressive), spare);  // its tables are 10 KB: not inside the chip
  if (!room) { out.why = NO_ROOM; out.shortage = true; return true; }
  auto *photo = new (room.get()) Progressive();
  if (!open(*photo)) return false;
  out.full_w = photo->width;
  out.full_h = photo->height;
  photo->breathe = [] { vTaskDelay(1); };
  photo->stop = &stop;
  const bool side = turn % 180;
  out.contain = stands_whole(box, out.full_w, out.full_h, side);
  const double sx = static_cast<double>(box.width) / (side ? photo->height : photo->width);
  const double sy = static_cast<double>(box.height) / (side ? photo->width : photo->height);
  const double wanted = 0.95 * 8 * (out.contain ? std::min(sx, sy) : std::max(sx, sy));
  // What fills its place is cut to it: only that is kept, with a step of eight to spare for place()'s own cut.
  if (!out.contain) {
    const double s = std::max(sx, sy);
    const int across = static_cast<int>(std::ceil(box.width / s)), down = static_cast<int>(std::ceil(box.height / s));
    photo->middle(side ? down : across, side ? across : down);
  }
  int k = wanted <= 1 ? 1 : wanted <= 2 ? 2 : wanted <= 4 ? 4 : 8;
  Memory kept{nullptr, heap_caps_free};
  for (;; k /= 2) {
    out.w = photo->wide(k);
    out.h = photo->high(k);
    const size_t pixels = static_cast<size_t>(out.w) * out.h * 2;
    kept = memory(photo->bytes(k), spare + pixels);
    if (kept) out.pixels = memory(pixels, spare);
    if (out.pixels) break;
    kept.reset();
    if (k == 1) { out.why = NO_ROOM; out.shortage = true; return true; }
  }
  if (!photo->read(k, reinterpret_cast<int16_t *>(kept.get()), reinterpret_cast<uint16_t *>(out.pixels.get()), turn)) {
    out.pixels.reset();
    out.why = "breaks off before its picture";
    return true;
  }
  if (side) std::swap(out.w, out.h);
  return true;
}

// A photo on the card, read a piece at a time while it is decoded: for one that has no room in memory as a file.
struct Pieces {
  FIL file{};
  Job *job = nullptr;
  uint8_t *const stride;  // the slot's
  explicit Pieces(uint8_t *piece) : stride(piece) {}
  bool opened = false, failed = false;
  bool open(Job &of, const std::string &path) {
    job = &of;
    const FRESULT result = f_open(&file, path.c_str(), FA_READ);
    job->outcome = outcome_of(result);
    opened = result == FR_OK;
    if (!opened) return false;
    if (!stride) job->outcome = Outcome::SHORT;
    return stride != nullptr;
  }
  ~Pieces() {
    if (opened) f_close(&file);
  }
  static size_t load(void *of, size_t at, uint8_t *window, size_t room) {
    auto &p = *static_cast<Pieces *>(of);
    UINT got = 0;
    if (p.failed || p.job->dropped) return 0;
    // To the next whole sector, so every read after a jump is one command again.
    const size_t want = std::min<size_t>(room, STRIDE - at % 512);
    if ((f_tell(&p.file) != at && f_lseek(&p.file, at) != FR_OK) || f_read(&p.file, window, static_cast<UINT>(want), &got) != FR_OK) p.failed = true;
    return p.failed ? 0 : got;
  }
  Progressive::Source source() { return {load, this, stride, STRIDE, static_cast<size_t>(f_size(&file))}; }
  // Which way up it is, from the first pieces of the file: a camera's EXIF stands in front, of 64 KB at most.
  int turn() {
    const size_t head = std::min<size_t>(f_size(&file), 68u << 10);
    const Memory room = memory(head, 0);
    size_t at = 0;
    while (room && at < head) {
      const size_t got = load(this, at, stride, std::min(STRIDE, head - at));
      if (!got) break;
      std::memcpy(room.get() + at, stride, got);
      at += got;
    }
    return room ? photo_fit::turn_of(room.get(), at) : 0;
  }
};
// Whether this photo has to be read in pieces: as a file, with its pixels, it has no room in memory now.
bool SdCard::in_pieces_(Job &job, size_t wanted, size_t *length) {
  FILINFO info{};
  if (f_stat(drive_(job.path).c_str(), &info) != FR_OK || info.fsize > sd_files::PHOTO_MAX) return false;  // read_ says why
  *length = static_cast<size_t>(info.fsize);
  return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < *length + SPARE + wanted * 4;
}

void SdCard::photo_(Job &job) {
  const uint32_t began = millis();
  const auto &box = job.box;
  if (box.width <= 0 || box.height <= 0) return;
  const size_t wanted = static_cast<size_t>(box.width) * box.height * 2;
  size_t length = 0;
  Decoded photo;
  int turn = 0;
  uint32_t read = began;
  if (in_pieces_(job, wanted, &length)) {
    const auto pieces = std::make_unique<Pieces>(stride_there_() ? stride_ : nullptr);  // FatFs's file holds a sector: not on the task's stack
    Pieces &card = *pieces;
    if (!card.open(job, drive_(job.path))) return;
    turn = card.turn();
    if (!own([&card](Progressive &own) { return own.open(card.source()); }, job.dropped, turn, box, SPARE + wanted, photo)) photo.why = "is no JPEG this reads";
    if (job.dropped) return;
    // A card taken out while it is read looks to the decoder like a file that breaks off.
    if (card.failed) photo.pixels.reset(), photo.why = "could not be read to its end";
  } else {
    const Memory file(read_(job, sd_files::PHOTO_MAX, SPARE + wanted * 2, &length), heap_caps_free);
    if (!file || job.dropped) return;
    job.outcome = Outcome::FAILED;
    read = millis();
    turn = photo_fit::turn_of(file.get(), length);
    if (!own([&](Progressive &own) { return own.open(file.get(), length); }, job.dropped, turn, box, SPARE + wanted, photo) &&
        !baseline(file.get(), length, turn, box, SPARE + wanted, photo))
      photo.why = "is no JPEG this reads";
  }
  job.outcome = Outcome::FAILED;
  const uint32_t decoded = millis();
  Memory out = photo.pixels ? memory(wanted, SPARE) : Memory{nullptr, heap_caps_free};
  if (!out) {
    if (photo.shortage || !photo.why) job.outcome = Outcome::SHORT;
    ESP_LOGW(TAG, "A photo (%dx%d) %s", photo.full_w, photo.full_h, photo.why ? photo.why : NO_ROOM);
    return;
  }
  auto *pixels = reinterpret_cast<uint16_t *>(out.get());
  const uint16_t ground = photo_fit::rgb565(box.ground);
  photo_fit::place(reinterpret_cast<const uint16_t *>(photo.pixels.get()), photo.w, photo.h, pixels, box.width, box.height, photo.contain, ground);
  photo_fit::corners(pixels, box.width, box.height, box.radius, ground);
  job.data = out.release();
  job.size = wanted;
  job.outcome = Outcome::DONE;
  ESP_LOGD(TAG, "A photo: %dx%d, %u KB, turned %d, decoded to %dx%d for %dx%d: read %u ms, decoded %u ms, placed %u ms, %u KB PSRAM free",
           photo.full_w, photo.full_h, (unsigned) (length >> 10), turn, photo.w, photo.h, box.width, box.height,
           (unsigned) (read - began), (unsigned) (decoded - read), (unsigned) (millis() - decoded),
           (unsigned) (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10));
}

}  // namespace esphome::sd_card
#endif
