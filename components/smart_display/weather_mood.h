#pragma once
// Which sky a weather is (docs/SCENES.md): Home Assistant's condition and what is measured beside it, turned into the
// numbers weather_sky.h draws from.
//
// Home Assistant has fifteen conditions, so a drizzle and steady rain are both `rainy`, a flurry and a blizzard both
// `snowy`, and a hurricane is `exceptional`. What tells them apart are the numbers: the rain of this hour, the wind and
// its gusts, how much of the sky is covered, the UV index, the temperature. Any of them may be missing (Buienradar has
// no hourly rain, Open-Meteo no clouds): the condition then says it alone.
//
// Pure: no LVGL, no tile, no colours (Mix says how much of each of the theme's skies there is).
#include <algorithm>
#include <cmath>
#include <string>
#include "weather_sky.h"

namespace weather_mood {
// Measured: mm in an hour, %, metres a second (gusts counted), degrees it comes from, the UV index, degrees Celsius.
struct Air {
  float rain = NAN, cloud = NAN, wind = NAN, bearing = NAN, uv = NAN, heat = NAN;
  bool operator==(const Air &o) const {
    auto one = [](float a, float b) {
      return a == b || (std::isnan(a) && std::isnan(b));
    };  // not said is the same as not said
    return one(rain, o.rain) && one(cloud, o.cloud) && one(wind, o.wind) && one(bearing, o.bearing) && one(uv, o.uv) &&
           one(heat, o.heat);
  }
};

enum Light { DAY, DUSK, NIGHT, LIGHTS };
enum Kind { FAIR, GREY, SNOW, STORM, DUST, KINDS };
// The light of a moment: how much of each of the three there is, together 1, and where what shines stands. The sun goes
// down past the picture's foot and only then does the moon come up.
struct Hour {
  float part[LIGHTS] = {1};
  float height = PLACE;  // of the sun or the moon, from the picture's top (0) to its foot (1)
  bool moon = false;     // which of the two it is
  float up = 1;          // how clear it is there
  static constexpr float PLACE = 0.24f;
};

constexpr float TWILIGHT = 40;  // minutes: the evening begins this long before sunset and is night this long after it
// `past`: minutes since the sun went down, below zero while it is up (in the morning: minutes until it comes up).
inline Hour hour(float past) {
  using rgb565::smooth;
  Hour o;
  const float dusk = smooth(-TWILIGHT, -4, past), night = smooth(2, TWILIGHT, past);
  o.part[DAY] = 1 - dusk;
  o.part[DUSK] = dusk - night;
  o.part[NIGHT] = night;
  o.moon = past > 9;
  if (o.moon) {
    o.up = smooth(12, TWILIGHT, past);
    o.height = Hour::PLACE + 0.36f * (1 - smooth(9, TWILIGHT, past));
  } else {
    const float low = std::clamp((past + TWILIGHT) / (TWILIGHT + 6), 0.0f, 1.0f);
    o.height = Hour::PLACE + 0.92f * low * low * (1.6f - 0.6f * low);
    o.up = 1 - smooth(2, 8, past);
  }
  return o;
}

// The same from a moment of the day and today's sunrise and sunset, all in minutes; without them seven and eight
// o'clock.
inline Hour hour(float minute, int rise, int set) {
  if (rise < 0 || set < 0 || rise >= set) {
    rise = 7 * 60;
    set = 20 * 60;
  }
  return hour(minute < (rise + set) / 2.0f ? rise - minute : minute - set);
}

struct Mood {
  weather_sky::Look look;   // its numbers; the colours are the caller's
  float part[KINDS] = {1};  // of each sky, together 1
  Hour hour;                // and the light it is seen in
};

inline Mood of(const std::string &s, const Air &air, Hour hour, float moon_phase) {
  using rgb565::clamp01;
  using rgb565::smooth;
  Mood m;
  auto &l = m.look;
  auto is = [&](const char *name) { return s == name; };
  if (is("clear-night") && hour.part[DAY] > 0.99f) hour = weather_mood::hour(TWILIGHT);  // a sky of elsewhere
  auto or_ = [](float v, float without) { return std::isfinite(v) ? v : without; };
  auto part = [&](Kind k, float much) {
    for (auto &p : m.part) p *= 1 - much;
    m.part[k] += much;
  };
  const bool clouds = std::isfinite(air.cloud);
  const float cloud = clamp01(or_(air.cloud, 50) / 100);

  // The wind: Beaufort 5 moves the branches, 9 is a storm.
  float wind = or_(air.wind, 3);
  if (is("windy") || is("windy-variant")) wind = std::max(wind, 11.0f);
  if (is("exceptional")) wind = std::max(wind, 15.0f);
  const float way = std::isfinite(air.bearing) && std::sin(air.bearing * rgb565::PI / 180) > 0.1f
                        ? -1.0f
                        : 1.0f;  // from the east goes left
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
  else if (is("cloudy")) {
    l.cover = 0.80f + 0.18f * smooth(0.6f, 1, clouds ? cloud : 0.9f);
    part(GREY, clouds ? 0.15f + 0.45f * smooth(0.75f, 1, cloud) : 0.45f);
  } else if (is("fog")) {
    l.cover = 0.8f;
    l.fog = 1;
    l.wind *= 0.6f;
    part(GREY, 0.4f);
  } else if (is("rainy") || is("pouring")) {
    rains(is("pouring") ? std::max(8.5f, or_(air.rain, 10)) : wet ? air.rain : 1.8f);
    l.cover = 0.94f + 0.06f * std::min(1.0f, l.rain);
    part(GREY, 0.7f + 0.3f * (1 - l.mizzle));
    if (clouds && cloud < 0.6f && !is("pouring")) {
      l.cover = 0.45f + 0.3f * cloud;
      part(FAIR, 0.6f);
    }  // the sun shines on it
    part(STORM, 0.55f * l.torrent);
  } else if (is("snowy") || is("snowy-rainy")) {
    l.cover = 1;
    const float mm = wet ? air.rain : 1.0f;
    l.snow = std::clamp(0.35f + 0.42f * std::log2(1 + mm), 0.4f, 1.4f);
    part(SNOW, 1);
    if (is("snowy-rainy")) {
      rains(std::max(0.8f, mm * 0.6f));
      l.snow *= 0.6f;
      l.mizzle = 0;
      part(GREY, 0.45f);
    }
    if (l.gale > 0.3f) part(GREY, 0.25f);
  } else if (is("hail")) {
    l.cover = 1;
    l.hail = 1;
    rains(wet ? std::min(4.0f, air.rain) : 1.2f);
    l.mizzle = 0;
    part(GREY, 1);
    part(STORM, 0.5f);
  } else if (is("lightning") || is("lightning-rainy")) {
    l.cover = 1;
    l.storm = 1;
    part(STORM, 1);
    if (is("lightning-rainy") || wet) rains(std::max(wet ? air.rain : 6.0f, is("lightning-rainy") ? 2.5f : 0.3f));
    if (l.torrent > 0.5f) l.storm = 1.7f;  // hard rain brings more of it
  } else if (is("windy")) l.cover = clouds ? 0.15f + 0.4f * cloud : 0.32f;
  else if (is("windy-variant")) {
    l.cover = 0.78f;
    part(GREY, 0.35f);
  } else if (is("exceptional")) {
    l.cover = 0.75f;
    part(DUST, 1);
  } else l.cover = clouds ? cloud * 0.9f : 0.3f;  // a word of an integration's own

  if (l.rain + l.snow + l.hail < 0.02f) l.wisps = std::max(l.gale, is("windy") || is("windy-variant") ? 0.35f : 0.0f);

  // What shines on it. Little comes through a closed sky.
  const float open = 1 - smooth(0.55f, 0.85f, l.cover), night = hour.part[NIGHT];
  l.phase = moon_phase;  // by day too, so the moon comes up in its own shape
  l.height = hour.height;
  l.stars = open * m.part[FAIR] * night * night;
  if (hour.moon) {
    l.moon = open * m.part[FAIR] * hour.up;
    l.core = 0;
    l.shine = l.moon * 0.42f * (0.5f - 0.5f * std::cos(2 * rgb565::PI * moon_phase));
  } else {
    const float blaze =
        hour.part[DAY] * (is("sunny") ? std::max(smooth(5, 8, or_(air.uv, 0)), smooth(25, 33, or_(air.heat, 0))) : 0);
    l.shine = open * hour.up * (1 - 0.2f * hour.part[DUSK]) * (1 - 0.35f * l.cover);
    l.rays = 0.30f + 0.70f * blaze;
    l.core = 1;
  }
  m.hour = hour;
  return m;
}

// How far the moon is from one new moon to the next, 0 to 1, at a moment (seconds since 1970): its month is 29.53 days,
// and it was new on 6 January 2000 at 18:14 UTC.
inline float moon_phase(int64_t epoch) {
  const double days = (epoch - 947182440) / 86400.0, months = days / 29.530588853;
  return float(std::lround((months - std::floor(months)) * 64) % 64) /
         64;  // in steps of half a day: no new sky each minute
}
}  // namespace weather_mood
