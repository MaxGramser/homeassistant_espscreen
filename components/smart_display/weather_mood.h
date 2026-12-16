#pragma once
// Which sky a weather is (docs/SCENES.md): Home Assistant's condition and what is measured beside it, turned into the
// numbers weather_sky.h draws from.
//
// Home Assistant has fifteen conditions, so a drizzle and steady rain are both `rainy`, a flurry and a blizzard both
// `snowy`, and a hurricane is `exceptional`. What tells them apart are the numbers: the rain of this hour, the wind and its
// gusts, how much of the sky is covered, the UV index, the temperature. Any of them may be missing (Buienradar has no
// hourly rain, Open-Meteo no clouds): the condition then says it alone.
//
// Pure: no LVGL, no tile, no colours (Mix says how much of each of the theme's skies there is).
#include <algorithm>
#include <cmath>
#include <string>
#include "weather_sky.h"

namespace weather_mood {
// Measured: mm in an hour, %, metres a second (gusts counted), degrees it comes from, the UV index, degrees Celsius.
struct Air { float rain = NAN, cloud = NAN, wind = NAN, bearing = NAN, uv = NAN, heat = NAN; };
enum Light { DAY, DUSK, NIGHT };
enum Kind { FAIR, GREY, SNOW, STORM, DUST, KINDS };
struct Mood {
  weather_sky::Look look;       // its numbers; the colours are the caller's
  float part[KINDS] = {1};      // of each sky, together 1
};

inline Mood of(const std::string &s, const Air &air, int light, float moon_phase) {
  using rgb565::clamp01;
  using rgb565::smooth;
  Mood m;
  auto &l = m.look;
  auto is = [&](const char *name) { return s == name; };
  if (is("clear-night")) light = NIGHT;
  auto or_ = [](float v, float without) { return std::isfinite(v) ? v : without; };
  auto part = [&](Kind k, float much) { for (auto &p : m.part) p *= 1 - much; m.part[k] += much; };
  const bool clouds = std::isfinite(air.cloud);
  const float cloud = clamp01(or_(air.cloud, 50) / 100);

  // The wind: Beaufort 5 moves the branches, 9 is a storm.
  float wind = or_(air.wind, 3);
  if (is("windy") || is("windy-variant")) wind = std::max(wind, 11.0f);
  if (is("exceptional")) wind = std::max(wind, 15.0f);
  const float way = std::isfinite(air.bearing) && std::sin(air.bearing * rgb565::PI / 180) > 0.1f ? -1.0f : 1.0f;  // from the east goes left
  l.gale = smooth(8.5f, 21, wind);
  l.wind = way * (0.6f + 1.6f * smooth(2, 9, wind) + 3.2f * l.gale);
  l.lean = way * (0.05f + 0.10f * smooth(3, 9, wind) + 0.75f * l.gale);

  // Rain: under half a millimetre an hour drizzles, over ten is a cloudburst.
  auto rains = [&](float mm) {
    l.rain = std::clamp(std::log2(1 + mm) / std::log2(11.0f), 0.14f, 1.6f);
    l.mizzle = 1 - smooth(0.3f, 1.1f, mm);
    l.torrent = smooth(6, 14, mm);
  };
  const bool wet = std::isfinite(air.rain) && air.rain > 0.02f;

  if (is("sunny")) l.cover = clouds && cloud > 0.1f ? 0.08f + 0.5f * std::min(cloud, 0.4f) : 0;
  else if (is("clear-night")) l.cover = clouds && cloud > 0.1f ? 0.5f * std::min(cloud, 0.4f) : 0;
  else if (is("partlycloudy")) l.cover = clouds ? 0.30f + 0.34f * smooth(0.15f, 0.8f, cloud) : 0.45f;
  else if (is("cloudy")) { l.cover = 0.80f + 0.18f * smooth(0.6f, 1, clouds ? cloud : 0.9f); part(GREY, clouds ? 0.15f + 0.45f * smooth(0.75f, 1, cloud) : 0.45f); }
  else if (is("fog")) { l.cover = 0.8f; l.fog = 1; l.wind *= 0.6f; part(GREY, 0.4f); }
  else if (is("rainy") || is("pouring")) {
    rains(is("pouring") ? std::max(8.5f, or_(air.rain, 10)) : wet ? air.rain : 1.8f);
    l.cover = 0.94f + 0.06f * std::min(1.0f, l.rain);
    part(GREY, 0.7f + 0.3f * (1 - l.mizzle));
    if (clouds && cloud < 0.6f && !is("pouring")) { l.cover = 0.45f + 0.3f * cloud; part(FAIR, 0.6f); }  // the sun shines on it
    part(STORM, 0.55f * l.torrent);
  } else if (is("snowy") || is("snowy-rainy")) {
    l.cover = 1;
    const float mm = wet ? air.rain : 1.0f;
    l.snow = std::clamp(0.35f + 0.42f * std::log2(1 + mm), 0.4f, 1.4f);
    part(SNOW, 1);
    if (is("snowy-rainy")) { rains(std::max(0.8f, mm * 0.6f)); l.snow *= 0.6f; l.mizzle = 0; part(GREY, 0.45f); }
    if (l.gale > 0.3f) part(GREY, 0.25f);
  } else if (is("hail")) { l.cover = 1; l.hail = 1; rains(wet ? std::min(4.0f, air.rain) : 1.2f); l.mizzle = 0; part(GREY, 1); part(STORM, 0.5f); }
  else if (is("lightning") || is("lightning-rainy")) {
    l.cover = 1; l.storm = 1; part(STORM, 1);
    if (is("lightning-rainy") || wet) rains(std::max(wet ? air.rain : 6.0f, is("lightning-rainy") ? 2.5f : 0.3f));
    if (l.torrent > 0.5f) l.storm = 1.7f;  // hard rain brings more of it
  } else if (is("windy")) l.cover = clouds ? 0.15f + 0.4f * cloud : 0.32f;
  else if (is("windy-variant")) { l.cover = 0.78f; part(GREY, 0.35f); }
  else if (is("exceptional")) { l.cover = 0.75f; part(DUST, 1); }
  else l.cover = clouds ? cloud * 0.9f : 0.3f;  // a word of an integration's own

  if (l.rain + l.snow + l.hail < 0.02f) l.wisps = std::max(l.gale, is("windy") || is("windy-variant") ? 0.35f : 0.0f);

  // What shines on it. Little comes through a closed sky.
  const float open = 1 - smooth(0.55f, 0.85f, l.cover);
  if (light == NIGHT) {
    l.stars = open * m.part[FAIR];
    l.moon = open * m.part[FAIR]; l.phase = moon_phase;
    l.core = 0;
    l.shine = l.moon * 0.42f * (0.5f - 0.5f * std::cos(2 * rgb565::PI * moon_phase));
  } else {
    const float blaze = light == DAY && is("sunny") ? std::max(smooth(5, 8, or_(air.uv, 0)), smooth(25, 33, or_(air.heat, 0))) : 0;
    l.shine = open * (light == DUSK ? 0.8f : 1) * (1 - 0.35f * l.cover);
    l.rays = 0.30f + 0.70f * blaze;
    l.core = 1;
  }
  return m;
}

// How far the moon is from one new moon to the next, 0 to 1, at a moment (seconds since 1970): its month is 29.53 days,
// and it was new on 6 January 2000 at 18:14 UTC.
inline float moon_phase(int64_t epoch) {
  const double days = (epoch - 947182440) / 86400.0, months = days / 29.530588853;
  return float(months - std::floor(months));
}
}  // namespace weather_mood
