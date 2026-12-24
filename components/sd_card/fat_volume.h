#pragma once
// The card as storage_link's jobs use it (smart_display/storage_volume.h), made on FatFs: one file and one folder open at
// a time, each call a small piece of work on the slot's task.
//
// What it never does: format, write over a file (a new file is FA_CREATE_NEW, and FatFs renames onto no other), or keep
// anything open once the card is gone. Which folder may be written in is the caller's rule (docs/STORAGE.md).
//
// Free of ESP-IDF but for FatFs: tests/test_fat_volume.py runs it on a card in memory with ESP-IDF's own FatFs, full, taken
// out and cut off at any write.
#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <ff.h>
#include "esphome/components/smart_display/storage_volume.h"

namespace fat_card {

using storage::Did;
using storage::Info;

class FatVolume final : public storage::Volume {
 public:
  // What the slot has to say: whether the card stopped answering, and what to do when its files changed.
  std::function<bool()> gone;
  std::function<void()> on_changed;

  // A card came up: its drive ("0:"), and `size` bytes of memory its DMA reaches, the slot's own.
  void up(const std::string &drive, uint8_t *buffer, size_t size) {
    drive_ = drive, buffer_ = buffer, room_ = size, lost_ = false;
  }
  void use(const std::string &drive, uint8_t *buffer, size_t size) {  // up, unless it is
    if (lost_ || buffer != buffer_) up(drive, buffer, size);
  }
  // The card goes, before its file system does: nothing may point into that any more.
  void down() {
    shut_();
    close_folder();
    lost_ = true;
  }
  bool busy() const { return file_ || folder_; }

  Did stat(const std::string &path, Info &info) override {
    if (lost_) return Did::GONE;
    const FRESULT r = f_stat((drive_ + path).c_str(), found_());
    if (r == FR_OK) info = info_();
    return did_(r);
  }

  Did open(const std::string &path, bool write) override {
    if (lost_) return Did::GONE;
    shut_();
    file_ = std::make_unique<FIL>();
    const FRESULT r = f_open(file_.get(), (drive_ + path).c_str(), write ? FA_WRITE | FA_CREATE_NEW : FA_READ);
    if (r != FR_OK) file_.reset();
    open_ = path;
    return did_(r, Did::FULL);  // refused: no room for one more name, or for the folder to grow
  }
  Did read(uint8_t *to, size_t most, size_t &got) override {
    got = 0;
    if (lost_) return Did::GONE;
    if (!file_) return Did::FAILED;
    while (got < most) {
      const auto want = static_cast<UINT>(std::min(room_, most - got));
      UINT came = 0;
      const FRESULT r = f_read(file_.get(), buffer_, want, &came);
      if (r != FR_OK) return did_(r);
      std::memcpy(to + got, buffer_, came);
      got += came;
      if (came < want) break;
    }
    return Did::OK;
  }
  Did write(const uint8_t *from, size_t size) override {
    if (lost_) return Did::GONE;
    if (!file_) return Did::FAILED;
    for (size_t at = 0; at < size;) {
      const auto want = static_cast<UINT>(std::min(room_, size - at));
      std::memcpy(buffer_, from + at, want);
      UINT went = 0;
      const FRESULT r = f_write(file_.get(), buffer_, want, &went);
      if (r != FR_OK) return did_(r);
      if (went < want) return Did::FULL;
      at += went;
    }
    return Did::OK;
  }
  Did close() override {
    if (lost_) return Did::GONE;
    if (!file_) return Did::OK;
    return did_(shut_());
  }

  Did open_folder(const std::string &path) override {
    if (lost_) return Did::GONE;
    close_folder();
    folder_ = std::make_unique<FF_DIR>();
    const FRESULT r = f_opendir(folder_.get(), (drive_ + path).c_str());
    if (r != FR_OK) folder_.reset();
    return did_(r);
  }
  Did next(std::string &name, Info &info) override {
    if (lost_) return Did::GONE;
    if (!folder_) return Did::FAILED;
    for (;;) {
      const FRESULT r = f_readdir(folder_.get(), found_());
      if (r != FR_OK) return did_(r);
      if (!found_()->fname[0]) return Did::MISSING;
      name = found_()->fname;
      if (name == "." || name == "..") continue;
      info = info_();
      return Did::OK;
    }
  }
  void close_folder() override {
    if (folder_ && !lost_) f_closedir(folder_.get());
    folder_.reset();
  }

  Did make_folder(const std::string &path) override {
    if (lost_) return Did::GONE;
    const FRESULT r = f_mkdir((drive_ + path).c_str());
    if (r != FR_EXIST) return did_(r, Did::FULL);
    Info there;  // a file of that name is no folder
    const Did did = stat(path, there);
    return did != Did::OK ? did : there.folder ? Did::OK : Did::EXISTS;
  }
  Did rename(const std::string &from, const std::string &to) override {
    if (lost_) return Did::GONE;
    if (from == open_) shut_();
    return did_(f_rename((drive_ + from).c_str(), (drive_ + to).c_str()), Did::FULL);
  }
  Did remove(const std::string &path) override {
    if (lost_) return Did::GONE;
    if (path == open_) shut_();  // closed after it is gone, FatFs would write its name back, and its room stays lost
    return did_(f_unlink((drive_ + path).c_str()));
  }
  void changed() override {
    if (!lost_ && on_changed) on_changed();
  }

 private:
  FILINFO *found_() {
    if (!info_buffer_) info_buffer_ = std::make_unique<FILINFO>();  // a name of 255 letters: not on the task's stack
    return info_buffer_.get();
  }
  Info info_() {
    const FILINFO &f = *found_();
    Info info;
    info.folder = f.fattrib & AM_DIR;
    info.size = info.folder ? 0 : f.fsize;
    info.time = static_cast<uint32_t>(f.fdate) << 16 | f.ftime;
    return info;
  }
  // Closes the file. FatFs lets its memory go also when the card does not take what was still to be written.
  FRESULT shut_() {
    if (!file_) return FR_OK;
    const FRESULT r = f_close(file_.get());
    file_.reset();
    return r;
  }
  // `denied`: what FR_DENIED means for the call that got it.
  Did did_(FRESULT r, Did denied = Did::FAILED) {
    switch (r) {
      case FR_OK: return Did::OK;
      case FR_NO_FILE: case FR_NO_PATH: case FR_INVALID_NAME: return Did::MISSING;
      case FR_EXIST: return Did::EXISTS;
      case FR_DENIED: return denied;
      case FR_DISK_ERR: case FR_NOT_READY: case FR_INVALID_OBJECT: break;
      default: return Did::FAILED;
    }
    if (gone && gone()) lost_ = true;
    return lost_ ? Did::GONE : Did::FAILED;
  }

  std::string drive_;
  uint8_t *buffer_ = nullptr;
  size_t room_ = 0;
  bool lost_ = true;
  std::unique_ptr<FIL> file_;
  std::string open_;
  std::unique_ptr<FF_DIR> folder_;
  std::unique_ptr<FILINFO> info_buffer_;
};

}  // namespace fat_card
