// The sky of a weather tile (weather_sky.h, weather_mood.h): what Home Assistant's words and numbers become, every sky in
// its picture, and what moves.
#include "components/smart_display/weather_mood.h"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace weather_sky;
using weather_mood::Air;
using weather_mood::of;

static const char *WORDS[] = {"sunny", "clear-night", "partlycloudy", "cloudy", "fog", "rainy", "pouring", "snowy", "snowy-rainy", "hail",
                              "lightning", "lightning-rainy", "windy", "windy-variant", "exceptional", "a word of its own"};
static std::vector<uint16_t> paint(const Scene &s, int w, int h, int strip) {
  std::vector<uint16_t> px(size_t(w) * (h + 2), 0xABCD);
  for (int y = 0; y < h; y += strip) {
    rgb565::Into out;
    out.pixels = px.data() + size_t(y + 1) * w; out.stride = w; out.y0 = y; out.x1 = w; out.y1 = std::min(h, y + strip);
    s.paint(out);
  }
  for (int i = 0; i < w; ++i) assert(px[i] == 0xABCD && px[px.size() - 1 - i] == 0xABCD);
  return px;
}
static Air rain(float mm) { Air a; a.rain = mm; return a; }
static Air wind(float ms, float from = 270) { Air a; a.wind = ms; a.bearing = from; return a; }

int main() {
  // The clouds meet themselves at their ends, and come out the same in pieces.
  Clouds clouds, pieces;
  clouds.make(Clouds::H);
  while (!pieces.whole()) pieces.make(7);
  assert(clouds.px == pieces.px);
  for (int y = 0; y < Clouds::H; ++y) assert(std::abs(clouds.px[y * Clouds::W] - clouds.px[y * Clouds::W + Clouds::W - 1]) < 40);

  // One word of Home Assistant, several weathers.
  const auto drizzle = of("rainy", rain(0.2f), 0, 0).look, shower = of("rainy", rain(2), 0, 0).look, burst = of("rainy", rain(15), 0, 0).look;
  assert(drizzle.mizzle > 0.9f && shower.mizzle < 0.1f && drizzle.rain < shower.rain && shower.rain < burst.rain);
  assert(shower.torrent == 0 && burst.torrent > 0.9f && of("pouring", {}, 0, 0).look.torrent > 0.3f);
  assert(of("rainy", {}, 0, 0).look.rain > 0.2f && of("rainy", rain(0), 0, 0).look.rain > 0.2f);  // without a number the word says it
  assert(of("snowy", rain(4), 0, 0).look.snow > of("snowy", rain(0.2f), 0, 0).look.snow);
  const auto storm = of("rainy", wind(22), 0, 0).look, calm = of("rainy", wind(2), 0, 0).look;
  assert(storm.gale > 0.9f && calm.gale == 0 && storm.lean > 0.5f && calm.lean < 0.1f && storm.wisps == 0 && of("windy", {}, 0, 0).look.wisps > 0.3f);
  assert(of("rainy", wind(22, 90), 0, 0).look.lean < -0.5f && of("rainy", wind(22, 90), 0, 0).look.wind < 0);  // from the east
  Air hot; hot.uv = 9;
  assert(of("sunny", hot, 0, 0).look.rays > 0.95f && of("sunny", {}, 0, 0).look.rays < 0.4f);
  Air sun; sun.cloud = 35; sun.rain = 2;
  assert(of("rainy", sun, 0, 0).look.shine > 0.3f && of("rainy", rain(2), 0, 0).look.shine == 0);  // the sun shines on a shower
  assert(of("lightning", {}, 0, 0).look.storm >= 1 && of("lightning", {}, 0, 0).look.rain == 0 && of("lightning-rainy", {}, 0, 0).look.rain > 0.3f);
  const auto night = of("clear-night", {}, 0, 0.5f).look;
  assert(night.stars == 1 && night.moon == 1 && night.core == 0 && night.shine > 0.3f && of("cloudy", {}, 2, 0.5f).look.stars == 0);
  // 25 December 2015 had a full moon, 11 December 2015 a new one.
  assert(std::fabs(weather_mood::moon_phase(1451042000) - 0.5f) < 0.03f);
  const float fresh = weather_mood::moon_phase(1449829800);
  assert(fresh < 0.03f || fresh > 0.97f);

  // Every one of them, by day, at dusk and at night, with the numbers at their ends, on every size: inside its picture, and
  // the same in strips as whole.
  for (auto [w, h] : {std::pair{60, 40}, {216, 128}, {448, 100}, {200, 420}, {1240, 720}}) {
    Scene s;
    assert(s.build({w, h, 0xDBE8F7, 0xFFFFFF, 0xF0F5FF, h == 100}));
    for (const char *word : WORDS) for (int light = 0; light < 3; ++light) for (const Air &a : {Air{}, Air{90, 100, 60, 90, 14, 45}, Air{0, 0, 0, 0, 0, -30}}) {
      if (w > 1000 && light) continue;
      const auto m = of(word, a, light, 0.2f);
      float all = 0;
      for (float p : m.part) { assert(p >= 0); all += p; }
      assert(std::fabs(all - 1) < 1e-4f);
      s.show(m.look, false);
      s.strike();
      s.step(0.04f);
      s.compose(clouds);
      assert(paint(s, w, h, h) == paint(s, w, h, 23));
      s.step(3.7f);
    }
  }
  // One weather turns into the next, and a still one costs nothing.
  Scene s;
  s.build({200, 120, 0xDBE8F7, 0xFFFFFF, 0xF0F5FF, false});
  s.show(of("rainy", {}, 0, 0).look, false);
  assert(s.pace() == Scene::FALLS);
  s.show(of("cloudy", {}, 0, 0).look, true);
  s.step(0.6f);
  assert(s.look.rain > 0.02f && s.look.rain < s.from.rain);
  s.step(0.7f);
  assert(s.look.rain == 0 && s.pace() == Scene::DRIFTS);
  Look plain;
  s.show(plain, false);
  assert(s.pace() == Scene::STILL);
  puts("weather sky: ok");
}
