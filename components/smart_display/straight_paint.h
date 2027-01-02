#pragma once
// Pixels a card works out itself, into the very buffer LVGL draws this strip of the glass in: no picture of its own to
// fill and to copy, which on a 10-inch glass was half of a frame's time (2026-12-12: the memory, not the sums, is what
// a large part of the glass waits for). What LVGL has queued under it is drawn first; what comes after it is laid over
// it as always. A cover's window (module_cover_window.cpp), a light's glow and a sky (module_scene_tiles.cpp) are
// painted so.
//
// What it knows: LVGL's layer. What it does not know: what is painted.
#include <cmath>
#include <cstring>
#include "lvgl.h"
#include "lvgl_private.h"  // lv_area_intersect and an area of the layer, which LVGL 9 keeps out of lvgl.h
#include "rgb565.h"
#include "roomy.h"

namespace straight_paint {
// The two bytes of every pixel the other way round.
inline void turn_bytes(const rgb565::Into &out) {
  typedef uint32_t __attribute__((may_alias)) Two;
  for (int y = out.y0; y < out.y1; ++y) {
    uint16_t *p = &out.at(out.x0, y);
    int n = out.x1 - out.x0;
    auto one = [&] {
      *p = uint16_t(*p << 8 | *p >> 8);
      ++p;
      --n;
    };
    if (n && reinterpret_cast<uintptr_t>(p) & 2) one();
    for (; n > 1; n -= 2, p += 2) {
      const uint32_t v = *reinterpret_cast<Two *>(p);
      *reinterpret_cast<Two *>(p) = (v & 0x00FF00FF) << 8 | (v >> 8 & 0x00FF00FF);
    }
    if (n) one();
  }
}

// Calls `paint(rgb565::Into)` for the part of `area` this layer holds. False where the layer's pixels are others (the
// editor's preview draws in 32 bits) or it is drawn see-through: the caller gives LVGL a picture then.
template <class Paint>
inline bool into(lv_layer_t *layer, const lv_area_t &area, Paint &&paint) {
  // An RGB panel of an ESP32-S3 takes its pixels with their bytes turned: what is there is turned back for the painter.
  const bool turned = layer->color_format == LV_COLOR_FORMAT_RGB565_SWAPPED;
  if ((layer->color_format != LV_COLOR_FORMAT_RGB565 && !turned) || !layer->draw_buf || layer->opa < LV_OPA_MAX)
    return false;
  lv_area_t part;
  if (!lv_area_intersect(&part, &area, &layer->_clip_area) || !lv_area_intersect(&part, &part, &layer->buf_area))
    return true;
  for (int n = 0; layer->draw_task_head && n < 1000; ++n) lv_draw_dispatch();
  if (layer->draw_task_head) return false;
  rgb565::Into out;
  out.pixels = static_cast<uint16_t *>(
      lv_draw_buf_goto_xy(layer->draw_buf, part.x1 - layer->buf_area.x1, part.y1 - layer->buf_area.y1));
  out.stride = layer->draw_buf->header.stride / 2;
  out.x0 = part.x1 - area.x1;
  out.y0 = part.y1 - area.y1;
  out.x1 = part.x2 - area.x1 + 1;
  out.y1 = part.y2 - area.y1 + 1;
  if (turned) turn_bytes(out);
  paint(out);
  if (turned) turn_bytes(out);
  return true;
}

// Round corners for what is painted over a whole card: keep() remembers what stands in them, round() puts that back
// outside the curve and mixes the two along it.
struct Corners {
  int r = 0;
  // PSRAM first: a card with large corners keeps up to a few kilobytes here, and they grow in the middle of a draw.
  roomy::List<uint8_t> in;  // of 32, how much of a pixel lies inside: r x r, the corner at the top left
  roomy::List<uint16_t> under;
  void of(int radius) {
    if (radius == r) return;
    r = radius;
    in.assign(size_t(r) * r, 0);
    for (int y = 0; y < r; ++y)
      for (int x = 0; x < r; ++x)
        in[size_t(y) * r + x] = uint8_t(32 * rgb565::clamp01(r + 0.5f - std::hypot(r - x - 0.5f, r - y - 0.5f)) + 0.5f);
  }
  void keep(const rgb565::Into &out, int w, int h) {
    under.clear();
    each(out, w, h, [&](uint16_t &p, int) { under.push_back(p); });
  }
  void round(const rgb565::Into &out, int w, int h) {
    size_t i = 0;
    each(out, w, h, [&](uint16_t &p, int k) { p = rgb565::over(p, under[i++], k); });
  }

 private:
  // Every pixel of a corner that is not whole.
  template <class F>
  void each(const rgb565::Into &out, int w, int h, F f) {
    for (int y = out.y0; y < out.y1; ++y) {
      const int cy = y < r ? y : y >= h - r ? h - 1 - y : -1;
      if (cy < 0) continue;
      for (int x = out.x0; x < std::min(out.x1, r); ++x)
        if (const int k = in[size_t(cy) * r + x]; k < 32) f(out.at(x, y), k);
      for (int x = std::max(out.x0, w - r); x < out.x1; ++x)
        if (const int k = in[size_t(cy) * r + w - 1 - x]; k < 32) f(out.at(x, y), k);
    }
  }
};

// A picture of its own, for a layer into() leaves alone: LVGL lays it down, rounded and as see-through as it is asked.
struct Copy {
  Copy() = default;
  Copy(const Copy &) = delete;
  Copy &operator=(const Copy &) = delete;
  ~Copy() { release(); }
  template <class Paint>
  void draw(lv_layer_t *layer, const lv_area_t &area, int radius, lv_opa_t opa, Paint &&paint) {
    const int w = lv_area_get_width(&area), h = lv_area_get_height(&area);
    const size_t pixels = size_t(w) * h;
    if (room < pixels) {
      release();
      picture = static_cast<uint16_t *>(roomy::allocate(pixels * 2));
      room = picture ? pixels : 0;
      if (!picture) return;
    }
    lv_image_cache_drop(&image);
    rgb565::Into all;
    all.pixels = picture;
    all.stride = w;
    all.x1 = w;
    all.y1 = h;
    paint(all);
    image.header = {};
    image.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.header.cf = LV_COLOR_FORMAT_RGB565;
    image.header.w = w;
    image.header.h = h;
    image.header.stride = w * 2;
    image.data = reinterpret_cast<const uint8_t *>(picture);
    image.data_size = uint32_t(pixels * 2);
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &image;
    d.clip_radius = radius;
    d.opa = opa;
    lv_draw_image(layer, &d, &area);
  }

 private:
  uint16_t *picture = nullptr;
  size_t room = 0;
  lv_image_dsc_t image{};
  void release() {
    if (!picture) return;
    lv_image_cache_drop(&image);
    roomy::release(picture);
    picture = nullptr;
    room = 0;
  }
};
}  // namespace straight_paint
