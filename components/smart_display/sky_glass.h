#pragma once
// The sky under a screensaver, straight onto an ESP32-P4's glass (docs/SCENES.md). Painted at half the glass's size in
// the chip's own memory, a band at a time, and laid down at twice that by the picture engine, turned as the glass is,
// as a live tile's picture. A task on the core the main loop does not run on does all of it, so a finger and Home
// Assistant never wait for a picture. What stands on the sky, the clock, is drawn by LVGL once, kept as a picture of
// its own (Stamp) and mixed over the sky before it reaches the glass.
//
// LVGL's own way there moves every pixel through PSRAM four times with the main loop waiting: 117 ms a picture of a
// 10-inch glass, 169 with the clock, where the engine needs 13 for the same pixels (a Guition 10.1, 2026-12-16).
//
// The main loop owns the sky and the painter borrows it: between start() and idle() nobody else touches it, and
// settle() waits for that.
#include "glass.h"
#include "picture_engine.h"
#include "rgb565.h"
#include "runtime_tiles.h"
#include "weather_sky.h"
#if defined(PICTURE_ENGINE_P4) && defined(SCREEN_PICTURES) && LV_USE_SNAPSHOT
#define SKY_GLASS
#include <atomic>
#include <vector>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "psram_task.h"
#endif

namespace sky_glass {

#ifdef SKY_GLASS
constexpr int ROWS = 16;     // rows of the sky at a time
constexpr int EVEN = 32;     // pixels of the glass that fill the cache's lines
constexpr size_t LINE = 64;  // of the cache
template <class T>
T *memory(size_t count, uint32_t caps = MALLOC_CAP_SPIRAM) {
  return static_cast<T *>(heap_caps_aligned_alloc(LINE, (count * sizeof(T) + LINE - 1) & ~(LINE - 1), caps));
}

using Rects = std::vector<glass::Rect>;
inline bool meet(const glass::Rect &a, const glass::Rect &b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

inline glass::Rect both(const glass::Rect &a, const glass::Rect &b) {
  const int x = std::min(a.x, b.x), y = std::min(a.y, b.y);
  return {x, y, std::max(a.x + a.w, b.x + b.w) - x, std::max(a.y + a.h, b.y + b.h) - y};
}

// A place in the list, one with every place it meets.
inline void join(Rects &list, glass::Rect r) {
  for (size_t i = 0; i < list.size();) {
    if (!meet(list[i], r)) {
      ++i;
      continue;
    }
    r = both(list[i], r);
    list.erase(list.begin() + i);
    i = 0;
  }
  list.push_back(r);
}

struct Painter {
  bool make(int width, int height) {
    if (band) return true;
    if (width % 2 || height % 2 || !glass::direct() || !glass::frame_buffer() || glass::panel().swapped) return false;
    w = width;
    h = height;
    band = memory<uint16_t>(size_t(w / 2) * ROWS, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    strip = memory<uint16_t>(w / 2);
    copier = picture_engine::client();
    drawer = picture_engine::client();
    mixer = picture_engine::mixer();
    go = xSemaphoreCreateBinary();
    ready = xSemaphoreCreateBinary();
    over = false;
    if (band && strip && copier && drawer && mixer && go && ready) {
      xSemaphoreGive(ready);
      running = psram_task::start(task, main, "sky", 6144, this, 1, xPortGetCoreID() ? 0 : 1);
    }
    if (!running) drop();
    return running;
  }
  void drop() {
    if (running) {
      settle();
      over = true;
      xSemaphoreGive(go);
      xSemaphoreTake(ready, portMAX_DELAY);  // settle() gave it back, so this one is taken at once
      while (!ended) vTaskDelay(1);
      psram_task::reap(task);
    }
    running = ended = false;
    forget();
    for (auto *c : {copier, drawer, mixer}) picture_engine::drop(c);
    copier = drawer = mixer = nullptr;
    heap_caps_free(band);
    heap_caps_free(strip);
    band = strip = nullptr;
    for (auto *s : {&go, &ready}) {
      if (*s) vSemaphoreDelete(*s);
      *s = nullptr;
    }
  }
  bool idle() const { return !running || uxSemaphoreGetCount(ready) > 0; }
  void settle() const {
    if (running) {
      xSemaphoreTake(ready, portMAX_DELAY);
      xSemaphoreGive(ready);
    }
  }

  // Another minute, other words: what stands on the sky is drawn again.
  void forget() {
    for (auto &s : stamps) {
      heap_caps_free(s.ink);
      heap_caps_free(s.under);
    }
    stamps.clear();
    kept = false;
  }
  // What stands on the sky: the objects of `root` over `sky_obj`, each as LVGL draws it, places that meet as one. False
  // when there is no room for that.
  bool keep(lv_obj_t *root, lv_obj_t *sky_obj) {
    if (kept) return true;
    settle();
    forget();
    struct Part {
      lv_draw_buf_t *ink;
      int x, y;
    };
    std::vector<Part> parts;
    Rects places;
    lv_obj_update_layout(root);
    bool whole = true;
    for (uint32_t i = lv_obj_get_index(sky_obj) + 1; i < lv_obj_get_child_count(root); ++i) {
      auto *o = lv_obj_get_child(root, i);
      lv_area_t a;
      lv_obj_get_coords(o, &a);
      if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) || a.x2 < a.x1 || a.y2 < a.y1) continue;
      auto *ink = lv_snapshot_take(o, LV_COLOR_FORMAT_ARGB8888);
      if (!ink) {
        whole = false;
        break;
      }
      // A snapshot holds the object and what it draws around itself, as far on every side.
      const int around = (int(ink->header.w) - lv_area_get_width(&a)) / 2;
      const Part p{ink, int(a.x1) - around, int(a.y1) - around};
      parts.push_back(p);
      // Only where it has ink: a line of text is as wide as its room, and the sky alone costs less.
      int x0 = w, y0 = h, x1 = 0, y1 = 0;
      each(p, [&](int x, int y, uint32_t) {
        x0 = std::min(x0, x);
        x1 = std::max(x1, x + 1);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y + 1);
      });
      if (x1 <= x0) continue;
      x0 = x0 / EVEN * EVEN;
      y0 = y0 / EVEN * EVEN;
      x1 = std::min(w, (x1 + EVEN - 1) / EVEN * EVEN);
      y1 = std::min(h, (y1 + EVEN - 1) / EVEN * EVEN);
      join(places, {x0, y0, x1 - x0, y1 - y0});
    }
    const auto panel = glass::panel();
    const int turn = glass::turn();
    for (const auto &r : places) {
      if (!whole) break;
      Stamp s;
      s.place = r;
      s.on = glass::on_panel(r, turn, panel.w, panel.h);
      const size_t count = size_t(r.w) * r.h;
      s.ink = memory<uint8_t>(count);
      s.under = memory<uint16_t>(count);
      stamps.push_back(s);
      if (!s.ink || !s.under) {
        whole = false;
        break;
      }
      std::fill_n(s.ink, count, 0);
      for (const auto &p : parts)
        each(p, [&](int x, int y, uint32_t ink) {
          if (x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h) return;
          const auto at = glass::on_panel({x, y, 1, 1}, turn, panel.w, panel.h);
          s.ink[size_t(at.y - s.on.y) * s.on.w + (at.x - s.on.x)] = ink >> 24;
          if (ink >> 24 == 255) tone = ink << 8 >> 8;  // the clock, the date and the row are in one ink
        });
    }
    for (auto &p : parts) lv_draw_buf_destroy(p.ink);
    if (!whole) forget();
    return kept = whole;
  }
  // The sky as it stands now, its clouds and all, onto the glass; the parts in `away` stay as LVGL drew them. True when
  // the painter took it; idle() once it is there.
  bool start(weather_sky::Scene &scene, const weather_sky::Clouds &clouds, const Rects &away) {
    if (!running || xSemaphoreTake(ready, 0) != pdTRUE) return false;
    sky = &scene;
    air = &clouds;
    skip = away;
    for (const auto &s : stamps) skip.push_back(s.place);
    xSemaphoreGive(go);
    return true;
  }
  // The same sky into what LVGL draws, on the main loop: its first picture, and where something else moved over it.
  // Never waits for the painter: LVGL has the glass while it draws, and the painter may be waiting for that.
  void into(const weather_sky::Scene &scene, const rgb565::Into &out) const {
    const int wide = out.x1 - out.x0, high = out.y1 - out.y0;
    const size_t size = size_t(high) * out.stride * 2;
    const bool even =
        !((out.x0 | out.y0 | out.x1 | out.y1) & 1) && !((reinterpret_cast<uintptr_t>(out.pixels) | size) & (LINE - 1));
    if (even && idle()) {
      Target t{out.pixels, size, out.stride, high, out.x0, out.y0, 0};
      if (lay(drawer, scene, {out.x0, out.y0, wide, high}, t, false)) return;
    }
    // A part the engine cannot take: each pixel twice, by the processor.
    const int from = out.x0 / 2, to = (out.x1 + 1) / 2;
    for (int y = out.y0; y < out.y1; ++y) {
      scene.paint({strip, to - from, from, y / 2, to, y / 2 + 1});
      uint16_t *row = &out.at(out.x0, y);
      for (int x = out.x0; x < out.x1; ++x) *row++ = strip[x / 2 - from];
    }
  }
  uint32_t pictures = 0, us = 0, last = 0;  // how many so far, how long they took, and the last one
  bool failed = false;                      // the engine refused one

 private:
  struct Stamp {
    glass::Rect place, on;  // on the screen as LVGL lays it out, and on the panel
    uint8_t *ink = nullptr;
    uint16_t *under = nullptr;
  };
  // A picture to lay into: its pixels, its size, where on the screen its corner lies and how it is turned.
  struct Target {
    void *pixels;
    size_t size;
    int w, h, x, y, turn;
  };
  template <class P, class F>
  void each(const P &p, F f) const {
    for (int y = 0; y < int(p.ink->header.h); ++y) {
      const auto *row = reinterpret_cast<const uint32_t *>(p.ink->data + size_t(y) * p.ink->header.stride);
      for (int x = 0; x < int(p.ink->header.w); ++x)
        if (row[x] >> 24 && p.x + x >= 0 && p.y + y >= 0 && p.x + x < w && p.y + y < h) f(p.x + x, p.y + y, row[x]);
    }
  }
  bool lay(picture_engine::Client client, const weather_sky::Scene &scene, const glass::Rect &r, const Target &t,
           bool hold) const {
    const int wide = r.w / 2;
    for (int y = r.y; y < r.y + r.h; y += ROWS * 2) {
      const int rows = std::min(ROWS * 2, r.y + r.h - y);
      scene.paint({band, wide, r.x / 2, y / 2, r.x / 2 + wide, (y + rows) / 2});
      const auto at = glass::on_panel({r.x - t.x, y - t.y, r.w, rows}, t.turn, t.w, t.h);
      picture_engine::Block b;
      b.in = band;
      b.in_w = b.bw = wide;
      b.in_rows = b.bh = rows / 2;
      b.out = t.pixels;
      b.out_size = t.size;
      b.out_w = t.w;
      b.out_h = t.h;
      b.x = at.x;
      b.y = at.y;
      b.scale = 2 * picture_engine::AS_IS;
      b.turn = t.turn;
      if (hold) glass::hold();
      const int error = picture_engine::blit(client, b);
      if (hold) glass::release();
      if (error) return false;
    }
    return true;
  }
  bool paint() {
    // Under what falls the clouds are worked out for every other picture: they go far slower than it, and that is a
    // third of the work.
    const bool every = sky->pace() != weather_sky::Scene::FALLS || sky->turn < 1 || sky->flash > 0.01f;
    if (!sky->fresh && (every || (turn_of = !turn_of))) sky->compose(*air);
    const auto panel = glass::panel();
    const int turn = glass::turn();
    const size_t size = size_t(panel.w) * panel.h * 2;
    const Target onto{glass::frame_buffer(), size, panel.w, panel.h, 0, 0, turn};
    for (int y = 0; y < h; y += EVEN) {
      const int rows = std::min(EVEN, h - y);
      for (int x = 0; x < w;) {
        int end = w, past = x;
        for (const auto &k : skip) {
          if (y >= k.y + k.h || y + rows <= k.y || x >= k.x + k.w) continue;
          if (k.x <= x) past = std::max(past, k.x + k.w);
          else end = std::min(end, k.x);
        }
        if (past == x) {
          if (!lay(copier, *sky, {x, y, end - x, rows}, onto, true)) return false;
          past = end;
        }
        x = past;
      }
    }
    for (const auto &s : stamps) {
      const Target under{
          s.under, (size_t(s.on.w) * s.on.h * 2 + LINE - 1) & ~(LINE - 1), s.on.w, s.on.h, s.place.x, s.place.y, turn};
      if (!lay(copier, *sky, s.place, under, true)) return false;
      picture_engine::Mix m;
      m.from = s.under;
      m.to = s.ink;
      m.ink = true;
      m.tone = tone;
      m.w = s.on.w;
      m.h = s.on.h;
      m.out = onto.pixels;
      m.out_size = size;
      m.out_w = panel.w;
      m.out_h = panel.h;
      m.x = s.on.x;
      m.y = s.on.y;
      glass::hold();
      const int error = picture_engine::mix(mixer, m);
      glass::release();
      if (error) return false;
    }
    return true;
  }
  static void main(void *arg) {
    auto &p = *static_cast<Painter *>(arg);
    const bool in_psram = psram_task::in_psram(p.task);
    for (;;) {
      xSemaphoreTake(p.go, portMAX_DELAY);
      if (p.over) break;
      const int64_t from = esp_timer_get_time();
      p.failed = !p.paint();
      p.last = uint32_t(esp_timer_get_time() - from);
      ++p.pictures;
      p.us += p.last;
      xSemaphoreGive(p.ready);
    }
    p.ended = true;
    psram_task::finish(in_psram);
  }
  int w = 0, h = 0;
  uint16_t *band = nullptr, *strip = nullptr;
  picture_engine::Client copier = nullptr, drawer = nullptr, mixer = nullptr;
  std::vector<Stamp> stamps;
  uint32_t tone = theme::scene::BRIGHT;
  bool kept = false, running = false;
  bool turn_of = false;
  std::atomic<bool> over{false}, ended{false};
  psram_task::Task task;
  SemaphoreHandle_t go = nullptr, ready = nullptr;
  weather_sky::Scene *sky = nullptr;
  const weather_sky::Clouds *air = nullptr;
  Rects skip;
};
#else
using Rects = std::vector<glass::Rect>;
struct Painter {
  static constexpr uint32_t pictures = 0, us = 0, last = 0;
  static constexpr bool failed = false;
  bool make(int, int) { return false; }
  void drop() {}
  bool idle() const { return true; }
  void settle() const {}
  void forget() {}
  bool keep(lv_obj_t *, lv_obj_t *) { return false; }
  bool start(weather_sky::Scene &, const weather_sky::Clouds &, const Rects &) { return false; }
  void into(const weather_sky::Scene &, const rgb565::Into &) const {}
};
#endif

}  // namespace sky_glass
