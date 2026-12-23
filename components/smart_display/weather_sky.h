#pragma once
// The sky outside as a card (the display Sky of a weather tile, module scene_tiles, docs/SCENES.md): clouds that drift,
// rain from a drizzle to a cloudburst, snow, hail that bounces, fog, a sun with its rays, a moon and stars, lightning,
// and a wind one can see. Which of it there is says weather_mood.h.
//
// What it knows: sizes in pixels, the colours of a sky and how much of everything there is in it. What it does not
// know: LVGL, an entity, the names of Home Assistant's conditions, the theme. Pure, so tests/test_weather_sky.cpp runs
// it on a PC.
//
// Nothing in a sky or a cloud is sharp, so both are worked out at a quarter of the size (an eighth on a large card) and
// drawn up from there with the dither of the glass. The shape of the clouds is worked out once, as a strip that meets
// itself at its ends (Clouds, one for every sky there is); a frame reads it at another place. What is sharp (drops,
// flakes, stars) is drawn over it, a few thousand pixels.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "rgb565.h"
#include "roomy.h"

namespace weather_sky {
using namespace rgb565;

struct Tone {
  float r = 0, g = 0, b = 0;
};

inline Tone tone(uint32_t c) { return {(c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f}; }
inline Tone mix(Tone a, Tone b, float k) {
  return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k};
}

// What is in the sky. Numbers alone, so one sky turns into another by going from each to each.
struct Look {
  Tone high, deep;  // the sky at its top and at its foot
  Tone shade, top;  // a cloud's underside and its lit side
  Tone mist;        // rain far away, and fog
  Tone sun;         // its light
  float cover = 0;  // how much of the sky the clouds take, 0 to 1
  float shine = 0;  // of the sun
  float stars = 0, rain = 0, snow = 0, fog = 0;
  float wind = 1;                // how fast the clouds go, and which way: above zero to the right
  float storm = 0;               // lightning
  float core = 1;                // 1 the sun's own disc, 0 a light without one (the moon, drawn by itself)
  float rays = 0;                // of the sun
  float moon = 0, phase = 0.5f;  // how clear it is, and how far it is from one new moon to the next
  float mizzle = 0;              // drops so fine that they hang more than they fall
  float torrent = 0;             // rain in sheets
  float hail = 0;
  float gale = 0;        // a storm, in what falls
  float wisps = 0;       // wind one can see where nothing falls
  float lean = 0.07f;    // how far what falls goes sideways for each pixel down
  float height = 0.24f;  // where the sun or the moon stands, from the top (0) to the foot (1)
};

constexpr int NUMBERS = sizeof(Look) / sizeof(float);
static_assert(NUMBERS * sizeof(float) == sizeof(Look));
inline Look between(const Look &a, const Look &b, float k) {
  float p[NUMBERS], q[NUMBERS];
  std::memcpy(p, &a, sizeof p);
  std::memcpy(q, &b, sizeof q);
  for (int i = 0; i < NUMBERS; ++i) p[i] += (q[i] - p[i]) * k;
  Look out;
  std::memcpy(static_cast<void *>(&out), p, sizeof p);
  return out;
}

inline bool same(const Look &a, const Look &b) { return !std::memcmp(&a, &b, sizeof(Look)); }

// A number of 0 to 1 that belongs to `i`.
inline float rnd(uint32_t i, uint32_t salt) {
  uint32_t n = i * 374761393u + salt * 668265263u;
  n = (n ^ n >> 13) * 1274126177u;
  return ((n ^ n >> 16) & 0xFFFFFF) / 16777216.0f;
}

inline float fract(float v) { return v - std::floor(v); }

// ---- the shape of the clouds
// Flat, torn clouds, as a real sky has them, not round puffs: broad masses say where a cloud is (large ones high on the
// card, smaller, flatter ones lower down towards the horizon), and noise pushed about by other noise and drawn out
// sideways gives it its shape, so no two edges are alike. Behind them a soft deck, which only a sky that is nearly
// covered shows. A byte a pixel: 0 is far from any cloud, 255 its thickest; how much of it is cloud says the sky's
// cover (Scene::compose), so one strip serves every sky. Its fine grain and its light from above are worked out there.
struct Clouds {
  static constexpr int W = 512, H = 96, AROUND = 6;  // AROUND: how many heaps wide it is until it meets itself
  static constexpr float ABOVE = 0.16f;              // it begins this far over the card's top: a heap is lit from there
  static constexpr float TALL = 0.72f;               // the card's heights in one heap's width, near enough on any card
  roomy::List<uint8_t> px;
  int rows = 0;
  bool whole() const { return rows == H; }
  static float noise(float x, float y, int around, uint32_t salt) {
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    float u = x - ix, v = y - iy;
    u = u * u * (3 - 2 * u);
    v = v * v * (3 - 2 * v);
    auto at = [&](int a, int b) {
      a %= around;
      if (a < 0) a += around;
      return rnd(uint32_t(a * 7919 + b * 104729 + 50021), salt);
    };
    const float p = at(ix, iy), q = at(ix + 1, iy), r = at(ix, iy + 1), s = at(ix + 1, iy + 1);
    return (p + (q - p) * u) * (1 - v) + (r + (s - r) * u) * v;
  }
  static float per(float v) { return 1.55f - 0.35f * v; }  // heaps on a card as wide as it is high
  // Where a cloud is, not its shape: a broad, low oval, its middle at x (in heaps) and y, `w` half its width in heaps,
  // `r` half its height in card heights, flatter below. `late`: how much cover it waits for.
  struct Mass {
    float x, y, w, r, late;
  };
  roomy::List<Mass> masses;
  roomy::List<float> work;  // how near a row's pixels are to a mass, while it is worked out
  // The fine grain of a cloud, as a tile that repeats: what a strip as coarse as this cannot hold. Its low byte how
  // much of a small puff is here (it wears the cloud's edge away where it lacks), its high byte how lit that leaves it
  // from above. Read at twice the strip's pixels, it moves with the clouds.
  static constexpr int FINE = 128, GRAIN = 8;     // GRAIN: the tile's rows worked out in one step
  static constexpr int STEPS = FINE / GRAIN + H;  // make(STEPS) makes all of it at once
  roomy::List<uint16_t> fine;
  int grain = 0;  // the tile's rows worked out so far
  // Cauliflower: the nearness to the closest of points scattered over the tile (Worley's cells, turned over so each
  // point is a small puff), at three sizes, the tile meeting itself at its edges. It is what wears a cloud's edge into
  // wisps (Horizon Zero Dawn's clouds: the large shape less a fine one, most where it is thin). Rows [from, from +
  // GRAIN), kept as how much of a puff is there, 0 to 65535, until all rows are there and `finish` turns them into what
  // is read.
  void grains(int from) {
    static constexpr float ALL = 1 + 0.55f + 0.55f * 0.55f;
    for (int y = from; y < from + GRAIN; ++y)
      for (int x = 0; x < FINE; ++x) {
        float here = 0, k = 1;
        for (int n = 0, cells = 6; n < 3; ++n, cells *= 2, k *= 0.55f) {
          const float size = float(FINE) / cells;
          const int cx = int(x / size), cy = int(y / size);
          float near = 1e9f;  // squared, in the tile's pixels
          for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
              const int gx = cx + i, gy = cy + j, wx = (gx % cells + cells) % cells, wy = (gy % cells + cells) % cells;
              const uint32_t at = uint32_t(wy * cells + wx);
              const float dx = x - (gx + rnd(at, 600 + n)) * size, dy = y - (gy + rnd(at, 610 + n)) * size;
              near = std::min(near, dx * dx + dy * dy);
            }
          here += k * (1 - std::min(1.0f, std::sqrt(near) / size));
        }
        fine[size_t(y) * FINE + x] = uint16_t(std::clamp(here / ALL, 0.0f, 1.0f) * 65535 + 0.5f);
      }
  }
  // Each spot's puff in the low byte, and in the high byte how lit the spot two rows above leaves it. From the last row
  // up, so the row above is still as it was; the first two rows look at the last two, which are kept aside first.
  void finish() {
    uint16_t last[2][FINE];
    for (int x = 0; x < FINE; ++x) {
      last[0][x] = fine[size_t(FINE - 2) * FINE + x];
      last[1][x] = fine[size_t(FINE - 1) * FINE + x];
    }
    for (int y = FINE - 1; y >= 0; --y)
      for (int x = 0; x < FINE; ++x) {
        const float here = fine[size_t(y) * FINE + x] / 65535.0f,
                    up = (y < 2 ? last[y][x] : fine[size_t(y - 2) * FINE + x]) / 65535.0f;
        const int puff = std::clamp(int(here * 1.6f * 255 - 40), 0, 255),
                  lit = std::clamp(int(128 + (here - up) * 900), 0, 255);
        fine[size_t(y) * FINE + x] = uint16_t(lit << 8 | puff);
      }
  }
  void lay() {
    masses.clear();
    // Rows of clouds: where their middles are, how wide and how high, and how many go round. Each a little off.
    const struct {
      float y, wide, high;
      int many;
    } bands[] = {{0.14f, 1.7f, 0.36f, 4}, {0.44f, 1.3f, 0.28f, 5}, {0.72f, 1.0f, 0.19f, 6}, {0.94f, 0.7f, 0.12f, 8}};
    uint32_t seed = 1;
    for (const auto &b : bands)
      for (int i = 0; i < b.many; ++i, ++seed)
        masses.push_back({(i + 0.1f + 0.8f * rnd(seed, 4)) * AROUND / b.many, b.y + 0.22f * (rnd(seed, 5) - 0.5f),
                          0.5f * b.wide * (0.6f + 0.8f * rnd(seed, 3)) * AROUND / b.many * b.many / 6.0f,
                          b.high * (0.7f + 0.6f * rnd(seed, 6)) * 0.5f, rnd(seed, 7)});
  }
  // `many` steps more of it, the fine tile's first: a screen works it out in pieces, between its frames. Where the
  // masses say cloud, its shape is noise pushed about by other noise (Quilez, "warp"), drawn out sideways as clouds are
  // by the wind.
  void make(int many) {
    if (px.empty()) {
      px.assign(size_t(W) * H, 0);
      work.assign(size_t(W), 0);
      fine.assign(size_t(FINE) * FINE, 0);
      lay();
    }
    for (; many > 0 && grain < FINE; --many, grain += GRAIN)
      if (grains(grain), grain + GRAIN == FINE) finish();
    float *best = work.data();
    for (; many > 0 && rows < H; --many, ++rows) {
      const float v = rows / float(H - 1) * (1 + ABOVE) - ABOVE;
      for (int i = 0; i < W; ++i) best[i] = -1;
      for (const auto &o : masses) {
        const float dy = (v - o.y) / (v > o.y ? o.r * 0.65f : o.r);
        if (std::fabs(dy) > 1.6f) continue;
        const float reach = o.w * std::sqrt(std::max(0.0f, 2.56f - dy * dy));
        const int from = int(std::floor((o.x - reach) * W / AROUND)), to = int(std::ceil((o.x + reach) * W / AROUND));
        for (int j = from; j <= to; ++j) {
          const float dx = (j * float(AROUND) / W - o.x) / o.w, g = 1 - std::sqrt(dx * dx + dy * dy) - o.late * 1.1f;
          const int i = j & (W - 1);
          const float h = std::clamp(0.5f + (g - best[i]) / 0.5f, 0.0f, 1.0f);
          best[i] = best[i] + (g - best[i]) * h + 0.25f * h * (1 - h);
        }
      }
      for (int i = 0; i < W; ++i) {
        const float x = i * float(AROUND) / W;
        const float wx = x + 0.50f * (noise(x * 1.5f, v * 3, int(AROUND * 1.5f), 700) - 0.5f);
        const float wy = v + 0.24f * (noise(x * 1.5f, v * 3 + 7, int(AROUND * 1.5f), 710) - 0.5f);
        float f = 0, k = 0.5f, all = 0;
        for (int n = 0, fx = 2; n < 4; ++n, fx *= 2, k *= 0.5f) {
          f += k * noise(wx * fx, wy * fx * 2.6f + n * 3.1f, AROUND * fx, 720 + n);
          all += k;
        }
        f /= all;
        const float deck = 0.16f + 0.22f * noise(x * 1.5f, v * 2.5f + 20, int(AROUND * 1.5f), 320) +
                           0.10f * noise(x * 4, v * 6, AROUND * 4, 330);
        const float d =
            std::max(0.50f + 0.30f * std::clamp(best[i], -1.0f, 1.0f) + (f - 0.5f) * 1.5f, deck + (f - 0.5f) * 0.4f);
        px[size_t(rows) * W + i] = uint8_t(std::clamp(d, 0.0f, 1.0f) * 255 + 0.5f);
      }
    }
  }
};

struct Spec {
  int w = 0, h = 0;
  uint32_t drop = 0, flake = 0, star = 0, spark = 0;  // `spark`: the glow round a lightning
  // Where the words stand, for the sky to be deeper there and the sun beside them: at the left, on one line of a low
  // card, in the middle of a whole glass, or nowhere.
  enum Words : uint8_t { LEFT, ROW, MIDDLE, NONE } words = LEFT;
  int each = 1;  // pixels of the glass one of this picture's becomes, where it is enlarged: what falls keeps its size
  int fine = 260000;  // pixels up to which every one is worked out; a larger card takes them two by two
  bool operator==(const Spec &o) const {
    return w == o.w && h == o.h && drop == o.drop && flake == o.flake && star == o.star && spark == o.spark &&
           words == o.words && each == o.each && fine == o.fine;
  }
};

struct Scene {
  enum Pace { STILL = 0, DRIFTS, FALLS };
  Spec spec;
  Look look, from, to;
  float turn = 1, takes = 1.2f;  // from one look to the next, and in how many seconds
  float drift = 0, fall = 0;     // how far the clouds went; seconds gone by
  float flash = 0, until = 2;    // the lightning's light now, and seconds to the next
  bool fresh = false;

  bool build(const Spec &s) {
    if (s.w < 8 || s.h < 8) return false;
    if (spec == s && !cells.empty()) return true;
    spec = s;
    shift = s.w * s.h > s.fine ? 3 : 2;
    cw = (s.w >> shift) + 2;
    ch = (s.h >> shift) + 2;
    unit = 1024 >> 2 * shift;
    base.assign(size_t(cw) * ch, {});
    cells.assign(size_t(cw) * ch, {});
    sun.assign(size_t(cw) * ch, {});
    shade.assign(cw, 0);
    spine.assign(ch, 0);
    arc.clear();
    const float w = float(s.w), h = float(s.h);
    size = std::min(h, w * 0.9f) * (s.words == Spec::MIDDLE ? 0.8f : 1);
    sx = w * (s.words == Spec::ROW ? 0.56f : s.words == Spec::MIDDLE ? 0.84f : 0.78f);
    sy = -1;
    stand();
    // White words stand at the left: the sky is a little deeper there.
    for (int x = 0; x < cw; ++x) {
      const float u = float(x << shift) / w;
      shade[x] = uint16_t(256 - (s.words == Spec::NONE     ? 0
                                 : s.words == Spec::MIDDLE ? 34 + 34 * (1 - smooth(0.10f, 0.50f, std::fabs(u - 0.5f)))
                                                           : 46 * (1 - smooth(0.05f, 0.75f, u))));
    }
    based = fresh = false;
    return true;
  }
  // Another sky, in `seconds` (0: at once). Another weather takes a second, another minute of the evening the whole
  // minute.
  static constexpr float WEATHER = 1.2f, MINUTE = 60;
  void show(const Look &next, float seconds) {
    if (same(next, to)) {
      if (seconds <= 0 && turn < 1) {
        look = to;
        turn = 1;
        based = fresh = false;
        stand();
      }
      return;
    }
    from = look;
    to = next;
    turn = seconds > 0 ? 0 : 1;
    takes = std::max(0.1f, seconds);
    if (seconds <= 0) look = next;
    based = fresh = false;
    stand();
  }
  Pace pace() const {
    if ((turn < 1 && takes < 5) || flash > 0.01f || look.rain > 0.02f || look.snow > 0.02f || look.hail > 0.02f ||
        look.wisps > 0.05f)
      return FALLS;
    return turn < 1 || look.cover > 0.02f || look.storm > 0 || look.stars > 0.02f || look.shine * look.rays > 0.02f
               ? DRIFTS
               : STILL;
  }
  void step(float dt) {
    if (turn < 1) {
      turn = std::min(1.0f, turn + dt / takes);
      look = turn < 1 ? between(from, to, takes < 5 ? smooth(0, 1, turn) : turn) : to;
      based = false;
      stand();
    }
    drift = std::fmod(drift - dt * 0.055f * look.wind, float(Clouds::AROUND));
    fall = std::fmod(fall + dt, 3600.0f);
    if (look.storm > 0.3f) {
      until -= dt;
      if (until <= 0) {
        ++strikes;
        struck = 0;
        until = (4 + 9 * rnd(strikes, 91)) / look.storm;
        lightning();
      }
    }
    if (struck < 3) struck += dt;
    // One lightning is a few strokes through the same air, each with a glow that stays a little.
    auto stroke = [&](float at) {
      const float k = struck - at;
      return k < 0 ? 0.0f : 0.72f * std::exp(-k * 14) + 0.28f * std::exp(-k * 4.5f);
    };
    flash = struck < 2 ? stroke(LEADER) + 0.75f * stroke(LEADER + 0.14f + 0.12f * rnd(strikes, 93)) +
                             (strikes & 1 ? 0.6f * stroke(0.55f + 0.2f * rnd(strikes, 94)) : 0)
                       : 0;
    fresh = false;
  }
  // The sky and its clouds at this moment, small.
  void compose(const Clouds &clouds) {
    if (!based) ground();
    fresh = true;
    const float r1 = 31.0f * unit, g1 = 63.0f * unit;
    const bool whole = clouds.whole(), any = look.cover > 0.01f && whole;
    const float wide = spec.w / float(spec.h), edge = 0.80f - 0.64f * look.cover;
    uint8_t thick[256];
    for (int i = 0; i < 256; ++i)
      thick[i] = uint8_t(std::pow(smooth(edge - 0.10f, edge + 0.34f, i / 255.0f), 1.6f) * 255);
    const int dark[3] = {int(look.shade.r * r1), int(look.shade.g * g1), int(look.shade.b * r1)};
    const int rise[3] = {int(look.top.r * r1) - dark[0], int(look.top.g * g1) - dark[1],
                         int(look.top.b * r1) - dark[2]};
    const int mist[3] = {int(look.mist.r * r1), int(look.mist.g * g1), int(look.mist.b * r1)};
    const int light = int(std::min(1.2f, flash) * 256);
    const bool shines = look.shine > 0.01f;
    if (shines) sunlight();
    const int sunny[3] = {int(look.sun.r * 256), int(look.sun.g * 256), int(look.sun.b * 256)};
    const bool sheets = whole && look.torrent > 0.02f, banks = whole && look.fog > 0.02f;
    for (int y = 0; y < ch; ++y) {
      const float v = float(y << shift) / spec.h;
      const Cell *under = &base[size_t(y) * cw];
      const Seen *seen = &sun[size_t(y) * cw];
      Cell *out = &cells[size_t(y) * cw];
      const int rain =
          int(256 * std::min(0.6f, look.rain * 0.24f + look.mizzle * 0.22f + look.snow * look.gale * 0.7f) *
              smooth(0.35f, 1, v));
      const int veil = int(256 * look.fog * (0.42f + 0.28f * std::min(1.0f, v)));
      // Where this row reads the strip, in 256ths of its pixels.
      const float per = Clouds::per(v), to_row = (Clouds::H - 1) / (1 + Clouds::ABOVE);
      const int row = int(std::clamp((v + Clouds::ABOVE) * to_row, 0.0f, Clouds::H - 1.01f) * 256),
                lift = int(0.09f * (1 - 0.6f * clamp01(v)) * to_row * 256);
      const int above = std::max(0, row - lift);
      const uint32_t step = uint32_t((1 << shift) / float(spec.h) * per * Clouds::W / Clouds::AROUND * 256);
      auto place = [&](float shifted) {
        return uint32_t(fract((-0.5f * wide * per + shifted) / Clouds::AROUND) * Clouds::W * 256);
      };
      uint32_t at = place(drift);
      const uint32_t beside = uint32_t(0.06f * Clouds::W / Clouds::AROUND * 256);
      // Sheets of rain go by slantwise, one behind the other; banks of fog slide past each other.
      uint32_t sheet = uint32_t(int32_t(fract(fall * 0.11f) * Clouds::W * 256)) * (look.lean < 0 ? 1u : uint32_t(-1)) -
                       uint32_t(int32_t(v * look.lean * 60 * 256));
      uint32_t bank = place(drift * 3 + 1.7f), other = place(-drift * 2 - fall * 0.02f);
      const int most = int(256 * (0.96f - 0.08f * v));
      // Far clouds, low over the horizon, take on the air in front of them.
      const int far = int(256 * 0.45f * smooth(0.45f, 1.05f, v));
      // The lightning's own light: widest where it comes out of the cloud, and down along its way.
      const int mid = light ? spine[y] : 0,
                spread = light ? int(65536 / (cw * (hidden ? 0.34f : 0.20f + 0.16f * (1 - v)))) : 0;
      const int fade = light ? int(256 * (hidden ? 1 - smooth(0.15f, 0.75f, std::fabs(v - 0.3f)) : 1 - 0.45f * v)) : 0;
      for (int x = 0; x < cw; ++x, at += step, sheet += step, bank += step / 2, other += step * 3 / 4) {
        int r = under[x].r, g = under[x].g, b = under[x].b, keep = shade[x];
        if (shines) {
          const Seen &o = seen[x];
          const int a = std::min(256, glow[o.far] + (ray[o.way] * reach[o.far] >> 8) + (o.lens * lens >> 8));
          if (a > 0) {
            keep += (256 - keep) * a >> 8;  // what shines is never dimmed for the words
            r += (int(r1) - r) * (a * sunny[0] >> 8) >> 8;
            g += (int(g1) - g) * (a * sunny[1] >> 8) >> 8;
            b += (int(r1) - b) * (a * sunny[2] >> 8) >> 8;
          }
        }
        int close = 0;
        if (light) {
          close = std::max(0, 256 - (std::abs(x - mid) * spread >> 8));
          close = close * close >> 8;
          close = close * fade >> 8;
        }
        if (any) {
          const int base = int(edge * 255);
          // The fine puffs, moving with the cloud: they wear its edge away into wisps and stand out a little in its
          // light.
          int puff, shine;
          fine(clouds, at + (at >> 1), row + (row >> 1), puff, shine);
          const int coarse = read(clouds, at, row);
          // How much the puffs take away: a lot where the cloud is thin, nothing in its middle (remap of the large
          // shape by the fine one, as Horizon Zero Dawn does).
          const int wear = (127 - puff) * (255 - std::min(255, std::max(0, coarse - base) * 3)) >> 8;
          const int d = std::clamp(coarse + 18 - (wear * 110 >> 8), 0, 255), a = thick[d] * most >> 8;
          if (a) {
            // How much cloud the light comes through on its way down to here: the strip read three times further up,
            // each counting only what stands above a line that rises the further it is (Quilez's clouds seen from
            // below). Deep in a heap that is a lot, at its crown nothing: a heap shades as one, not billow by billow.
            int through = std::max(0, d - base);
            for (int k = 1; k <= 3; ++k)
              through += std::max(0, read(clouds, at + beside * k, std::max(0, row - lift * k)) - base - 22 * k);
            // A crown, cloud with open sky just above it, catches the light full.
            const int crown = std::max(0, coarse - read(clouds, at + beside / 2, std::max(0, row - lift / 2)));
            // Counted against how much cloud there can be above the edge, and less of it in a sky that is covered: an
            // overcast is grey all over, not dark in its middle.
            const int deep = through * 256 / (4 * (256 - base)) * (256 - int(look.cover * look.cover * 140)) >> 8;
            int lit = std::clamp(160 - (deep * 300 >> 8) + (crown * 380 >> 8), 0, 255);
            lit = std::clamp(lit + (shine * (20 + lit / 4) >> 8), 0, 255);
            lit = lit * lit * (765 - 2 * lit) / 65025;
            int c[3];
            for (int i = 0; i < 3; ++i) c[i] = dark[i] + (rise[i] * lit >> 8);
            if (far) {
              c[0] += (r - c[0]) * far >> 8;
              c[1] += (g - c[1]) * far >> 8;
              c[2] += (b - c[2]) * far >> 8;
            }
            if (light) {
              const int f = light * close / 256 * (70 + lit) / 256;
              c[0] += int(0.72f * r1) * f >> 8;
              c[1] += int(0.76f * g1) * f >> 8;
              c[2] += int(0.95f * r1) * f >> 8;
            }
            r += (c[0] - r) * a >> 8;
            g += (c[1] - g) * a >> 8;
            b += (c[2] - b) * a >> 8;
          }
        }
        if (light) {
          const int f = light * (36 + close * 3 / 4) >> 8;
          r += int(0.30f * r1) * f >> 8;
          g += int(0.32f * g1) * f >> 8;
          b += int(0.46f * r1) * f >> 8;
        }
        int haze = rain;
        if (sheets) haze += int(look.torrent * 256) * std::max(0, read(clouds, sheet, 20 << 8) - 118) >> 8;
        if (banks)
          haze +=
              veil +
              (int(look.fog * 256) * ((read(clouds, bank, row) + read(clouds, other, above)) / 2 - 112) * 5 / 2 >> 8);
        if (haze > 0) {
          haze = std::min(haze, 240);
          r += (mist[0] - r) * haze >> 8;
          g += (mist[1] - g) * haze >> 8;
          b += (mist[2] - b) * haze >> 8;
        }
        out[x] = {uint16_t(std::clamp(r * keep >> 8, 0, int(r1))), uint16_t(std::clamp(g * keep >> 8, 0, int(g1))),
                  uint16_t(std::clamp(b * keep >> 8, 0, int(r1)))};
      }
    }
  }
  void paint(const Into &out) const {
    backdrop(out);
    sharp(out);
  }
  // The sky alone. On a whole glass it is worked out once for every two by two pixels: nothing in it is that small, and
  // these sums and the memory they go to are most of what a frame costs there.
  bool large() const { return shift > 2; }
  void backdrop(const Into &out) const {
    if (large()) doubled(out);
    else tones<1>(out);
  }
  void half(const Into &small) const { tones<2>(small); }
  // What is sharp, pixel by pixel over it: the moon, the stars, what falls.
  void sharp(const Into &out) const {
    if (look.stars > 0.02f) stars(out);
    if (look.moon > 0.02f) moon(out);
    if (look.storm > 0.3f && !hidden) bolt(out);
    if (look.wisps > 0.05f) wisps(out);
    if (look.rain > 0.02f) rain(out);
    if (look.hail > 0.02f) hail(out);
    if (look.snow > 0.02f) snow(out);
  }
  // The lightning strikes now, for a picture.
  void strike() {
    until = 0;
    shown = true;
  }

 private:
  // The sky itself, between its cells: every pixel of it, or with STEP 2 one for every two by two, as a picture of half
  // the size (`out` is in its own pixels then).
  template <int STEP>
  void tones(const Into &out) const {
    const int size = 1 << shift, mask = size - 1, first = out.x0 * STEP >> shift,
              many = ((out.x1 - 1) * STEP >> shift) - first + 2;
    // A row of cells as the rows of pixels pass it: red and blue in one sum, green in another, and what each adds a
    // row. The sums of two fields at once wrap and come back.
    struct Column {
      uint32_t rb, g, rb_step, g_step;
    };
    std::vector<Column> columns(many);
    int row_of = -1;
    for (int y = out.y0; y < out.y1; ++y) {
      const int at = y * STEP >> shift;
      if (at != row_of) {
        row_of = at;
        const Cell *a = &cells[size_t(at) * cw + first], *b = a + cw;
        const uint32_t fy = y * STEP & mask;
        for (int c = 0; c < many; ++c) {
          auto &k = columns[c];
          const uint32_t rb = uint32_t(a[c].r) << 16 | a[c].b;
          k.rb_step = (uint32_t(b[c].r) << 16 | b[c].b) - rb;
          k.g_step = uint32_t(b[c].g) - a[c].g;
          k.rb = (rb << shift) + k.rb_step * fy;
          k.g = (uint32_t(a[c].g) << shift) + k.g_step * fy;
          k.rb_step *= STEP;
          k.g_step *= STEP;
        }
      } else
        for (auto &k : columns) {
          k.rb += k.rb_step;
          k.g += k.g_step;
        }
      uint16_t *row = &out.at(out.x0, y);
      const uint32_t d[4] = {grain(y, 0), grain(y, 1), grain(y, 2), grain(y, 3)};
      const Column *k = columns.data();
      for (int x = out.x0; x < out.x1; ++k) {
        const uint32_t by = k[1].rb - k[0].rb, gby = k[1].g - k[0].g;
        const int in = x * STEP & mask, end = std::min(out.x1, (x * STEP | mask) / STEP + 1);
        uint32_t p = (k->rb << shift) + by * in, q = (k->g << shift) + gby * in;
        for (; x < end; ++x, p += by * STEP, q += gby * STEP) {
          const uint32_t n = d[x & 3], e = p + (n | n << 16);
          *row++ = uint16_t((e >> 26 & 31) << 11 | (q + n) >> 10 << 5 | (e >> 10 & 31));
        }
      }
    }
  }
  // The half picture at its full size, where no engine does that (module_scene_tiles.cpp).
  void doubled(const Into &out) const {
    std::vector<uint16_t> line(spec.w / 2 + 1);
    const int wide = out.x1 - out.x0;
    for (int y = out.y0; y < out.y1;) {
      const int at = y >> 1;
      half({line.data(), 0, 0, at, (spec.w + 1) / 2, at + 1});
      uint16_t *const row = &out.at(out.x0, y);
      for (int x = 0; x < wide; ++x) row[x] = line[(out.x0 + x) >> 1];
      if (++y < out.y1 && (y & 1)) {
        std::copy_n(row, wide, &out.at(out.x0, y));
        ++y;
      }
    }
  }
  struct Point {
    float x = 0, y = 0;
  };
  struct Cell {
    uint16_t r, g, b;
  };
  struct Seen {
    uint8_t far, way, lens;
  };
  roomy::List<Cell> base, cells;  // colours of 5, 6 and 5 bits, each in `unit` parts
  roomy::List<Seen> sun;
  std::vector<uint16_t> shade;
  int shift = 2, cw = 0, ch = 0, unit = 64;
  float size = 0, sx = 0, sy = 0;
  bool based = false;
  float struck = 9;
  uint32_t strikes = 0;
  // The lightning's way through the air: short pieces, `from` and `to` how far along they come, `twig` how far from its
  // trunk they are. A hidden one stays in the cloud and only lights it.
  struct Piece {
    float x1, y1, x2, y2, r, a1, a2, at;
    uint8_t twig;
  };
  roomy::List<Piece> arc;
  std::vector<int16_t> spine;  // of each row of cells, where the trunk crosses it
  bool hidden = false, shown = false;
  static constexpr float LEADER = 0.07f;  // seconds in which it finds its way down
  int glow[256], reach[256], ray[256], lens = 0;

  static uint32_t grain(int y, int x) { return (BAYER[y & 3][x & 3] * 2 + 1) * 32; }
  // The small billows where a cell is, one of the tile's pixels to one of the strip's, between its pixels: how far they
  // stand out and how lit they are, both about 0.
  static void fine(const Clouds &c, uint32_t at, int row, int &bump, int &shine) {
    constexpr int M = Clouds::FINE - 1;
    const int x = at >> 8 & M, fx = at & 255, y = row >> 8 & M, fy = row & 255, x2 = (x + 1) & M, y2 = (y + 1) & M;
    const uint16_t *p = &c.fine[size_t(y) * Clouds::FINE], *q = &c.fine[size_t(y2) * Clouds::FINE];
    auto mix = [&](int shift) {
      const int a = (p[x] >> shift & 255) * (256 - fx) + (p[x2] >> shift & 255) * fx,
                b = (q[x] >> shift & 255) * (256 - fx) + (q[x2] >> shift & 255) * fx;
      return (((a >> 8) * (256 - fy) + (b >> 8) * fy) >> 8) - 128;
    };
    bump = mix(0);
    shine = mix(8);
  }
  static int read(const Clouds &c, uint32_t at, int row) {
    const int x = at >> 8 & (Clouds::W - 1), fx = at & 255, y = row >> 8, fy = row & 255,
              x2 = (x + 1) & (Clouds::W - 1);
    const uint8_t *p = &c.px[size_t(y) * Clouds::W], *q = p + (y < Clouds::H - 1 ? Clouds::W : 0);
    const int a = p[x] * (256 - fx) + p[x2] * fx, b = q[x] * (256 - fx) + q[x2] * fx;
    return ((a >> 8) * (256 - fy) + (b >> 8) * fy) >> 8;
  }
  // The sun or the moon where it stands now. It moves slowly, so this is done again only for a whole pixel.
  void stand() {
    const float w = float(spec.w), h = float(spec.h),
                y = h * (look.height - (spec.words == Spec::ROW      ? 0.04f
                                        : spec.words == Spec::MIDDLE ? 0.09f
                                                                     : 0));
    if (cells.empty() || std::fabs(y - sy) < 1) return;
    sy = y;
    // Each cell's place seen from the sun: how far, which way round, and the faint rings its light leaves in the lens.
    const struct {
      float k, r, a;
    } rings[] = {{0.7f, 0.05f, 0.10f}, {1.15f, 0.10f, 0.06f}, {1.6f, 0.035f, 0.09f}};
    for (int y = 0; y < ch; ++y)
      for (int x = 0; x < cw; ++x) {
        const float px = float(x << shift), py = float(y << shift), dx = px - sx, dy = py - sy;
        float lens = 0;
        for (const auto &ring : rings) {
          const float mx = sx + (w * 0.36f - sx) * ring.k, my = sy + (h * 0.66f - sy) * ring.k;
          lens += ring.a * clamp01((ring.r * size - std::hypot(px - mx, py - my)) / (2 << shift) + 0.5f);
        }
        sun[size_t(y) * cw + x] = {uint8_t(std::min(255.0f, std::hypot(dx, dy) / size * 128)),
                                   uint8_t(int(std::lround(std::atan2(dy, dx) / (2 * PI) * 256)) & 255),
                                   uint8_t(lens * 256)};
      }
  }
  // What stands still behind it all.
  void ground() {
    based = true;
    const float h = float(spec.h), r1 = 31.0f * unit, g1 = 63.0f * unit;
    for (int y = 0; y < ch; ++y) {
      const Tone sky = mix(look.high, look.deep, std::pow(std::min(1.0f, (y << shift) / h), 0.9f));
      std::fill_n(&base[size_t(y) * cw], cw, Cell{uint16_t(sky.r * r1), uint16_t(sky.g * g1), uint16_t(sky.b * r1)});
    }
  }
  // The sun's light at this moment, by how far and by which way from it. It breathes, and its rays turn, some one way
  // and some the other, so no two moments are the same.
  void sunlight() {
    const float breath = 1 + 0.05f * std::sin(fall * 0.7f), s = look.shine * breath, big = 1 + 0.45f * look.rays;
    for (int i = 0; i < 256; ++i) {
      const float d = i / 128.0f, n = d / big;
      glow[i] =
          int(256 * std::min(1.0f, s * ((0.50f + 0.25f * look.rays) * std::exp(-n * 7) + 0.30f * std::exp(-n * 2.4f) +
                                        look.core * (1.6f * std::exp(-n * n * 210) + 0.35f * std::exp(-n * n * 40)))));
      reach[i] = int(256 * s * look.rays * look.core * smooth(0.02f, 0.16f, d) * std::exp(-d * 1.9f));
      const float a = i / 256.0f * 2 * PI, t = fall * 0.12f;
      const float k = std::sin(a * 5 + t) + std::sin(a * 9 - t * 1.6f + 1) + 0.8f * std::sin(a * 14 + t * 2.3f + 2);
      ray[i] = int(170 * std::pow(clamp01((k + 0.6f) / 3.2f), 1.6f));
    }
    lens = int(256 * s);
  }
  // A soft round spot.
  static void spot(const Into &out, float x, float y, float r, float soft, uint16_t color, float a) {
    const int x1 = std::max(out.x0, int(std::floor(x - r - soft))),
              x2 = std::min(out.x1, int(std::ceil(x + r + soft)) + 1);
    const int y1 = std::max(out.y0, int(std::floor(y - r - soft))),
              y2 = std::min(out.y1, int(std::ceil(y + r + soft)) + 1);
    for (int j = y1; j < y2; ++j)
      for (int i = x1; i < x2; ++i) {
        const float d = std::sqrt((i + 0.5f - x) * (i + 0.5f - x) + (j + 0.5f - y) * (j + 0.5f - y));
        const uint32_t k = uint32_t(clamp01((r - d) / soft + 0.5f) * a * 32 + 0.5f);
        if (k) out.at(i, j) = over(color, out.at(i, j), k);
      }
  }
  // A soft line, `a` and `b` its strength at its two ends.
  static void line(const Into &out, float x1, float y1, float x2, float y2, float r, float soft, uint16_t color,
                   float a, float b) {
    const float dx = x2 - x1, dy = y2 - y1, len = std::max(0.01f, dx * dx + dy * dy), far = r + soft;
    const int j1 = std::max(out.y0, int(std::floor(std::min(y1, y2) - far))),
              j2 = std::min(out.y1, int(std::ceil(std::max(y1, y2) + far)) + 1);
    const int i1 = std::max(out.x0, int(std::floor(std::min(x1, x2) - far))),
              i2 = std::min(out.x1, int(std::ceil(std::max(x1, x2) + far)) + 1);
    for (int j = j1; j < j2; ++j)
      for (int i = i1; i < i2; ++i) {
        const float px = i + 0.5f - x1, py = j + 0.5f - y1, t = clamp01((px * dx + py * dy) / len), qx = px - dx * t,
                    qy = py - dy * t, q = qx * qx + qy * qy;
        if (q > far * far) continue;
        const uint32_t k = uint32_t(clamp01((r - std::sqrt(q)) / soft + 0.5f) * (a + (b - a) * t) * 32 + 0.5f);
        if (k) out.at(i, j) = over(color, out.at(i, j), std::min<uint32_t>(k, 32));
      }
  }
  float fine() const { return std::clamp(std::min(spec.w, spec.h) * spec.each / 300.0f, 0.75f, 1.6f) / spec.each; }
  int room() const { return spec.w * spec.h * spec.each * spec.each; }
  void stars(const Into &out) const {
    const uint16_t white = pack(rgb(spec.star), 0, 0);
    const int many = std::clamp(room() / 800, 45, 240);
    const float clear = look.stars * look.stars * (1 - 0.9f * clamp01(look.cover * 1.2f));
    for (int i = 0; i < many; ++i) {
      const float y = std::pow(rnd(i, 2), 1.3f) * spec.h;
      if (y < out.y0 - 5 || y > out.y1 + 5 ||
          (look.moon > 0.02f && std::hypot(rnd(i, 1) * spec.w - sx, y - sy) < 0.095f * size))
        continue;  // none before the moon
      const float z = rnd(i, 5), twinkle = 1 - 0.5f * rnd(i, 6) * (1 + std::sin(fall * (1.2f + 2.4f * rnd(i, 7)) + i));
      spot(out, rnd(i, 1) * spec.w, y, (0.45f + 0.95f * z * z * z) * fine(), 1, white,
           clear * twinkle * (0.4f + 0.6f * z) * (1 - 0.6f * rnd(i, 2)));
    }
    // One falls now and then.
    const uint32_t n = uint32_t(fall / 11);
    const float p = (fall - n * 11.0f - 4 * rnd(n, 70)) / 0.8f;
    if (p > 0 && p < 1.3f && n) {
      const float x = spec.w * (0.25f + 0.6f * rnd(n, 71)), y = spec.h * (0.06f + 0.3f * rnd(n, 72)),
                  way = rnd(n, 73) < 0.5f ? -1 : 1, far = 0.45f * spec.h;
      const float head = far * std::min(1.0f, p), tail = far * clamp01(p - 0.3f);
      line(out, x + way * tail, y + tail * 0.45f, x + way * head, y + head * 0.45f, 0.5f * fine(), 1, white, 0,
           clear * (p < 1 ? 1 : (1.3f - p) / 0.3f));
    }
  }
  void moon(const Into &out) const {
    const uint16_t white = pack(rgb(spec.star), 0, 0);
    const float r = 0.085f * size, bend = std::cos(2 * PI * look.phase),
                clear = look.moon * (1 - 0.75f * clamp01(look.cover * 1.1f));
    const bool waning = look.phase > 0.5f;
    for (int j = std::max(out.y0, int(sy - r - 1)); j < std::min(out.y1, int(sy + r + 2)); ++j)
      for (int i = std::max(out.x0, int(sx - r - 1)); i < std::min(out.x1, int(sx + r + 2)); ++i) {
        const float u = (i + 0.5f - sx) / r, v = (j + 0.5f - sy) / r, in = clamp01((1 - std::hypot(u, v)) * r + 0.5f);
        if (in <= 0) continue;
        const float rim = bend * std::sqrt(std::max(0.0f, 1 - v * v)),
                    lit = clamp01(((waning ? -u : u) - rim) * r * 0.6f + 0.5f);
        const uint32_t k = uint32_t(32 * in * clear * (0.07f + 0.90f * lit) + 0.5f);
        if (k) out.at(i, j) = over(white, out.at(i, j), k);
      }
  }
  // A drop's line, down the glass. Wide ones are two pixels.
  static void streak(const Into &out, float x, float y, float len, float lean, float a, bool wide, uint16_t color) {
    const int y1 = std::max(out.y0, int(y)), y2 = std::min(out.y1, int(y + len));
    for (int j = y1; j < y2; ++j) {
      const float at = x + (j - y) * lean, part = at - std::floor(at),
                  k = a * (0.35f + 0.65f * (j - y) / len);  // brightest at its head
      const int c = int(std::floor(at));
      const uint32_t k1 = uint32_t(k * (1 - part) + 0.5f), k2 = uint32_t(k * (wide ? 1 : part) + 0.5f),
                     k3 = wide ? uint32_t(k * part + 0.5f) : 0;
      if (k1 && c >= out.x0 && c < out.x1) out.at(c, j) = over(color, out.at(c, j), k1);
      if (k2 && c + 1 >= out.x0 && c + 1 < out.x1) out.at(c + 1, j) = over(color, out.at(c + 1, j), k2);
      if (k3 && c + 2 >= out.x0 && c + 2 < out.x1) out.at(c + 2, j) = over(color, out.at(c + 2, j), k3);
    }
  }
  void rain(const Into &out) const {
    const uint16_t drop = pack(rgb(spec.drop), 0, 0);
    const float scale = fine(), w = float(spec.w), h = float(spec.h), fine_ = look.mizzle, lean = look.lean,
                side = std::fabs(lean) * h;
    const int many =
        int(std::clamp(room() / 420.0f, 70.0f, 340.0f) * std::min(1.5f, 0.35f + look.rain * 0.8f + fine_ * 0.5f));
    for (int i = 0; i < many; ++i) {
      const float z = rnd(i, 10) * rnd(i, 10), speed = (1.1f + 1.4f * z) * (1 - 0.62f * fine_ + 0.25f * look.torrent) *
                                                       165 * scale /
                                                       h;  // calm: a drop takes one to two seconds down a tile
      const float len = std::max(3.0f, (8 + 22 * z) * (1 - 0.72f * fine_ + 0.5f * look.torrent) * scale);
      const float y = fract(rnd(i, 12) + fall * speed) * (h + len * 2) - len;
      if (y + len < out.y0 || y > out.y1) continue;
      const float x = rnd(i, 13) * (w + side) - (lean > 0 ? side : 0) + y * lean;
      streak(out, x, y, len, lean, (0.20f + (0.42f - 0.2f * fine_) * z) * std::min(1.0f, 0.45f + look.rain) * 32,
             z > 0.55f && look.torrent > 0.4f, drop);
    }
    // Where it comes down hard it splashes off the card's foot.
    const float hard = smooth(0.45f, 1.1f, look.rain);
    const int rounds = int(std::clamp(w / 9, 14.0f, 70.0f) * hard);
    if (out.y1 < h - 24 * scale) return;
    for (int i = 0; i < rounds; ++i) {
      const float run = fall * (1.0f + 0.6f * rnd(i, 14)) + rnd(i, 15) * 9, p = fract(run);
      const uint32_t n = uint32_t(run) * 131 + i;
      const float x = rnd(n, 16) * w, up = (4 + 8 * rnd(n, 17)) * scale * (1 + 0.4f * look.torrent);
      for (int way = -1; way <= 1; way += 2)
        spot(out, x + way * p * up * 0.8f + p * lean * 10, h - 1 - 4 * p * (1 - p) * up, 0.8f * scale, 1, drop,
             0.9f * (1 - p));
    }
  }
  // Grains of ice: straight down, and up again off the card's foot.
  void hail(const Into &out) const {
    const uint16_t ice = pack(rgb(spec.flake), 0, 0);
    const float scale = fine(), w = float(spec.w), h = float(spec.h);
    const int many = int(std::clamp(w * h / 1500, 26.0f, 110.0f) * look.hail);
    for (int i = 0; i < many; ++i) {
      const float z = rnd(i, 40), run = fall * (0.6f + 0.3f * z) * std::clamp(300 / h, 0.7f, 2.0f) + rnd(i, 41) * 7,
                  p = fract(run);
      const uint32_t n = uint32_t(run) * 97 + i;
      const float land = rnd(n, 42) * w, r = (1.1f + 1.5f * z) * scale;
      if (p < 0.6f) {
        const float y = p / 0.6f * (h + 12) - 12, x = land - (h - y) * look.lean;
        if (y > out.y0 - 24 && y < out.y1 + 24)
          line(out, x - 7 * look.lean * scale, y - 7 * scale, x, y, r * 0.8f, 1, ice, 0, 0.8f);
        continue;
      }
      const float q = (p - 0.6f) / 0.4f, hop = (14 + 26 * rnd(n, 43)) * scale;
      spot(out, land + (rnd(n, 44) - 0.5f) * 40 * q * scale, h - r - 4 * q * (1 - q) * hop, r, 1, ice,
           0.9f * (1 - q * q));
    }
  }
  void snow(const Into &out) const {
    const uint16_t flake = pack(rgb(spec.flake), 0, 0);
    const float scale = fine(), lean = look.gale * look.lean, w = float(spec.w), h = float(spec.h),
                side = std::fabs(lean) * h;
    const int many = int(std::clamp(room() / 480, 70, 260) * std::min(1.3f, look.snow) * (1 + 0.5f * look.gale));
    for (int i = 0; i < many; ++i) {
      const float z = std::pow(rnd(i, 30), 2.6f), big = (1.2f + 4.4f * z) * scale;
      const float y =
          fract(rnd(i, 32) + fall * (0.14f + 0.22f * z + 0.05f * rnd(i, 35)) * (1 + 2.6f * look.gale)) * (h + 20) - 10;
      if (y < out.y0 - 16 || y > out.y1 + 16) continue;
      const float x = rnd(i, 33) * (w + side) - (lean > 0 ? side : 0) + y * lean +
                      std::sin(fall * (0.5f + 0.5f * rnd(i, 36)) + i) * (5 + 14 * z) * scale;
      spot(out, x, y, big * 0.62f, 1.0f + big * 0.5f, flake, (0.95f - 0.45f * z) * std::min(1.0f, look.snow * 1.4f));
    }
  }
  // Wind one can see: long pale lines that swing by.
  void wisps(const Into &out) const {
    const uint16_t pale = pack(rgb(spec.drop), 0, 0);
    const float scale = fine(), w = float(spec.w), h = float(spec.h);
    const int many = 3 + int(6 * look.wisps);
    for (int i = 0; i < many; ++i) {
      const float run =
          fall * (0.34f + 0.3f * rnd(i, 50)) * (0.6f + 0.7f * look.wisps) * std::clamp(420 / w, 0.6f, 1.6f) +
          rnd(i, 51) * 5;
      const uint32_t n = uint32_t(run) * 61 + i;
      const float len = w * (0.3f + 0.3f * rnd(n, 52)), head = fract(run) * (w + len),
                  y0 = h * (0.12f + 0.78f * rnd(n, 53)), swing = h * (0.02f + 0.05f * rnd(n, 54));
      if (y0 + swing < out.y0 - 8 || y0 - swing > out.y1 + 8) continue;
      for (int k = std::max(0, int(head - len)); k < std::min(spec.w, int(head)); ++k) {
        const int x = look.wind < 0 ? spec.w - 1 - k : k;
        if (x < out.x0 || x >= out.x1) continue;
        const float s = (head - k) / len, y = y0 + swing * std::sin(k / w * 7 + rnd(n, 55) * 6),
                    a = std::sin(PI * s) * (0.10f + 0.14f * look.wisps) * 32,
                    r = (0.8f + 1.6f * std::sin(PI * s)) * scale;
        const int c = int(std::floor(y - r));
        for (int j = std::max(out.y0, c); j < std::min(out.y1, c + int(2 * r) + 2); ++j) {
          const uint32_t q = uint32_t(a * clamp01((r + 0.5f - std::fabs(j + 0.5f - y)) / r) + 0.5f);
          if (q) out.at(x, j) = over(pale, out.at(x, j), q);
        }
      }
    }
  }
  // A way from here to there as lightning goes: every half of it steps aside, and the halves of that half again.
  void way(float x1, float y1, float x2, float y2, int halves, float r, float a1, float a2, float at, float took,
           int twig, uint32_t seed) {
    constexpr int MOST = 64;
    float px[MOST + 1], py[MOST + 1];
    const int parts = 1 << halves;
    px[0] = x1;
    py[0] = y1;
    px[parts] = x2;
    py[parts] = y2;
    float aside = std::hypot(x2 - x1, y2 - y1) * 0.20f;
    for (int half = parts / 2, n = 0; half; half /= 2, aside *= 0.56f)
      for (int i = half; i < parts; i += 2 * half, ++n) {
        const float dx = px[i + half] - px[i - half], dy = py[i + half] - py[i - half],
                    len = std::max(0.01f, std::hypot(dx, dy)), k = (rnd(seed + n, 101) * 2 - 1) * aside;
        px[i] = (px[i - half] + px[i + half]) / 2 - dy / len * k;
        py[i] = (py[i - half] + py[i + half]) / 2 + dx / len * k;
      }
    for (int i = 0; i < parts; ++i) {
      const float p = float(i) / parts, q = float(i + 1) / parts;
      arc.push_back({px[i], py[i], px[i + 1], py[i + 1], r * (1 - 0.55f * p), a1 + (a2 - a1) * p, a1 + (a2 - a1) * q,
                     at + took * p, uint8_t(twig)});
      // A twig leaves it here: on down, aside, shorter the further it is from the trunk, and gone at its end.
      if (twig > 1 || i < parts / 10 || i > parts * 9 / 10 || rnd(seed + i, 102) > (twig ? 0.16f : 0.17f)) continue;
      const float left = std::hypot(x2 - px[i], y2 - py[i]),
                  far = (twig ? 0.30f + 0.35f * rnd(seed + i, 103) : 0.22f + 0.38f * rnd(seed + i, 103)) * left;
      const float turn = (rnd(seed + i, 104) < 0.5f ? -1 : 1) * (0.35f + 0.65f * rnd(seed + i, 105)),
                  to = std::atan2(y2 - y1, x2 - x1) + turn;
      if (far > 8)
        way(px[i], py[i], px[i] + std::cos(to) * far, py[i] + std::sin(to) * far, std::max(2, halves - 1), r * 0.62f,
            (a1 + (a2 - a1) * p) * 0.85f, 0, at + took * p, took * 0.5f, twig + 1, seed * 31 + i * 7 + 1);
    }
  }
  void lightning() {
    arc.clear();
    hidden = !shown && rnd(strikes, 95) < 0.38f;
    shown = false;
    const float w = float(spec.w), h = float(spec.h), x = w * (0.22f + 0.60f * rnd(strikes, 92)),
                foot = std::clamp(x + w * 0.8f * (rnd(strikes, 96) - 0.5f), w * 0.08f, w * 0.94f);
    spine.assign(ch, int16_t(int(x) >> shift));
    if (hidden) return;
    way(x, -0.03f * h, foot, h * 1.03f, h > 160 ? 6 : 5, 1.15f * fine(), 0.35f, 1, 0, 1, 0, strikes * 977 + 13);
    for (const auto &p : arc)
      if (!p.twig)
        for (int y = std::max(0, int(std::min(p.y1, p.y2)) >> shift);
             y <= std::min(ch - 1, int(std::max(p.y1, p.y2)) >> shift); ++y)
          spine[y] = int16_t(int(p.x2) >> shift);
    // Its glow follows it without its corners.
    for (int turn = 0; turn < 2; ++turn)
      for (int y = 0, sum = spine[0] * 5; y < ch; ++y) {
        sum += spine[std::min(ch - 1, y + 2)] - sum / 5;
        spine[y] = int16_t(sum / 5);
      }
  }
  void bolt(const Into &out) const {
    const uint16_t white = pack(rgb(spec.star), 0, 0), violet = pack(rgb(spec.spark), 0, 0);
    // It finds its way down faintly, then all of it is light at once; its twigs go out first.
    const bool leads = struck < LEADER;
    const float way = struck / LEADER, all = leads ? 0.35f : std::min(1.0f, flash * 1.5f),
                twigs = leads ? 0.35f : all * (1 - smooth(LEADER + 0.08f, LEADER + 0.26f, struck)),
                wide = 3.2f * fine();
    if (all < 0.04f) return;
    for (int pass = 0; pass < 2; ++pass)
      for (const auto &p : arc) {
        const float a = p.twig ? twigs : all;
        if (a < 0.04f || (leads && p.at > way)) continue;
        if (std::max(p.y1, p.y2) + 3 * wide < out.y0 || std::min(p.y1, p.y2) - 3 * wide > out.y1) continue;
        if (pass)
          line(out, p.x1, p.y1, p.x2, p.y2, p.r * (leads ? 0.5f : 0.55f + 0.45f * a), 1.1f, white, a * p.a1, a * p.a2);
        else if (p.twig < 2)
          line(out, p.x1, p.y1, p.x2, p.y2, p.r, p.twig ? wide : 2 * wide, violet, a * p.a1 * 0.16f, a * p.a2 * 0.16f);
      }
  }
};
}  // namespace weather_sky
