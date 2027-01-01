#pragma once
// The card as storage_link's jobs use it (docs/STORAGE.md, "The seam"): one file and one folder open at a time, each call
// a small piece of work. The slot (components/sd_card) makes it on FatFs; tests/storage_link/host.cpp makes one of a folder on a PC.
//
// Who does what: storage_link has the network, the order of the steps and the rules (a file is written beside its place,
// read back and renamed; a delete looks at size and time first). The slot has the card, the one task that touches it and
// the memory inside the chip its DMA needs. So every rule of docs/STORAGE.md is proven on a PC, and what is left to prove
// on a card is that these few calls do what they say.
//
// Free of hardware, FatFs and the network.
#include <cstddef>
#include <cstdint>
#include <string>

namespace storage {

// What came of a call. GONE: no card, or it stopped answering (taken out); every call after it says so too, until a card
// comes up anew. FAILED: the card answers and refused, or the file system is damaged.
enum class Did : uint8_t { OK, GONE, MISSING, EXISTS, FULL, FAILED };

struct Info {
  uint64_t size = 0;    // in bytes, 0 for a folder
  uint32_t time = 0;    // the time of change as FAT keeps it: its date << 16 | its time
  bool folder = false;
};

// The file system's size and what is free of it, in MB of 1024 x 1024 bytes.
struct Space {
  uint32_t mb = 0, free_mb = 0;
  bool exfat = false;
};

// Only valid inside the call it was handed to (sd_files::Slot::with), on the slot's own task. Paths are the card's own:
// absolute, UTF-8, checked by sd_files::path_ok before they come here. What is open stays open from one call to the next,
// until it is closed or the card goes.
class Volume {
 public:
  virtual ~Volume() = default;

  virtual Did stat(const std::string &path, Info &info) = 0;

  // ---- one file ----
  // `write`: a new file, EXISTS when there is one of that name. Opening closes the one that was open.
  virtual Did open(const std::string &path, bool write) = 0;
  // Up to `most` bytes; `got` is less only at the end of the file. The buffer may lie in PSRAM.
  virtual Did read(uint8_t *to, size_t most, size_t &got) = 0;
  virtual Did write(const uint8_t *from, size_t size) = 0;  // all of it, or FULL
  virtual Did close() = 0;                                  // what was written is on the card when it says OK (f_sync)

  // ---- one folder ----
  virtual Did open_folder(const std::string &path) = 0;
  // The next name in it, hidden ones too, never "." and ".."; MISSING at the end. A file that was just named may be
  // removed before the next call (FatFs allows it), a folder may not.
  virtual Did next(std::string &name, Info &info) = 0;
  virtual void close_folder() = 0;

  // ---- names ----
  virtual Did make_folder(const std::string &path) = 0;  // OK also when it is there; its parent has to be
  virtual Did rename(const std::string &from, const std::string &to) = 0;  // EXISTS: never over another file
  virtual Did remove(const std::string &path) = 0;       // a file, or an empty folder

  // The files on the card changed: the slot counts it (Slot::changes) and knows the free room anew (Slot::space) before
  // this call returns.
  virtual void changed() = 0;
};

}  // namespace storage
