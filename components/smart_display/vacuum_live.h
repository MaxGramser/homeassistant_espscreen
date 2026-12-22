#pragma once
// What a screen knows of a robot beside its state (docs/VACUUM.md): that it was asked to start, and where it is on its
// map. Both are kept by entity, so every tile of a robot says the same and a tile that is made again goes on.
//
// A robot asked to start. Home Assistant answers at once, the robot leaves its dock first, and its integration asks it
// how it is twice a minute: a Roborock S8 said "cleaning" 29 seconds after the tap (2026-12-15), and for all that time
// the tile stood as if nothing had come through. So it says "Starting..." from the tap until the robot says anything
// else, Home Assistant refuses, or a minute passed. Of the module vacuum_card, so only on a board with 8 MB of flash or
// more: a lite screen keeps none of it and shows what Home Assistant says, as it did. Pure: tests/test_map_robot.cpp.
// The glass: web/wasm/test_vacuum_live.mjs; the app that tells the place: tests/test_vacuum_live.py.
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#include "roomy.h"
#include "sd_global.h"

namespace vacuum_live {
#ifdef SD_MOD_VACUUM_CARD
constexpr uint32_t GIVES_UP = 60000;
struct Start {
  std::string entity, from;
  uint32_t at;
};

SD_GLOBAL std::vector<Start> starts;

inline void forget(const std::string &entity) {
  for (size_t i = 0; i < starts.size();)
    if (starts[i].entity == entity) starts.erase(starts.begin() + i);
    else ++i;
}

// An action went out for a robot that says `state`.
inline void asked(const std::string &entity, const std::string &service, const std::string &state, uint32_t now) {
  if (service == "vacuum.locate" || service == "vacuum.set_fan_speed") return;
  forget(entity);
  if (service == "vacuum.start" || service == "vacuum.clean_area") starts.push_back({entity, state, now});
}

inline bool starting(const std::string &entity, const std::string &state) {
  for (const auto &s : starts)
    if (s.entity == entity) return s.from == state;
  return false;
}

// A report of the robot's state: anything but what it said at the tap ends the wait.
inline void said(const std::string &entity, const std::string &state) {
  if (!starts.empty() && !starting(entity, state)) forget(entity);
}

// The waits that took too long are over; their robots.
inline std::vector<std::string> expired(uint32_t now) {
  std::vector<std::string> out;
  for (const auto &s : starts)
    if (now - s.at > GIVES_UP) out.push_back(s.entity);
  for (const auto &e : out) forget(e);
  return out;
}

// Where a robot is, in ten-thousandths of its map's picture, with the places of this run.
using Spot = std::pair<uint16_t, uint16_t>;
constexpr Spot BLIND{0xFFFF, 0xFFFF};  // in a lane: how it came from the one before to the next nobody saw
constexpr size_t MOST = 1600;          // places of a run: more than an hour at one in three seconds
constexpr uint32_t STANDS = 12000;     // a robot that cleans and was nowhere else for this long
constexpr int ELSEWHERE = 60;          // parts of the picture: less is the measure's own noise
struct Place {
  std::string entity;
  Spot at;
  uint16_t ratio = 1000;  // the picture's width to its height, in thousandths
  uint16_t across = 0;    // how wide the robot is, in ten-thousandths of the picture's width; 0 is not known
  uint32_t run = 0;       // counts the runs: another number is another lane
  uint32_t moved = 0;     // when it was last somewhere else, 0: not yet in this run
  std::vector<Spot, roomy::Allocator<Spot>> lane;
  // The lane of the run as the robot's own map has it (message `robot` with `l`): cells of a grid over the picture, in
  // the order they came. It has what this screen did not see: from before it started, and round every corner.
  uint16_t columns = 0, rows = 0;
  std::vector<uint32_t, roomy::Allocator<uint32_t>> driven;
  std::vector<uint8_t, roomy::Allocator<uint8_t>> has;
};

SD_GLOBAL std::vector<Place> places;
inline const Place *place(const std::string &entity) {
  for (const auto &p : places)
    if (p.entity == entity) return &p;
  return nullptr;
}

// Further than a robot drives between two answers (four times its own width; 12 % of the map where that is not known):
// it was out of sight, as it is from its dock until its first answer, and where it drove meanwhile nobody knows.
inline bool far(const Place &p, Spot a, Spot b) {
  const float dx = float(a.first) - b.first, dy = (float(a.second) - b.second) * 1000 / p.ratio,
              most = p.across ? p.across * 4.0f : 1200;
  return dx * dx + dy * dy > most * most;
}

inline void lost(const std::string &entity) {
  for (size_t i = 0; i < places.size(); ++i)
    if (places[i].entity == entity) {
      places.erase(places.begin() + i);
      return;
    }
}

inline void found(const std::string &entity, uint16_t x, uint16_t y, uint16_t ratio, bool cleans, uint32_t now,
                  uint16_t across = 0) {
  Place *p = nullptr;
  for (auto &each : places)
    if (each.entity == entity) p = &each;
  if (!p) {
    if (places.size() >= 4) places.erase(places.begin());
    places.emplace_back();
    p = &places.back();
    p->entity = entity;
    p->moved = now | 1;
  } else if (std::abs(int(x) - p->at.first) + std::abs(int(y) - p->at.second) > ELSEWHERE) p->moved = now | 1;
  // From the lane's last place, not the robot's: one that came with its state alone is not in the lane.
  const bool blind = !p->lane.empty() && far(*p, p->lane.back(), {x, y});
  p->at = {x, y};
  p->ratio = ratio;
  p->across = std::min<uint16_t>(across, 2000);
  if (cleans && (p->lane.empty() || p->lane.back() != p->at) && p->lane.size() + blind < MOST) {
    if (blind) p->lane.push_back(BLIND);
    p->lane.push_back(p->at);
  }
}

// Cells of the lane: `again`, all of it from the start. False where the text is no lane.
inline bool drove(const std::string &entity, unsigned columns, unsigned rows, bool again, const std::string &text) {
  Place *p = nullptr;
  for (auto &each : places)
    if (each.entity == entity) p = &each;
  if (!p || !columns || !rows || columns > 1000 || rows > 1000 || columns * rows > 250000) return false;
  if (again || p->columns != columns || p->rows != rows) {
    p->columns = columns;
    p->rows = rows;
    p->driven.clear();
    p->has.assign((columns * rows + 7) / 8, 0);
    // What came in the last seconds is not in that map yet.
    if (p->lane.size() > 12) p->lane.erase(p->lane.begin(), p->lane.end() - 12);
    ++p->run;
  }
  uint32_t at = 0, value = 0;
  int shift = 0;
  bool there = false;
  for (const char c : text) {
    const int bits = int(uint8_t(c)) - 63;
    if (bits < 0 || bits > 63 || shift > 20) return false;
    value |= uint32_t(bits & 31) << shift;
    shift += 5;
    if (bits & 32) continue;
    if (at + value > columns * rows) return false;
    if (there)
      for (uint32_t i = at; i < at + value; ++i)
        if (!(p->has[i / 8] >> (i % 8) & 1)) {
          p->has[i / 8] |= 1 << (i % 8);
          p->driven.push_back(i);
        }
    at += value;
    value = 0;
    shift = 0;
    there = !there;
  }
  return shift == 0 && !there;
}

// A run begins: the floor is not clean yet.
inline void begins(const std::string &entity) {
  for (auto &p : places)
    if (p.entity == entity) {
      p.lane.clear();
      p.lane.push_back(p.at);
      p.driven.clear();
      p.has.assign(p.has.size(), 0);
      p.moved = 0;
      ++p.run;
    }
}

// It cleans, and where is not known: no place of this run came yet (a Roborock S8 refuses to say for its first twenty
// seconds), or none but the same one for a while. The map then shows that it works, where it was last seen.
inline bool waits(const std::string &entity, uint32_t now) {
  const auto *p = place(entity);
  return p && (!p->moved || now - p->moved > STANDS);
}
#else
inline void asked(const std::string &, const std::string &, const std::string &, uint32_t) {}
inline void forget(const std::string &) {}
inline void said(const std::string &, const std::string &) {}
inline void begins(const std::string &) {}
inline constexpr bool starting(const std::string &, const std::string &) { return false; }
#endif
}  // namespace vacuum_live
