#pragma once
// A progressive JPEG, smaller than it is (docs/SD_CARD.md, "A photo on a place"). Half the photos of the web are
// progressive, and Espressif's decoder reads baseline alone. Such a file holds the photo in rounds, the coarse parts of
// every block first, so a screen, which shows a photo of 24 megapixels on half a megapixel, needs only the first of them.
//
// A block of 8 x 8 pixels comes out as K x K: 1, 2, 4 or 8, the lowest K x K of its 64 frequencies. Only those are kept,
// two bytes each, so 36 megapixels take 1.7 MB at K = 1 and 6.8 MB at K = 2, where the whole photo would take over 100. Rounds
// that hold none of them are stepped over. So are the rounds that only add a frequency's last bit or two (an AC
// refinement): without them a pixel is off by a level or two of 255, and with them every block would have to remember
// which of its 64 frequencies came already.
//
// A baseline photo it draws as well, while it reads: a row of blocks at a time, so nothing of it is kept but that row and
// the picture. Espressif's decoder is quicker, but wants the whole file in memory, and a phone's photo of 5 MB has no room on
// an ESP32-S3. This one reads the file from its start to its end through a window of a few KB (`Source`).
//
// What it reads: 8 bits a sample, one part (grey) or three (YCbCr) in any usual sampling, restart markers. What it
// refuses: 12 bits, CMYK, arithmetic coding. A file that breaks off gives the photo as far as it came.
//
// Pure, free of ESP-IDF: tests/test_progressive.py compares it with Pillow's decoder.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace photo_fit {

class Progressive {
 public:
  int width = 0, height = 0;
  void (*breathe)() = nullptr;  // called every few rows of blocks: the decoder's task lets others run
  const std::atomic<bool> *stop = nullptr;  // once true nobody waits for the photo any more: read() ends at the next row

  // Where the file comes from a piece at a time: `load` puts up to `room` bytes from `at` on in `window`, and says how many.
  struct Source {
    size_t (*load)(void *of, size_t at, uint8_t *window, size_t room);
    void *of;
    uint8_t *window;
    size_t room, size;
  };

  // Reads the head. False for anything but a JPEG this can draw; a baseline one only when asked for.
  bool open(const uint8_t *data, size_t size) {
    this->window_ = data;
    this->from_ = 0;
    this->held_ = this->size_ = size;
    return this->head_(false);
  }
  bool open(const Source &source) {
    this->source_ = source;
    this->window_ = source.window;
    this->from_ = this->held_ = 0;
    this->size_ = source.size;
    return this->head_(true);
  }
  // Keeps only the middle of the photo, `w` x `h` of its own pixels or a little more (whole MCUs): what fills a place cuts
  // the rest off, and a photo of 4500 x 8000 in a square keeps a little over half. After open(), before the sizes below.
  void middle(int w, int h) {
    const auto cut = [](int full, int wanted, int mcu, int count, int &from, int &to) {
      const int out = std::max(0, full - std::max(1, wanted)) / 2;
      from = std::min(out / mcu, count - 1);
      to = std::max(from + 1, count - (out + mcu * count - full) / mcu);
      to = std::min(to, count);
    };
    cut(this->width, w, 8 * this->hmax_, this->mcu_wide_, this->x0_, this->x1_);
    cut(this->height, h, 8 * this->vmax_, this->mcu_high_, this->y0_, this->y1_);
    this->parts_();
  }
  // The photo at K of 8: its sides as it is drawn, and the bytes its frequencies take.
  int wide(int k) const { return std::min(side(this->width, k), this->x1_ * this->hmax_ * k) - this->x0_ * this->hmax_ * k; }
  int high(int k) const { return std::min(side(this->height, k), this->y1_ * this->vmax_ * k) - this->y0_ * this->vmax_ * k; }
  static int side(int full, int k) { return std::max(1, (full * k + 7) / 8); }
  size_t bytes(int k) const {
    size_t blocks = 0;
    for (int i = 0; i < this->count_; ++i) blocks += static_cast<size_t>(this->part_[i].wide) * this->kept_high_(this->part_[i]);
    return blocks * k * k * sizeof(int16_t);
  }
  // Reads the photo through `room` (bytes(k), zeroed by the caller) and draws it in RGB565, turned clockwise by `turn`:
  // wide(k) x high(k), or those the other way round. False when there was nothing to draw.
  bool read(int k, int16_t *room, uint16_t *out, int turn) {
    this->k_ = k;
    this->out_ = out;
    this->turn_ = turn;
    this->waves_();
    for (int i = 0; i < this->count_; ++i) {
      this->part_[i].kept = room;
      room += static_cast<size_t>(this->part_[i].wide) * this->kept_high_(this->part_[i]) * k * k;
    }
    for (int z = 0; z < 64; ++z) {
      const int x = ZIGZAG[z] % 8, y = ZIGZAG[z] / 8;
      this->keep_[z] = x < k && y < k ? static_cast<int8_t>(y * k + x) : -1;
      if (this->keep_[z] >= 0) this->last_ = z;
    }
    size_t at = 2;
    uint8_t marker;
    size_t body, length;
    bool drawn = false;
    while (!this->stopped_() && this->segment_(at, marker, body, length)) {
      if (marker != 0xDB && marker != 0xC4 && marker != 0xDD && marker != 0xDA) continue;
      const uint8_t *p = this->span_(body, length);
      if (!p) continue;
      if (marker == 0xDB) this->quants_(p, length);
      else if (marker == 0xC4) this->tables_(p, length);
      else if (marker == 0xDD && length >= 2) this->restart_ = p[0] << 8 | p[1];
      else if (marker == 0xDA) {
        if (this->rows_) return this->scan_(p, length, body + length);  // the one scan there is, drawn as it came
        drawn = this->scan_(p, length, body + length) || drawn;
        // On from where the round's bits ended: a window only goes forward.
        at = this->next_marker_(std::max(body + length, this->at_ > 8 ? this->at_ - 8 : 0));
      }
    }
    if (this->stopped_()) return false;
    if (drawn) this->draw_(this->y0_, this->y1_);
    return drawn && !this->stopped_();
  }

 private:
  struct Part {
    uint8_t id = 0, h = 1, v = 1, quant = 0;
    int wide = 0, high = 0;            // in blocks, up to whole MCUs: those that are kept
    int own_wide = 0, own_high = 0;    // in blocks that hold the photo: what a round of this part alone has
    int16_t *kept = nullptr;
  };
  void parts_() {
    for (int i = 0; i < this->count_; ++i) {
      Part &c = this->part_[i];
      c.wide = (this->x1_ - this->x0_) * c.h;
      c.high = (this->y1_ - this->y0_) * c.v;
    }
  }
  // Where the block at `bx`, `by` of the photo is kept: one outside its middle goes where nobody looks.
  int16_t *place_(const Part &c, int bx, int by) {
    bx -= this->x0_ * c.h, by -= this->y0_ * c.v;
    if (bx < 0 || by < 0 || bx >= c.wide || by >= c.high) return this->nowhere_;
    if (this->rows_) by %= c.v;
    return c.kept + (static_cast<size_t>(by) * c.wide + bx) * this->k_ * this->k_;
  }
  // The rows of blocks of a part that are kept: all, or of a baseline photo those of one row of MCUs.
  int kept_high_(const Part &c) const { return this->rows_ ? c.v : c.high; }
  void waves_() {  // the k-point cosine transform back, on the lowest k frequencies of eight
    const int k = this->k_;
    for (int x = 0; x < k; ++x)
      for (int f = 0; f < k; ++f)
        this->wave_[x][f] = (f ? std::sqrt(2.0f / k) : std::sqrt(1.0f / k)) * std::cos((2 * x + 1) * f * 3.14159265f / (2 * k)) *
                            std::sqrt(k / 8.0f);
  }
  // The rows of MCUs from `first` to `end` that are kept. Counted from the first one kept, as the blocks are.
  void draw_(int first, int end) const {
    first -= this->y0_, end -= this->y0_;
    const int k = this->k_, w = this->wide(k), h = this->high(k), turn = this->turn_;
    uint16_t *out = this->out_;
    const int hmax = this->hmax_, vmax = this->vmax_;
    // A block at a time of each part, the last one kept: pixels come in rows within a block of the finest part.
    const int step_x = k, step_y = k;
    uint8_t pixels[3][64];
    long have[3] = {-1, -1, -1};
    for (int by = first * vmax; by < end * vmax && by * step_y < h; ++by) {
      if (this->stopped_()) return;
      if (this->breathe && !this->rows_ && by % 32 == 31) this->breathe();
      for (int bx = 0; bx * step_x < w; ++bx)
        for (int y = by * step_y; y < std::min(h, (by + 1) * step_y); ++y)
          for (int x = bx * step_x; x < std::min(w, (bx + 1) * step_x); ++x) {
            int value[3] = {0, 128, 128};
            for (int i = 0; i < this->count_; ++i) {
              const Part &c = this->part_[i];
              const int cx = x * c.h / hmax, cy = y * c.v / vmax;
              const int column = std::min(cx / k, c.wide - 1), row = std::min(cy / k, c.high - 1) - (this->rows_ ? first * c.v : 0);
              const long block = static_cast<long>(row) * c.wide + column;
              if (block != have[i]) {
                this->block_(c, block, pixels[i]);
                have[i] = block;
              }
              value[i] = pixels[i][cy % k * k + cx % k];
            }
            const int cb = value[1] - 128, cr = value[2] - 128;
            const int r = clamp_(value[0] + (91881 * cr + 32768 >> 16));
            const int g = clamp_(value[0] - (22554 * cb + 46802 * cr + 32768 >> 16));
            const int b = clamp_(value[0] + (116130 * cb + 32768 >> 16));
            const uint16_t colour = static_cast<uint16_t>((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
            switch (turn) {
              case 90: out[static_cast<size_t>(x) * h + (h - 1 - y)] = colour; break;
              case 180: out[static_cast<size_t>(h - 1 - y) * w + (w - 1 - x)] = colour; break;
              case 270: out[static_cast<size_t>(w - 1 - x) * h + y] = colour; break;
              default: out[static_cast<size_t>(y) * w + x] = colour; break;
            }
          }
    }
  }

  static constexpr uint8_t ZIGZAG[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                         41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                         30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
  bool head_(bool baseline) {
    size_t at = 2;
    uint8_t marker;
    size_t body, length;
    while (this->segment_(at, marker, body, length)) {
      if (marker == 0xC2 || (baseline && (marker == 0xC0 || marker == 0xC1))) {
        this->rows_ = marker != 0xC2;
        return this->frame_(body, length);
      }
      if (marker == 0xDA || (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC)) return false;
    }
    return false;
  }
  // A Huffman table: a code of at most FAST bits in one look, a longer one by its length.
  static constexpr int FAST = 9;
  struct Table {
    bool ok = false;
    uint16_t look[1 << FAST];          // length << 8 | symbol, 0 for a longer code
    int32_t top[18];                   // past the last code of each length, in 16 bits
    int32_t shift[17];                 // symbol index less code
    uint8_t symbol[256];
  };

  // The byte at `at`, 0 past the end.
  uint8_t byte_(size_t at) {
    if (at - this->from_ < this->held_) return this->window_[at - this->from_];  // one compare: under from_ it wraps round
    return this->move_(at) ? this->window_[0] : 0;
  }
  bool move_(size_t at) {
    if (!this->source_.load || at >= this->size_) return false;
    this->from_ = at;
    this->held_ = this->source_.load(this->source_.of, at, this->source_.window, std::min(this->source_.room, this->size_ - at));
    return this->held_ != 0;
  }
  // `length` bytes from `at` on in one piece, or null: more than the window holds is no table of a photo.
  const uint8_t *span_(size_t at, size_t length) {
    if (at - this->from_ >= this->held_ || length > this->held_ - (at - this->from_)) {
      if (!this->move_(at) || length > this->held_) return nullptr;
    }
    return this->window_ + (at - this->from_);
  }
  bool stopped_() const { return this->stop && *this->stop; }
  static int clamp_(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
  // The segment at `at`: its marker, where its body starts and how long it is; `at` moves past it.
  bool segment_(size_t &at, uint8_t &marker, size_t &body, size_t &length) {
    while (at + 1 < this->size_ && this->byte_(at) == 0xFF && this->byte_(at + 1) == 0xFF) ++at;
    if (at + 4 > this->size_) return false;
    const uint8_t *p = this->span_(at, 4);
    if (!p || p[0] != 0xFF) return false;
    marker = p[1];
    if (marker == 0xD9) return false;
    const size_t whole = static_cast<size_t>(p[2]) << 8 | p[3];
    if (whole < 2 || at + 2 + whole > this->size_) return false;
    body = at + 4;
    length = whole - 2;
    at += 2 + whole;
    return true;
  }
  size_t next_marker_(size_t at) {
    for (bool mark = false; at < this->size_; ++at) {
      const uint8_t byte = this->byte_(at);
      if (mark && byte != 0 && byte != 0xFF && !(byte >= 0xD0 && byte <= 0xD7)) return at - 1;
      mark = byte == 0xFF;
    }
    return this->size_;
  }
  bool frame_(size_t body, size_t length) {
    const uint8_t *p = this->span_(body, length);
    if (!p || length < 6 || p[0] != 8) return false;
    this->height = p[1] << 8 | p[2];
    this->width = p[3] << 8 | p[4];
    this->count_ = p[5];
    if (!this->width || !this->height || (this->count_ != 1 && this->count_ != 3) || length < 6u + 3u * this->count_) return false;
    int hmax = 1, vmax = 1;
    for (int i = 0; i < this->count_; ++i) {
      Part &c = this->part_[i];
      c.id = p[6 + 3 * i];
      c.h = p[7 + 3 * i] >> 4;
      c.v = p[7 + 3 * i] & 15;
      c.quant = p[8 + 3 * i] & 3;
      if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) return false;
      if (this->count_ == 1) c.h = c.v = 1;  // a part alone comes block by block, whatever it says of its sampling
      hmax = std::max<int>(hmax, c.h);
      vmax = std::max<int>(vmax, c.v);
    }
    this->mcu_wide_ = (this->width + 8 * hmax - 1) / (8 * hmax);
    this->mcu_high_ = (this->height + 8 * vmax - 1) / (8 * vmax);
    this->hmax_ = hmax, this->vmax_ = vmax;
    this->x0_ = this->y0_ = 0, this->x1_ = this->mcu_wide_, this->y1_ = this->mcu_high_;
    this->parts_();
    for (int i = 0; i < this->count_; ++i) {
      Part &c = this->part_[i];
      c.own_wide = ((this->width * c.h + hmax - 1) / hmax + 7) / 8;
      c.own_high = ((this->height * c.v + vmax - 1) / vmax + 7) / 8;
    }
    return true;
  }
  void quants_(const uint8_t *p, size_t length) {
    while (length >= 65) {
      const bool wide = p[0] >> 4;
      const size_t need = wide ? 129 : 65;
      if (length < need) return;
      for (int z = 0; z < 64; ++z) this->quant_[p[0] & 3][z] = wide ? p[1 + 2 * z] << 8 | p[2 + 2 * z] : p[1 + z];
      p += need;
      length -= need;
    }
  }
  void tables_(const uint8_t *p, size_t length) {
    while (length >= 17) {
      Table &t = this->table_[p[0] >> 4 & 1][p[0] & 3];
      size_t count = 0;
      for (int i = 1; i <= 16; ++i) count += p[i];
      if (count > 256 || length < 17 + count) return;
      std::memcpy(t.symbol, p + 17, count);
      std::memset(t.look, 0, sizeof t.look);
      int32_t code = 0;
      int index = 0;
      for (int bits = 1; bits <= 16; ++bits) {
        t.shift[bits] = index - code;
        for (int i = 0; i < p[bits]; ++i, ++code, ++index) {
          if (bits > FAST || code >= 1 << bits) continue;
          const int from = code << (FAST - bits);
          for (int j = 0; j < 1 << (FAST - bits); ++j) t.look[from + j] = static_cast<uint16_t>(bits << 8 | t.symbol[index]);
        }
        t.top[bits] = code << (16 - bits);
        code <<= 1;
      }
      t.top[17] = INT32_MAX;
      t.ok = true;
      p += 17 + count;
      length -= 17 + count;
    }
  }

  // The bits of a round. Past a marker or the end come zeros, so a file that breaks off ends and never runs on.
  void fill_() {
    while (this->have_ <= 24) {
      uint32_t byte = 0;
      if (this->at_ < this->size_ && !this->ended_) {
        byte = this->byte_(this->at_);
        if (byte == 0xFF) {
          const uint8_t next = this->at_ + 1 < this->size_ ? this->byte_(this->at_ + 1) : 0xD9;
          if (next) { this->ended_ = true; byte = 0; }
          else this->at_ += 2;
        } else {
          ++this->at_;
        }
      } else {
        this->ended_ = true;
      }
      if (this->ended_) ++this->dry_;
      this->bits_ |= byte << (24 - this->have_);
      this->have_ += 8;
    }
  }
  int take_(int count) {
    if (!count) return 0;
    if (this->have_ < count) this->fill_();
    const int value = static_cast<int>(this->bits_ >> (32 - count));
    this->bits_ <<= count;
    this->have_ -= count;
    return value;
  }
  int symbol_(const Table &t) {
    if (this->have_ < 16) this->fill_();
    const uint16_t look = t.look[this->bits_ >> (32 - FAST)];
    if (look) {
      this->bits_ <<= look >> 8;
      this->have_ -= look >> 8;
      return look & 255;
    }
    const int32_t next = static_cast<int32_t>(this->bits_ >> 16);
    int bits = FAST + 1;
    while (bits <= 16 && next >= t.top[bits]) ++bits;
    if (bits > 16) { this->ended_ = true; this->dry_ = DRY_MAX; return 0; }  // no code: the round is broken
    const int index = (next >> (16 - bits)) + t.shift[bits];
    this->bits_ <<= bits;
    this->have_ -= bits;
    return t.symbol[index & 255];
  }
  static int signed_(int value, int bits) { return bits && value < 1 << (bits - 1) ? value - (1 << bits) + 1 : value; }
  void restart_round_() {
    this->bits_ = 0;
    this->have_ = 0;
    this->run_ = 0;
    this->dry_ = 0;
    for (auto &c : this->dc_) c = 0;
    // To past the restart marker, when there is one.
    bool mark = false;
    for (size_t at = this->at_; at < this->size_; ++at) {
      const uint8_t byte = this->byte_(at);
      if (mark && byte && byte != 0xFF) {
        const bool on = byte >= 0xD0 && byte <= 0xD7;
        this->at_ = on ? at + 1 : at - 1;
        this->ended_ = !on;
        return;
      }
      mark = byte == 0xFF;
    }
    this->ended_ = true;
  }

  // One round. False when it holds nothing this keeps.
  bool scan_(const uint8_t *p, size_t length, size_t from) {
    const int count = length ? p[0] : 0;
    if (count < 1 || count > 3 || length < 4u + 2u * count) return false;
    int which[3], dc[3], ac[3];
    for (int i = 0; i < count; ++i) {
      which[i] = -1;
      for (int j = 0; j < this->count_; ++j) if (this->part_[j].id == p[1 + 2 * i]) which[i] = j;
      dc[i] = p[2 + 2 * i] >> 4 & 3;
      ac[i] = p[2 + 2 * i] & 3;
      if (which[i] < 0) return false;
    }
    const int first = p[1 + 2 * count], last = std::min<int>(63, p[2 + 2 * count]), high = p[3 + 2 * count] >> 4, low = p[3 + 2 * count] & 15;
    if (this->rows_) {
      if (count != this->count_) return false;  // its parts one after the other: no camera writes that
      for (int i = 0; i < count; ++i) if (!this->table_[0][dc[i]].ok || !this->table_[1][ac[i]].ok) return false;
    } else if (first > this->last_ || (first > 0 && (high || count != 1 || !this->table_[1][ac[0]].ok)) || last < first) return false;
    if (!this->rows_ && first == 0 && !high) for (int i = 0; i < count; ++i) if (!this->table_[0][dc[i]].ok) return false;
    this->at_ = from;
    this->bits_ = 0;
    this->have_ = 0;
    this->ended_ = false;
    this->dry_ = 0;
    this->run_ = 0;
    for (auto &c : this->dc_) c = 0;
    const Part &only = this->part_[which[0]];
    // A part alone comes in its own blocks, not in MCUs; grey is one part, and of baseline its rows are drawn as MCUs of one.
    const int wide = count == 1 ? only.own_wide : this->mcu_wide_, tall = count == 1 ? only.own_high : this->mcu_high_;
    const int kk = this->k_ * this->k_;
    int until = this->restart_;
    for (int my = 0; my < tall; ++my) {
      if (this->stopped_()) return false;
      if (this->breathe && my % 32 == 31) this->breathe();
      if (this->rows_)
        for (int i = 0; i < this->count_; ++i)
          std::memset(this->part_[i].kept, 0, static_cast<size_t>(this->part_[i].wide) * this->part_[i].v * kk * sizeof(int16_t));
      for (int mx = 0; mx < wide; ++mx) {
        if (this->restart_ && until-- == 0) {
          this->restart_round_();
          until = this->restart_ - 1;
        }
        // Nothing but zeros for a while: the file ends here, what came is drawn.
        if (this->dry_ >= DRY_MAX) { if (!this->restart_ && !this->rows_) return true; continue; }
        if (first > 0) {
          this->frequencies_(this->table_[1][ac[0]], this->place_(only, mx, my), first, last, low);
          continue;
        }
        for (int i = 0; i < count; ++i) {
          const Part &c = this->part_[which[i]];
          const int across = count == 1 ? 1 : c.h, down = count == 1 ? 1 : c.v;
          for (int v = 0; v < down; ++v)
            for (int h = 0; h < across; ++h) {
              int16_t &mean = *this->place_(c, mx * across + h, my * down + v);
              if (high) {
                if (this->take_(1)) mean = static_cast<int16_t>(mean | 1 << low);
                continue;
              }
              const int bits = this->symbol_(this->table_[0][dc[i]]) & 15;
              this->dc_[which[i]] += signed_(this->take_(bits), bits);
              mean = static_cast<int16_t>(this->dc_[which[i]] * (1 << low));
              if (this->rows_) this->all_frequencies_(this->table_[1][ac[i]], &mean);
            }
        }
      }
      if (this->rows_ && my >= this->y0_ && my < this->y1_) this->draw_(my, my + 1);
      if (this->rows_ && my + 1 >= this->y1_) return true;  // the rest of the file lies under the place
    }
    return true;
  }
  // The 63 other frequencies of a baseline block.
  void all_frequencies_(const Table &t, int16_t *kept) {
    for (int z = 1; z <= 63;) {
      const int symbol = this->symbol_(t), zeros = symbol >> 4, bits = symbol & 15;
      if (!bits) {
        if (zeros != 15) return;
        z += 16;
        continue;
      }
      z += zeros;
      const int value = this->take_(bits);
      if (z <= this->last_ && this->keep_[z] >= 0) kept[this->keep_[z]] = static_cast<int16_t>(signed_(value, bits));
      ++z;
    }
  }
  void frequencies_(const Table &t, int16_t *kept, int first, int last, int low) {
    if (this->run_) { --this->run_; return; }
    for (int z = first; z <= last;) {
      const int symbol = this->symbol_(t), zeros = symbol >> 4, bits = symbol & 15;
      if (!bits) {
        if (zeros == 15) { z += 16; continue; }
        this->run_ = (1 << zeros) + this->take_(zeros) - 1;
        return;
      }
      z += zeros;
      const int value = signed_(this->take_(bits), bits);
      if (z <= 63 && this->keep_[z] >= 0) kept[this->keep_[z]] = static_cast<int16_t>(value * (1 << low));
      ++z;
    }
  }
  void block_(const Part &c, long block, uint8_t *out) const {
    const auto &wave = this->wave_;
    const int k = this->k_;
    const int16_t *kept = c.kept + static_cast<size_t>(block) * k * k;
    const auto &quant = this->quant_[c.quant];
    float across[8][8], in[64];
    for (int z = 0; z <= this->last_; ++z)
      if (this->keep_[z] >= 0) in[this->keep_[z]] = static_cast<float>(kept[this->keep_[z]] * static_cast<int>(quant[z]));
    if (k == 1) { out[0] = static_cast<uint8_t>(clamp_(static_cast<int>(std::lround(in[0] / 8)) + 128)); return; }
    for (int f = 0; f < k; ++f)
      for (int x = 0; x < k; ++x) {
        float sum = 0;
        for (int g = 0; g < k; ++g) sum += wave[x][g] * in[f * k + g];
        across[f][x] = sum;
      }
    for (int y = 0; y < k; ++y)
      for (int x = 0; x < k; ++x) {
        float sum = 0;
        for (int f = 0; f < k; ++f) sum += wave[y][f] * across[f][x];
        out[y * k + x] = static_cast<uint8_t>(clamp_(static_cast<int>(sum + 128.5f)));
      }
  }

  static constexpr int DRY_MAX = 64;  // bytes of nothing after a round's end, before it is taken as broken off
  Source source_{};
  const uint8_t *window_ = nullptr;   // what of the file is in reach: held_ bytes from from_ on
  size_t from_ = 0, held_ = 0, size_ = 0;
  bool rows_ = false;                 // baseline: a row of MCUs is kept, and drawn as it is whole
  uint16_t *out_ = nullptr;
  int turn_ = 0;
  float wave_[8][8] = {};
  int hmax_ = 1, vmax_ = 1, x0_ = 0, y0_ = 0, x1_ = 0, y1_ = 0;  // the MCUs that are kept
  int16_t nowhere_[64] = {};
  int count_ = 0, mcu_wide_ = 0, mcu_high_ = 0, k_ = 1, last_ = 0, restart_ = 0;
  std::array<Part, 3> part_{};
  uint16_t quant_[4][64] = {};
  Table table_[2][4];
  int8_t keep_[64] = {};
  size_t at_ = 0;
  uint32_t bits_ = 0;
  int have_ = 0, run_ = 0, dry_ = 0;
  bool ended_ = false;
  int dc_[3] = {};
};

}  // namespace photo_fit
