// The one picture a screen gets of a meeting (docs/ZOOM.md): one person over all of it, or several in a grid, each cut to
// fill their place, with their name, and a rim around who speaks. Plain arithmetic on I420, full range; the names come as
// masks (words.h), so this file knows no fonts and no Zoom. tests/test_zoom_mosaic.cpp proves it.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace mosaic {
constexpr int W = 640, H = 360;    // both a multiple of 8: what the screen's JPEG decoder asks
constexpr int SHARE_W = 1280, SHARE_H = 720;  // with a shared screen, whose text is to be read; the same shape, so nothing stays beside it
constexpr int STRIP = 200, BESIDE = 4;        // the people beside it: how wide, and how many
constexpr int GAP = 4, RIM = 3, MOST = 9;
constexpr uint8_t GROUND = 14, EMPTY = 44, RIM_INK = 226, INK = 240;

struct Mask { int w = 0, h = 0; std::vector<uint8_t> a; };       // how much of the ink each pixel gets
struct Frame { int w = 0, h = 0; std::vector<uint8_t> yuv; };   // I420, even sizes
struct Box { int x, y, w, h; };
struct Person { const Frame *frame = nullptr; const Mask *name = nullptr, *large = nullptr; bool speaks = false, pinned = false; };

inline int columns(int n) { return n <= 1 ? 1 : n <= 4 ? 2 : 3; }

// The places of `n` people, row by row, the last row in the middle; every place is even in size and position, as I420's colour is.
inline std::vector<Box> places(int n) {
  n = std::clamp(n, 1, MOST);
  if (n == 1) return {{0, 0, W, H}};
  const int cols = columns(n), rows = (n + cols - 1) / cols;
  const int side = std::max(cols, rows);
  const int w = (W - GAP * (side + 1)) / side / 2 * 2, h = std::min((H - GAP * (rows + 1)) / rows, w * 9 / 16) / 2 * 2;
  const int top = (H - rows * h - (rows - 1) * GAP) / 4 * 2;
  std::vector<Box> out;
  for (int i = 0; i < n; i++) {
    const int row = i / cols, here = std::min(cols, n - row * cols);
    const int left = (W - here * w - (here - 1) * GAP) / 4 * 2;
    out.push_back({left + (i % cols) * (w + GAP), top + row * (h + GAP), w, h});
  }
  return out;
}

// Beside a shared screen: the share first, then the people in a strip on the right.
inline std::vector<Box> share_places(int n) {
  n = std::clamp(n, 0, BESIDE);
  const int w = SHARE_W - (n ? STRIP + 2 * GAP : 0), h = std::min(SHARE_H, w * 9 / 16 / 2 * 2), tall = STRIP * 9 / 16 / 2 * 2;
  std::vector<Box> out{{0, (SHARE_H - h) / 4 * 2, w, h}};
  const int top = (SHARE_H - n * tall - (n - 1) * GAP * 2) / 4 * 2;
  for (int i = 0; i < n; i++) out.push_back({w + GAP, top + i * (tall + GAP * 2), STRIP, tall});
  return out;
}

// Which place a finger is on, at x, y in thousandths of the picture: with a share 0 is the share and 1 the first person
// beside it, without one 0 is the first person; -1 beside them all.
inline int hit(int people, bool share, int x, int y) {
  const auto all = share ? share_places(people) : places(people);
  const int px = x * (share ? SHARE_W : W) / 1000, py = y * (share ? SHARE_H : H) / 1000;
  for (size_t i = 0; i < all.size(); i++)
    if (px >= all[i].x && px < all[i].x + all[i].w && py >= all[i].y && py < all[i].y + all[i].h) return i;
  return -1;
}

inline void plane(const uint8_t *from, int fw, int fh, int stride, uint8_t *to, int to_stride, int w, int h) {
  if (fw == w && fh == h) {
    for (int y = 0; y < h; y++) std::copy_n(from + y * stride, w, to + y * to_stride);
    return;
  }
  for (int y = 0; y < h; y++) {      // bilinear, in 1/256
    const int sy = std::max(0, ((2 * y + 1) * fh * 128) / h - 128), y0 = sy >> 8, fy = sy & 255, y1 = std::min(y0 + 1, fh - 1);
    for (int x = 0; x < w; x++) {
      const int sx = std::max(0, ((2 * x + 1) * fw * 128) / w - 128), x0 = sx >> 8, fx = sx & 255, x1 = std::min(x0 + 1, fw - 1);
      const uint8_t *a = from + y0 * stride, *b = from + y1 * stride;
      to[y * to_stride + x] = ((a[x0] * (256 - fx) + a[x1] * fx) * (256 - fy) + (b[x0] * (256 - fx) + b[x1] * fx) * fy) >> 16;
    }
  }
}

struct Canvas {
  int W = mosaic::W, H = mosaic::H;
  std::vector<uint8_t> yuv = std::vector<uint8_t>(W * H * 3 / 2);
  void size(int w, int h) {
    if (w == W && h == H) return;
    W = w, H = h;
    yuv.assign(W * H * 3 / 2, 0);
  }
  uint8_t *y() { return yuv.data(); }
  uint8_t *u() { return y() + W * H; }
  uint8_t *v() { return u() + W * H / 4; }

  void fill(Box b, uint8_t luma) {
    for (int r = b.y; r < b.y + b.h; r++) std::fill_n(y() + r * W + b.x, b.w, luma);
    for (int r = b.y / 2; r < (b.y + b.h) / 2; r++) {
      std::fill_n(u() + r * W / 2 + b.x / 2, b.w / 2, 128);
      std::fill_n(v() + r * W / 2 + b.x / 2, b.w / 2, 128);
    }
  }
  void words(const Mask &m, int x, int top) {
    for (int r = 0; r < m.h; r++) for (int c = 0; c < m.w; c++) {
      if (x + c < 0 || x + c >= W || top + r < 0 || top + r >= H) continue;
      uint8_t &p = y()[(top + r) * W + x + c];
      p += (INK - p) * m.a[r * m.w + c] / 255;
    }
  }
  // Cut to fill in a grid; alone, the whole picture with what is left beside it dark.
  void picture(const Frame &f, Box b, bool whole) {
    int cw = f.w, ch = f.h;
    if (whole) {
      Box in = b;
      if (f.w * b.h > f.h * b.w) in.h = b.w * f.h / f.w / 2 * 2; else in.w = b.h * f.w / f.h / 2 * 2;
      in.x += (b.w - in.w) / 4 * 2; in.y += (b.h - in.h) / 4 * 2;
      b = in;
    } else if (f.w * b.h > f.h * b.w) cw = f.h * b.w / b.h / 2 * 2; else ch = f.w * b.h / b.w / 2 * 2;
    const int x = (f.w - cw) / 4 * 2, top = (f.h - ch) / 4 * 2;
    const uint8_t *fy = f.yuv.data(), *fu = fy + f.w * f.h, *fv = fu + f.w * f.h / 4;
    plane(fy + top * f.w + x, cw, ch, f.w, y() + b.y * W + b.x, W, b.w, b.h);
    const size_t at = b.y / 2 * (W / 2) + b.x / 2, from = top / 2 * (f.w / 2) + x / 2;
    plane(fu + from, cw / 2, ch / 2, f.w / 2, u() + at, W / 2, b.w / 2, b.h / 2);
    plane(fv + from, cw / 2, ch / 2, f.w / 2, v() + at, W / 2, b.w / 2, b.h / 2);
  }

  void draw(const std::vector<Person> &people, const Frame *share = nullptr) {
    size(share ? SHARE_W : mosaic::W, share ? SHARE_H : mosaic::H);
    fill({0, 0, W, H}, GROUND);
    auto where = share ? share_places(people.size()) : places(people.size());
    if (share) {
      if (share->w >= 16 && share->h >= 16) picture(*share, where[0], true);
      where.erase(where.begin());
    }
    const bool alone = !share && where.size() == 1;
    for (size_t i = 0; i < where.size() && i < people.size(); i++) {
      const auto &who = people[i];
      const Box b = where[i];
      if (who.speaks && !alone) fill({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, RIM_INK);
      if (who.frame && who.frame->w >= 16 && who.frame->h >= 16) {
        fill(b, GROUND);
        picture(*who.frame, b, alone);
        if (who.name && (!alone || who.pinned)) {
          const Box strip{b.x, b.y + b.h - (who.name->h + 6) / 2 * 2, std::min(b.w, (who.name->w + 14) / 2 * 2), (who.name->h + 6) / 2 * 2};
          for (int r = strip.y; r < strip.y + strip.h; r++) for (int c = strip.x; c < strip.x + strip.w; c++) y()[r * W + c] = y()[r * W + c] * 2 / 5;
          words(*who.name, b.x + 6, strip.y + 3);
        }
      } else {
        fill(b, alone ? GROUND : EMPTY);
        if (who.large) words(*who.large, b.x + (b.w - who.large->w) / 2, b.y + (b.h - who.large->h) / 2);
      }
    }
  }
};
}  // namespace mosaic
