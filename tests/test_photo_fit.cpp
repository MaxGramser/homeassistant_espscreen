// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_photo_fit.cpp -o /tmp/test_photo_fit && /tmp/test_photo_fit
// A photo of the SD card made for its place (components/sd_card/photo_fit.h): which way up its EXIF says it is, the size
// the decoder is asked for, and its pixels in the place.
#include "../components/sd_card/photo_fit.h"
#include <cassert>
#include <vector>

using namespace photo_fit;

// A JPEG's head with an EXIF segment that names this orientation, in either byte order, after a JFIF segment.
static std::vector<uint8_t> photo(int orientation, bool little) {
  std::vector<uint8_t> d{0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0};
  std::vector<uint8_t> t;
  const auto u16 = [&](int v) { if (little) { t.push_back(v & 255); t.push_back(v >> 8); } else { t.push_back(v >> 8); t.push_back(v & 255); } };
  const auto u32 = [&](int v) { if (little) { u16(v & 65535); u16(v >> 16); } else { u16(v >> 16); u16(v & 65535); } };
  t.push_back(little ? 'I' : 'M'); t.push_back(little ? 'I' : 'M');
  u16(42); u32(8); u16(2);
  u16(0x0100); u16(3); u32(1); u16(4032); u16(0);           // another entry first
  u16(0x0112); u16(3); u32(1); u16(orientation); u16(0);
  u32(0);
  const size_t length = 2 + 6 + t.size();
  d.insert(d.end(), {0xFF, 0xE1, static_cast<uint8_t>(length >> 8), static_cast<uint8_t>(length), 'E', 'x', 'i', 'f', 0, 0});
  d.insert(d.end(), t.begin(), t.end());
  d.insert(d.end(), {0xFF, 0xDA, 0, 2});
  return d;
}

int main() {
  for (const bool little : {true, false}) {
    const int turns[] = {0, 0, 0, 180, 180, 90, 90, 270, 270};
    for (int o = 1; o <= 8; ++o) { const auto d = photo(o, little); assert(turn_of(d.data(), d.size()) == turns[o]); }
    const auto odd = photo(9, little);
    assert(turn_of(odd.data(), odd.size()) == 0);
    // Cut anywhere, it reads nothing past its end.
    const auto whole = photo(6, little);
    for (size_t n = 0; n < whole.size(); ++n) { std::vector<uint8_t> cut(whole.begin(), whole.begin() + n); turn_of(cut.data(), cut.size()); }
  }
  const uint8_t plain[] = {0xFF, 0xD8, 0xFF, 0xDA, 0, 2};
  assert(turn_of(plain, sizeof(plain)) == 0);

  // A phone's photo over a 10-inch glass: decoded to the glass's width, cut above and below.
  Plan p = plan(4032, 3024, 0, 1280, 800, false);
  assert(p.scale_w == 1280 && p.scale_h == 960 && p.w == 1280 && p.h == 960);
  // Held upright: it lies on its side in the file, so its sides change places.
  p = plan(4032, 3024, 90, 1280, 800, false);
  assert(p.w >= 1280 && p.h >= 800 && p.w == p.scale_h && p.h == p.scale_w);
  // Whole within the place: never larger than it.
  p = plan(4032, 3024, 90, 1280, 800, true);
  assert(p.w <= 1280 && p.h <= 800 && p.h > 792);
  // A photo smaller than its place comes at its own size, upright at any size.
  p = plan(333, 251, 0, 1280, 800, false);
  assert(p.scale_w == 0 && p.scale_h == 0 && p.w == 333 && p.h == 251);
  // Turned, in steps of eight.
  p = plan(333, 251, 90, 1280, 800, false);
  assert(p.scale_w % 8 == 0 && p.scale_h % 8 == 0 && p.w == p.scale_h && p.h == p.scale_w && p.w >= 251 * 3 / 4);
  // A little smaller than it is, the decoder would lose rows of it (issue 646): its own size, for place() to bring down.
  for (const int turn : {0, 90, 180, 270}) for (const bool contain : {false, true}) {
    const bool side = turn % 180 != 0;
    p = plan(1280, 800, turn, side ? 790 : 1265, side ? 1265 : 790, contain);
    assert(!p.scale_w && !p.scale_h && p.w == (side ? 800 : 1280) && p.h == (side ? 1280 : 800));
  }
  p = plan(1280, 800, 0, 1024, 640, false);
  assert(p.scale_w == 1024 && p.scale_h == 640);
  // The decoder brings it down to an eighth at most.
  p = plan(8000, 6000, 0, 100, 75, false);
  assert(p.scale_w == 1000 && p.scale_h == 752 && p.scale_w * 8 >= 8000 && p.scale_h * 8 >= 6000);
  // For every size, turn and place: multiples of eight, within the decoder's reach, and a filled place is filled.
  for (int w = 8; w < 5000; w += 317) for (int h = 8; h < 4000; h += 211)
    for (const int turn : {0, 90, 180, 270}) for (const bool contain : {false, true}) {
      p = plan(w, h, turn, 480, 320, contain);
      assert(p.w > 0 && p.h > 0 && p.scale_w % 8 == 0 && p.scale_h % 8 == 0 && (p.scale_w == 0) == (p.scale_h == 0));
      if (p.scale_w) assert(p.scale_w <= w && p.scale_h <= h && p.scale_w * 8 >= w && p.scale_h * 8 >= h);
      if (p.scale_h && h >= 128) assert(p.scale_h * 100 <= h * 95);  // never where the decoder loses rows
      // Turned at a size the decoder only turns scaled, it may come an eighth short, which place() makes up.
      const bool side = turn % 180 != 0, short_of = turn && (w % 8 || h % 8);
      const int across = (side ? h : w) / 8 * 8, down = (side ? w : h) / 8 * 8;
      if (!contain && across >= 480 && down >= 320) assert(p.w >= (short_of ? 420 : 480) && p.h >= (short_of ? 280 : 320));
    }

  // Automatic: a photo of about its place's shape fills it, a tall one on a wide glass shows whole.
  assert(about(4032, 3024, 1280, 800) && about(1280, 800, 1280, 800) && !about(3024, 4032, 1280, 800) && !about(4000, 1000, 1280, 800));

  // Pixel for pixel when it is a cut of its place.
  std::vector<uint16_t> in(16 * 12), out(16 * 8, 1);
  for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<uint16_t>(i);
  place(in.data(), 16, 12, out.data(), 16, 8, false, 0);
  assert(out[0] == 2 * 16 && out.back() == 10 * 16 - 1);
  // Whole within it, in the middle, its ground on either side.
  out.assign(16 * 8, 1);
  std::vector<uint16_t> tall(4 * 8, 0xFFFF);
  place(tall.data(), 4, 8, out.data(), 16, 8, true, 0x1234);
  assert(out[0] == 0x1234 && out[6] == 0xFFFF && out[9] == 0xFFFF && out[10] == 0x1234);
  // Enlarged: the place is filled to its corners, and one colour stays that colour.
  std::vector<uint16_t> red(5 * 3, 0xF800);
  out.assign(16 * 8, 1);
  place(red.data(), 5, 3, out.data(), 16, 8, false, 0);
  for (const uint16_t c : out) assert(c == 0xF800);
  // Corners: the outermost pixel is the ground, the arc's inside stays.
  std::vector<uint16_t> card(40 * 30, 0xFFFF);
  corners(card.data(), 40, 30, 8, 0x0000);
  for (const size_t at : {size_t(0), size_t(39), size_t(29 * 40), size_t(30 * 40 - 1)}) assert(card[at] == 0);
  assert(card[8] == 0xFFFF && card[20 * 40 + 20] == 0xFFFF && card[8 * 40] == 0xFFFF);
  corners(card.data(), 40, 30, 400, 0x0000);  // more than half a side: as far as it goes
  assert(rgb565(0xFF0000) == 0xF800 && rgb565(0x00FF00) == 0x07E0 && rgb565(0x0000FF) == 0x001F);
  return 0;
}
