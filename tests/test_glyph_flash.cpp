// The glyphs a screen reads from its flash (components/smart_display/glyph_flash.h): where they stand in the image, what
// is kept of them, and how their bits become a mask.
// Built as tools/check.sh builds every C++ test: clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_glyph_flash.cpp
#include "components/smart_display/glyph_flash.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <random>
#include <vector>
using namespace glyph_flash;

// ESPHome's own way for 1, 2 and 4 bits (font.cpp), to hold unpack against.
static std::vector<uint8_t> esphome_way(const uint8_t *in, int w, int h, int bpp, int stride) {
  std::vector<uint8_t> out(stride * h, 7);
  uint8_t mask = 0, byte = 0;
  int i = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++, i++) {
      uint8_t v;
      if (bpp == 1) {
        if (!mask) mask = 0x80, byte = *in++;
        v = byte & mask ? 255 : 0;
        mask >>= 1;
      } else if (bpp == 2) {
        v = ((*in >> (6 - 2 * (i & 3))) & 3) * 85;
        if ((i & 3) == 3) in++;
      } else {
        v = (i & 1 ? *in & 15 : *in >> 4) * 17;
        if (i & 1) in++;
      }
      out[y * stride + x] = v;
    }
  return out;
}

int main() {
  // The image: what is loaded is passed over, and a font cut in two is found on both sides of the cut.
  Segments s;
  assert(s.add(0x3C260020, 5000, 24) && s.add(0x1000, 100, 6000) && s.add(0x42000020, 900, 7000) && s.add(0, 40, 7990) &&
         s.add(0x1064, 300, 8000));
  uint32_t at = 0, follow = 0;
  assert(s.count == 2 && s.bytes() == 400);
  assert(s.find(0x1000, at, follow) && at == 6000 && follow == 100);
  assert(s.find(0x1063, at, follow) && at == 6099 && follow == 1);
  assert(s.find(0x1064, at, follow) && at == 8000 && follow == 300);
  assert(!s.find(0x1064 + 300, at, follow) && !s.find(0xFFF, at, follow));
  assert(!in_flash(0) && !in_flash(0x3C260020) && in_flash(0x1000));

  assert(s.end() == 0x1064 + 300);

  // What is read for a glyph: always all of it, a small one with its neighbours, never past the end, and a block and the
  // glyph that starts it by two keys.
  Piece p = piece_of(0x1804, 100, 0x9000);
  assert(p.from == 0x1800 && p.bytes == 2048 && p.skip == 4);
  p = piece_of(0x1804, 100, 0x1900);
  assert(p.from == 0x1800 && p.bytes == 0x100 && p.skip == 4);
  p = piece_of(0x1FF0, 100, 0x9000);  // over the edge of a block
  assert(p.from == 0x1FF0 && p.bytes == 100 && p.skip == 0);
  p = piece_of(0x1804, 1500, 0x9000);
  assert(p.from == 0x1804 && p.bytes == 1500 && p.skip == 0);
  assert(piece_of(0x2000, 100, 0x9000).key != piece_of(0x2000, 1500, 0x9000).key);
  assert(piece_of(0x2000, 100, 0x9000).key == piece_of(0x2100, 100, 0x9000).key);

  assert(keep_bytes(1000 * 1024, 5000, 8 << 20) == 128 * 1024);
  assert(keep_bytes(3200 * 1024, 5000, 16 << 20) == 400 * 1024);
  assert(keep_bytes(1000 * 1024, 50000, 8 << 20) == 200000);
  assert(keep_bytes(3200 * 1024, 5000, 28 << 20) == 1024 * 1024);
  assert(keep_bytes(700 * 1024, 5000, 28 << 20) == 700 * 1024);

  std::mt19937 random(615);
  // The bits, against ESPHome's own way, with a stride wider than the glyph.
  for (int bpp : {1, 2, 4})
    for (int round = 0; round < 300; round++) {
      const int w = 1 + random() % 40, h = 1 + random() % 40, stride = w + random() % 9;
      std::vector<uint8_t> in(packed(w, h, bpp));
      for (auto &b : in) b = random();
      std::vector<uint8_t> out(stride * h, 7);
      unpack(in.data(), w, h, bpp, out.data(), stride);
      assert(out == esphome_way(in.data(), w, h, bpp, stride));
    }

  // The ring: whatever it says it has is what was put there, and it never writes past its block.
  for (uint32_t size : {64u, 1000u, 20000u, 400000u}) {
    std::vector<uint8_t> block(size + 16, 0xEE);
    std::vector<Ring::Slot> slots(Ring::RECORDS);
    Ring ring;
    assert(!ring.ready());
    ring.start(block.data(), size, slots.data());
    std::map<uint32_t, uint32_t> length;
    int hits = 0;
    for (int round = 0; round < 60000; round++) {
      const uint32_t address = 0x1000 + (random() % 1800) * 64;
      const uint32_t bytes = length.count(address) ? length[address] : (length[address] = 1 + random() % 700);
      const auto fill = [&](uint32_t i) { return static_cast<uint8_t>(address / 64 * 31 + i); };
      if (const uint8_t *kept = ring.find(address)) {
        hits++;
        for (uint32_t i = 0; i < bytes; i++) assert(kept[i] == fill(i));
        continue;
      }
      uint8_t *room = ring.take(address, bytes);
      if (bytes > size) {
        assert(!room);
        continue;
      }
      assert(room >= block.data() && room + bytes <= block.data() + size);
      if (random() % 50 == 0) {  // the flash did not answer
        ring.drop_newest();
        assert(!ring.find(address));
        continue;
      }
      for (uint32_t i = 0; i < bytes; i++) room[i] = fill(i);
      assert(ring.find(address) == room);
    }
    assert(size < 1000 || hits > 0);
    for (int i = 0; i < 16; i++) assert(block[size + i] == 0xEE);
    ring.clear();
    assert(ring.kept() == 0 && !ring.find(0x1000));
  }
  puts("glyph_flash: ok");
}
