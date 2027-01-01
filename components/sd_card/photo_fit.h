#pragma once
// A photo made for its place (docs/SD_CARD.md): which way up it is, how far the decoder brings it down, and its pixels
// cut, scaled and cornered into the place. Pure, free of ESP-IDF and the decoder: tests/test_photo_fit.cpp checks it.
//
// A camera writes a photo as its sensor lies and says in the file how to turn it (EXIF's Orientation): without it every
// photo of a phone held upright lies on its side. The decoder (Espressif's esp_new_jpeg) scales while it decodes, to any
// size in steps of eight pixels down to an eighth, so a photo of twelve megapixels never stands whole in memory.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace photo_fit {

// How far the picture is to be turned clockwise to stand upright, 0, 90, 180 or 270, by the Orientation in its EXIF
// segment. A mirrored one (2, 4, 5, 7: no camera writes it by itself) is turned and not mirrored. 0 without EXIF.
inline int turn_of(const uint8_t *data, size_t size) {
  if (size < 4 || data[0] != 0xFF || data[1] != 0xD8) return 0;
  size_t at = 2;
  while (at + 4 <= size && data[at] == 0xFF) {
    const uint8_t marker = data[at + 1];
    if (marker == 0xFF) { ++at; continue; }
    if (marker == 0xDA || marker == 0xD9) return 0;  // the pixels begin: no EXIF came
    const size_t length = static_cast<size_t>(data[at + 2]) << 8 | data[at + 3];
    if (length < 2 || at + 2 + length > size) return 0;
    const uint8_t *body = data + at + 4;
    const size_t have = length - 2;
    if (marker == 0xE1 && have >= 14 && body[0] == 'E' && body[1] == 'x' && body[2] == 'i' && body[3] == 'f' && !body[4] && !body[5]) {
      const uint8_t *tiff = body + 6;
      const size_t room = have - 6;
      const bool little = tiff[0] == 'I';
      const auto u16 = [&](size_t o) { return little ? tiff[o] | tiff[o + 1] << 8 : tiff[o] << 8 | tiff[o + 1]; };
      const auto u32 = [&](size_t o) {
        return little ? static_cast<uint32_t>(u16(o)) | static_cast<uint32_t>(u16(o + 2)) << 16
                      : static_cast<uint32_t>(u16(o)) << 16 | static_cast<uint32_t>(u16(o + 2));
      };
      const size_t table = u32(4);
      if (table > room || room - table < 2) return 0;
      const int count = u16(table);
      for (int i = 0; i < count; ++i) {
        const size_t row = table + 2 + static_cast<size_t>(i) * 12;
        if (row + 12 > room) return 0;
        if (u16(row) != 0x0112) continue;
        switch (u16(row + 8)) {
          case 3: case 4: return 180;
          case 5: case 6: return 90;
          case 7: case 8: return 270;
          default: return 0;
        }
      }
      return 0;
    }
    at += 2 + length;
  }
  return 0;
}

// Whether a photo is about the shape of its place, neither a quarter wider nor taller, so that filling the place cuts
// little of it: the rule of the app's photos (picture_paint.fills).
inline bool about(int w, int h, int box_w, int box_h) {
  const int64_t a = static_cast<int64_t>(w) * box_h, b = static_cast<int64_t>(box_w) * h;
  return a * 4 <= b * 5 && b * 4 <= a * 5;
}

// The decoder brings a photo down right only when it gets clearly smaller. Within some 2.5 % of its own height it leaves
// out whole rows of blocks and closes up the rest: 1280 x 800 at 1272 x 792 lost 112 of its rows, at 1248 x 784 none
// (esp_new_jpeg 1.0.2 on an ESP32-P4, every step measured 2027-01-01, issue 646; the width alone never does it). So
// above this share of its own size a photo comes at its own, and place() brings it down the rest.
constexpr double SCALED_MOST = 7.0 / 8;

// What to ask of the decoder for a photo of `w` x `h` as it lies in the file.
struct Plan {
  int scale_w = 0, scale_h = 0;  // the size it decodes to, before the turn; multiples of 8, or 0 for the photo's own
  int w = 0, h = 0;              // what comes out, after the turn
  bool whole = false;            // the decoder cannot turn this one at its own size: not shown turned
};
inline Plan plan(int w, int h, int turn, int box_w, int box_h, bool contain) {
  Plan p;
  if (w <= 0 || h <= 0 || box_w <= 0 || box_h <= 0) return p;
  const bool side = turn == 90 || turn == 270;
  const double across = side ? h : w, down = side ? w : h;  // as it stands upright
  const double sx = box_w / across, sy = box_h / down;
  double s = std::min(1.0, contain ? std::min(sx, sy) : std::max(sx, sy));
  if (s > SCALED_MOST) s = turn == 0 || (w % 8 == 0 && h % 8 == 0) ? 1.0 : SCALED_MOST;  // another size it only turns scaled
  // To a step of eight: up for a photo that fills its place, down for one that stands within it, so place() only cuts or
  // centres it. Never over the photo's own size, never under an eighth.
  const auto eight = [contain](double want, int own) {
    int v = static_cast<int>(contain ? std::floor(want / 8.0 + 1e-6) : std::ceil(want / 8.0 - 1e-6)) * 8;
    v = std::max(v, (own + 63) / 64 * 8);
    return std::min(v, own / 8 * 8);
  };
  const int sw = eight(w * s, w), sh = eight(h * s, h);
  if (sw < 8 || sh < 8) {  // a picture under eight pixels a side: as it is, upright or not
    p.w = w; p.h = h;
    p.whole = turn != 0;
    return p;
  }
  // At its own size it names none. Else both: one side alone cannot be scaled.
  if (s < 1.0) { p.scale_w = sw; p.scale_h = sh; }
  const int dw = p.scale_w ? p.scale_w : w, dh = p.scale_h ? p.scale_h : h;
  p.w = side ? dh : dw;
  p.h = side ? dw : dh;
  return p;
}

inline uint16_t rgb565(uint32_t rgb) {
  return static_cast<uint16_t>((rgb >> 8 & 0xF800) | (rgb >> 5 & 0x07E0) | (rgb >> 3 & 0x001F));
}
// `a` over `b` by `n` of 32.
inline uint16_t mix(uint16_t a, uint16_t b, unsigned n) {
  const auto spread = [](uint16_t c) { return (c | static_cast<uint32_t>(c) << 16) & 0x07E0F81Fu; };
  const uint32_t m = (spread(a) * n + spread(b) * (32 - n)) >> 5 & 0x07E0F81Fu;
  return static_cast<uint16_t>(m | m >> 16);
}

// The decoded photo (`w` x `h`, RGB565) into the place `out` (`box_w` x `box_h`): filling it, cut in the middle, or
// whole within it on `ground`. Pixel for pixel where the decoder brought it to size already, else between its pixels.
inline void place(const uint16_t *in, int w, int h, uint16_t *out, int box_w, int box_h, bool contain, uint16_t ground) {
  if (!in || w <= 0 || h <= 0) return;
  const double sx = static_cast<double>(box_w) / w, sy = static_cast<double>(box_h) / h;
  double s = contain ? std::min(sx, sy) : std::max(sx, sy);
  // Within a step of eight of its place the photo is cut or centred, never drawn again: a scale of 0.99 only blurs it.
  const int over_w = contain ? box_w - w : w - box_w, over_h = contain ? box_h - h : h - box_h;
  if (over_w >= 0 && over_h >= 0 && std::min(over_w, over_h) < 8) s = 1.0;
  const int pw = contain ? std::max(1, std::min(box_w, static_cast<int>(std::lround(w * s)))) : box_w;
  const int ph = contain ? std::max(1, std::min(box_h, static_cast<int>(std::lround(h * s)))) : box_h;
  const int left = (box_w - pw) / 2, top = (box_h - ph) / 2;
  if (contain) std::fill(out, out + static_cast<size_t>(box_w) * box_h, ground);
  if (s == 1.0) {
    const int cx = (w - pw) / 2, cy = (h - ph) / 2;
    for (int y = 0; y < ph; ++y)
      std::copy_n(in + static_cast<size_t>(cy + y) * w + cx, pw, out + static_cast<size_t>(top + y) * box_w + left);
    return;
  }
  // Fixed point, 16 bits under the point: the photo's place of each of the box's pixels.
  const double step = 1.0 / s;
  const double x0 = (w - pw * step) / 2 + step / 2 - 0.5, y0 = (h - ph * step) / 2 + step / 2 - 0.5;
  const int32_t dx = static_cast<int32_t>(step * 65536);
  for (int y = 0; y < ph; ++y) {
    const double fy = std::clamp(y0 + y * step, 0.0, static_cast<double>(h - 1));
    const int iy = static_cast<int>(fy);
    const unsigned ny = static_cast<unsigned>((fy - iy) * 32);
    const uint16_t *a = in + static_cast<size_t>(iy) * w, *b = iy + 1 < h ? a + w : a;
    uint16_t *to = out + static_cast<size_t>(top + y) * box_w + left;
    int64_t fx = static_cast<int64_t>(x0 * 65536);
    for (int x = 0; x < pw; ++x, fx += dx) {
      const int64_t at = std::clamp<int64_t>(fx, 0, static_cast<int64_t>(w - 1) << 16);
      const int ix = static_cast<int>(at >> 16), jx = ix + 1 < w ? ix + 1 : ix;
      const unsigned nx = static_cast<unsigned>(at >> 11 & 31);
      to[x] = mix(mix(b[jx], b[ix], nx), mix(a[jx], a[ix], nx), ny);
    }
  }
}

// The place's corners in the colour behind it, with a soft edge of a pixel, as the app paints them.
inline void corners(uint16_t *out, int w, int h, int radius, uint16_t ground) {
  radius = std::min({radius, w / 2, h / 2});
  for (int y = 0; y < radius; ++y)
    for (int x = 0; x < radius; ++x) {
      const double dx = radius - x - 0.5, dy = radius - y - 0.5;
      const double over = std::sqrt(dx * dx + dy * dy) - radius + 0.5;
      if (over <= 0) break;  // the rest of the row lies inside the arc
      const unsigned n = over >= 1 ? 32 : static_cast<unsigned>(over * 32);
      for (const int px : {x, w - 1 - x})
        for (const int py : {y, h - 1 - y}) {
          uint16_t &p = out[static_cast<size_t>(py) * w + px];
          p = mix(ground, p, n);
        }
    }
}

}  // namespace photo_fit
