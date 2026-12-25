#pragma once
// The letters and icons of the glass, read from the flash one by one (docs/FONTS_IN_FLASH.md).
//
// A board with an RGB panel or an ESP32-P4 runs its firmware from PSRAM (execute_from_psram), and ESP-IDF copies every
// byte of fixed data there at boot: the pictures of all fonts, about 1 MB, for as long as the screen is on, used or
// not. font_flash.py therefore puts them in a part of the firmware that the bootloader checks and never loads, and this
// reads a glyph from there the moment LVGL draws it, and keeps the last ones in one block of PSRAM.
//
// What is here is free of LVGL, ESPHome and ESP-IDF, so tests/test_glyph_flash.cpp checks it on a PC: where a glyph
// stands in the firmware's image (Segments), what is kept (Ring), and how its bits become a mask (unpack).
// glyph_flash.cpp has the flash and the fonts.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace glyph_flash {

// Addresses the linker gives this data (font_flash.py): below everything a chip can load, which is what makes
// ESP-IDF's bootloader leave it where it is (esp_image_format.c, should_load), and never 0, which esptool drops.
static constexpr uint32_t FIRST = 0x1000, LAST = 0x01000000;
inline bool in_flash(uintptr_t at) { return at >= FIRST && at < LAST; }

// The parts of the image that hold it. esptool may cut a part in two to fill the gap in front of code that has to stand
// on a page, so an address says nothing by itself.
struct Segments {
  static constexpr int MOST = 6;
  struct Part {
    uint32_t address, bytes, offset;  // offset: in the image, so in its partition
  } parts[MOST]{};
  int count = 0;

  bool add(uint32_t address, uint32_t bytes, uint32_t offset) {
    if (!in_flash(address) || !bytes) return true;
    if (count == MOST) return false;
    parts[count++] = {address, bytes, offset};
    return true;
  }
  // The place of `address` in the image and how many bytes follow it there in one piece; false for one it lacks.
  bool find(uint32_t address, uint32_t &offset, uint32_t &follow) const {
    for (int i = 0; i < count; i++)
      if (address >= parts[i].address && address - parts[i].address < parts[i].bytes) {
        offset = parts[i].offset + (address - parts[i].address);
        follow = parts[i].bytes - (address - parts[i].address);
        return true;
      }
    return false;
  }
  // Where the last of it ends: a piece read past a glyph's own bytes stops there.
  uint32_t end() const {
    uint32_t last = 0;
    for (int i = 0; i < count; i++) last = std::max(last, parts[i].address + parts[i].bytes);
    return last;
  }
  uint32_t bytes() const {
    uint32_t sum = 0;
    for (int i = 0; i < count; i++) sum += parts[i].bytes;
    return sum;
  }
};

// What is read for a glyph, and kept. A letter takes about 100 bytes, and asking the flash for them takes longer than
// the reading does; the letters of a font stand beside each other, so a small glyph brings the 2 KB it stands in and a
// whole alphabet comes in a few times. An icon comes alone: its neighbours are icons nobody asked for.
struct Piece {
  static constexpr uint32_t BLOCK = 2048, SMALL = 256;
  uint32_t key, from, bytes, skip;  // skip: where the glyph starts in it. key: what Ring knows it by
};

inline Piece piece_of(uint32_t address, uint32_t bytes, uint32_t end) {
  const uint32_t block = address & ~(Piece::BLOCK - 1);
  if (bytes > Piece::SMALL || address + bytes > block + Piece::BLOCK) return {address, address, bytes, 0};
  // A bit no address has (LAST), so a block is never taken for the glyph that starts where it does.
  return {block | 0x80000000u, block, std::min(Piece::BLOCK, end - block), address - block};
}

// How many bytes a glyph takes, as ESPHome packs it: pixel after pixel, a row starting where the one before it ended.
inline uint32_t packed(uint32_t w, uint32_t h, int bpp) { return (w * h * bpp + 7) / 8; }

// How much memory the glyphs on the glass get: an eighth of all there are, for the letters of a sharp or large glass
// are as many times larger as its fonts are together, and 128 KB at the least. Ten pages of a 4-inch board, whose fonts
// are 1 MB, took 70 KB of it. And four of the largest digits, or a clock would read each of them again at every step.
// A board with 32 MB of PSRAM has it to spare and keeps 1 MB: every icon of a full layout stays.
inline uint32_t keep_bytes(uint32_t all, uint32_t largest, uint32_t psram) {
  const uint32_t roomy = psram >= 20 * 1024 * 1024 ? std::min(uint32_t{1024 * 1024}, all) : 0;
  return std::max({uint32_t{128 * 1024}, all / 8, 4 * largest, roomy});
}

// What is kept, in one block of memory given once: the newest glyph goes behind the one before it, and at the end of
// the block over the oldest. One block and no allocation after it, so the memory of a picture never falls to pieces.
// What is looked up often and was written over is read again: 0.1 ms for a letter.
class Ring {
 public:
  static constexpr int SLOTS = 2048;  // a power of two; at most half in use
  struct Slot {
    uint32_t address, at, bytes;  // address 0: free
  };

  void start(uint8_t *block, uint32_t size, Slot *slots) {
    block_ = block, size_ = size, slots_ = slots;
    clear();
  }
  bool ready() const { return block_ != nullptr; }
  uint32_t size() const { return size_; }
  int kept() const { return count_; }
  void clear() {
    std::memset(slots_, 0, sizeof(Slot) * SLOTS);
    head_ = 0, count_ = 0, oldest_ = 0, newest_ = 0;
  }

  const uint8_t *find(uint32_t address) const {
    for (uint32_t i = place(address); slots_[i].address; i = (i + 1) & (SLOTS - 1))
      if (slots_[i].address == address) return block_ + slots_[i].at;
    return nullptr;
  }

  // Room for a glyph find() did not have, or null for one larger than the block. Its bytes are the caller's to write;
  // drop_newest() takes it back when they did not come.
  uint8_t *take(uint32_t address, uint32_t bytes) {
    if (!bytes || bytes > size_) return nullptr;
    if (head_ + bytes > size_) {
      // What stood behind the head up to the end is older than all in front of it.
      while (count_ && order(oldest_).at >= head_) forget_oldest();
      head_ = 0;
    }
    while (count_ && order(oldest_).at >= head_ && order(oldest_).at < head_ + bytes) forget_oldest();
    if (count_ == MOST) forget_oldest();
    const Slot made{address, head_, bytes};
    put(made);
    order(newest_) = made;
    newest_ = (newest_ + 1) % MOST;
    count_++;
    head_ += bytes;
    return block_ + made.at;
  }
  void drop_newest() {
    if (!count_) return;
    newest_ = (newest_ + MOST - 1) % MOST;
    count_--;
    head_ = order(newest_).at;
    remove(order(newest_).address);
  }

 private:
  static constexpr int MOST = SLOTS / 2;
  Slot &order(int i) { return slots_[SLOTS + i]; }
  static uint32_t place(uint32_t address) { return (address * 2654435761u) >> 21; }
  void put(const Slot &slot) {
    uint32_t i = place(slot.address);
    while (slots_[i].address) i = (i + 1) & (SLOTS - 1);
    slots_[i] = slot;
  }
  void remove(uint32_t address) {
    uint32_t i = place(address);
    while (slots_[i].address != address) {
      if (!slots_[i].address) return;
      i = (i + 1) & (SLOTS - 1);
    }
    slots_[i].address = 0;
    // What stood behind it because its own place was taken moves up, or find() would stop at the hole.
    for (uint32_t j = (i + 1) & (SLOTS - 1); slots_[j].address; j = (j + 1) & (SLOTS - 1)) {
      const Slot moved = slots_[j];
      slots_[j].address = 0;
      put(moved);
    }
  }
  void forget_oldest() {
    remove(order(oldest_).address);
    oldest_ = (oldest_ + 1) % MOST;
    count_--;
  }

  uint8_t *block_ = nullptr;
  uint32_t size_ = 0, head_ = 0;
  Slot *slots_ = nullptr;  // SLOTS for find(), and behind them MOST in the order they came
  int count_ = 0, oldest_ = 0, newest_ = 0;

 public:
  static constexpr int RECORDS = SLOTS + MOST;  // what start() needs of Slot
  Ring() = default;
  Ring(const Ring &) = delete;
  Ring &operator=(const Ring &) = delete;
};

// A glyph's bits as one byte of cover a pixel, the way ESPHome's font does it (font.cpp get_glyph_bitmap).
inline void unpack(const uint8_t *in, uint32_t w, uint32_t h, int bpp, uint8_t *out, uint32_t stride) {
  if (bpp == 8) {
    for (uint32_t y = 0; y < h; y++, in += w, out += stride) std::memcpy(out, in, w);
    return;
  }
  const uint32_t most = (1u << bpp) - 1, step = 255 / most;
  uint32_t bit = 0;
  for (uint32_t y = 0; y < h; y++, out += stride)
    for (uint32_t x = 0; x < w; x++, bit += bpp)
      out[x] = static_cast<uint8_t>(((in[bit >> 3] >> (8 - bpp - (bit & 7))) & most) * step);
}

}  // namespace glyph_flash
