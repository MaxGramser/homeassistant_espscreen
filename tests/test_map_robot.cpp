// A robot on its own map (map_robot.h) and what a screen keeps of it (vacuum_live.h).
#define SD_MOD_VACUUM_CARD
#include "components/smart_display/map_robot.h"
#include "components/smart_display/vacuum_live.h"
#include <cassert>
#include <cstdio>

constexpr float DT = 1 / 30.0f;
int main() {
  using robot_floor::length; using robot_floor::sub;
  map_robot::Map m;
  assert(m.size(420, 160, 1.97f, 11) && !m.size(420, 160, 1.97f, 11) && m.size(420, 164, 1.97f, 11));
  // The picture is fitted in the middle of its room, as the app draws it.
  assert(std::fabs(m.pw / m.ph - 1.97f) < 0.01f && std::fabs(m.px * 2 + m.pw - 420) < 0.01f && m.py >= 0);
  // The first place is where it stands; a new one is driven to in the time between two, at one pace, and then it waits.
  m.report(0.7f, 0.1f);
  const auto first = m.robot.at;
  assert(length(sub(first, m.place(0.7f, 0.1f))) < 0.01f);
  for (int i = 0; i < 90; ++i) m.step(DT, true, false, true);
  m.report(0.4f, 0.2f);
  float most = 0;
  int steps = 0;
  while (length(sub(m.robot.at, m.place(0.4f, 0.2f))) > 0.05f) {
    const auto was = m.robot.at;
    m.step(DT, true, false, true);
    most = std::max(most, length(sub(m.robot.at, was)));
    assert(++steps < 200);
  }
  assert(steps > 80 && steps < 110);                                            // about three seconds
  assert(most < length(sub(m.place(0.4f, 0.2f), first)) / steps * 1.2f);        // evenly
  for (int i = 0; i < 60; ++i) m.step(DT, true, false, true);
  assert(length(sub(m.robot.at, m.place(0.4f, 0.2f))) < 0.05f);                 // nothing is guessed past it
  // It left a lane, and a tile made again draws the same one from its places.
  auto sum = [](const map_robot::Map &x) { long n = 0; for (auto v : x.lane) n += v > 127; return n; };
  map_robot::Map again;
  again.size(420, 164, 1.97f, 11);
  again.wipe(again.place(0.7f, 0.1f), again.place(0.4f, 0.2f));
  assert(sum(m) > 500 && std::labs(sum(m) - sum(again)) < sum(m) / 10);
  // It cleans and no place comes: small rounds where it was last seen, calmly, without a lane; a place that does come is
  // driven to from where the round had it, and one that stops stands exactly there again.
  const auto seen_at = m.place(0.4f, 0.2f);
  const auto lane = m.lane;
  float out = 0, step = 0, turned = 0;
  for (int i = 0; i < 240; ++i) {
    const auto was = m.robot.at;
    const float head = m.robot.head;
    m.step(DT, true, false, true, true);
    out = std::max(out, length(sub(m.robot.at, seen_at)));
    step = std::max(step, length(sub(m.robot.at, was)));
    turned += std::fabs(robot_floor::wrap(m.robot.head - head));
  }
  assert(out > m.robot.r * 0.5f && out < m.robot.r * 0.7f && step < m.robot.r * 0.06f && turned > 8);
  assert(m.lane == lane);
  const auto round = m.robot.at;
  m.report(0.5f, 0.3f);
  m.step(DT, true, false, true, false);
  assert(length(sub(m.robot.at, round)) < 3 && m.rounds == 0);
  for (int i = 0; i < 300; ++i) m.step(DT, true, false, true);
  assert(length(sub(m.robot.at, m.place(0.5f, 0.3f))) < 0.05f);
  for (int i = 0; i < 60; ++i) m.step(DT, true, false, true, true);
  for (int i = 0; i < 90; ++i) m.step(DT, false, false, false);
  assert(length(sub(m.robot.at, m.place(0.5f, 0.3f))) < 0.05f);
  // Where its size in the picture is known, it and its lane are as large as in the house, and a finger's width at least.
  map_robot::Map real;
  assert(real.size(1000, 600, 1.6f, 11, 0.034f, 40) && std::fabs(real.robot.r - real.pw * 0.017f) < 0.01f && real.wide < real.robot.r && real.wide > real.robot.r * 0.8f);
  assert(real.size(200, 120, 1.6f, 11, 0.034f, 40) && real.robot.r == 11 && real.wide < 4);
  assert(real.size(1000, 600, 1.6f, 11, 0.2f, 40) && real.robot.r == 40 && !real.size(1000, 600, 1.6f, 11, 0.2f, 40));
  // Out of sight from here to there: it is there soon, and no lane says how it came.
  map_robot::Map leap;
  leap.size(420, 160, 1.97f, 11);
  leap.report(0.7f, 0.1f);
  for (int i = 0; i < 300; ++i) leap.step(DT, true, false, true);
  const auto stood = leap.lane;
  leap.report(0.1f, 0.8f, true);
  for (int i = 0; i < 26; ++i) leap.step(DT, true, false, true);
  assert(leap.lane == stood);
  for (int i = 0; i < 10; ++i) leap.step(DT, true, false, true);
  assert(length(sub(leap.robot.at, leap.place(0.1f, 0.8f))) < 0.05f && leap.lane != stood);
  // A dab is the round of the lane at a whole pixel, and stays on the map.
  map_robot::Map dabs;
  dabs.size(420, 160, 1.97f, 11, 0.06f, 40);
  dabs.dab({100.5f, 80.5f}); dabs.dab({0, 0}); dabs.dab({419, 159}); dabs.dab({-50, 900});
  assert(dabs.lane[80 * 420 + 100] == 255 && dabs.lane[80 * 420 + 100 + int(dabs.wide) + 2] == 0 && dabs.lane[0] == 255 && dabs.lane[159 * 420 + 419] > 200);
  // At rest with its light out it needs no clock.
  for (int i = 0; i < 60; ++i) m.step(DT, false, false, false);
  assert(!m.moving(false, false) && m.moving(true, false) && m.moving(false, true));

  // ---- asked to start ----
  namespace vl = vacuum_live;
  vl::asked("vacuum.a", "vacuum.start", "docked", 1000);
  assert(vl::starting("vacuum.a", "docked") && !vl::starting("vacuum.b", "docked"));
  vl::said("vacuum.a", "docked");                     // the same word again is no answer
  assert(vl::starting("vacuum.a", "docked"));
  vl::asked("vacuum.a", "vacuum.locate", "docked", 1500);
  assert(vl::starting("vacuum.a", "docked"));
  vl::said("vacuum.a", "cleaning");
  assert(!vl::starting("vacuum.a", "cleaning") && !vl::starting("vacuum.a", "docked"));
  vl::asked("vacuum.a", "vacuum.clean_area", "paused", 2000);
  vl::asked("vacuum.a", "vacuum.return_to_base", "paused", 3000);  // called back
  assert(!vl::starting("vacuum.a", "paused"));
  vl::asked("vacuum.a", "vacuum.start", "docked", 5000);
  assert(vl::expired(5000 + vl::GIVES_UP).empty());
  assert(vl::expired(5001 + vl::GIVES_UP).size() == 1 && !vl::starting("vacuum.a", "docked"));
  // ---- its places ----
  assert(!vl::place("vacuum.a"));
  vl::found("vacuum.a", 7000, 900, 1970, false, 1000);
  assert(!vl::waits("vacuum.a", 2000) && !vl::waits("vacuum.b", 2000));
  vl::begins("vacuum.a");
  assert(vl::waits("vacuum.a", 2000));                                        // cleaning, and no place of this run yet
  vl::found("vacuum.a", 7010, 905, 1970, true, 2500);
  assert(vl::waits("vacuum.a", 2500));                                        // the same spot, by its own measure
  vl::found("vacuum.a", 7000, 900, 1970, true, 2600);
  for (int i = 1; i < 5; ++i) vl::found("vacuum.a", 7000 - i * 100, 900, 1970, true, 3000);
  assert(!vl::waits("vacuum.a", 4000) && !vl::waits("vacuum.a", 3000 + vl::STANDS) && vl::waits("vacuum.a", 3100 + vl::STANDS));
  assert(vl::place("vacuum.a")->lane.size() == 7 && vl::place("vacuum.a")->run == 1);   // a place said twice counts once
  vl::begins("vacuum.a");
  assert(vl::place("vacuum.a")->lane.size() == 1 && vl::place("vacuum.a")->run == 2);
  for (int i = 0; i < 4000; ++i) vl::found("vacuum.a", i, i, 1970, true, 5000);
  assert(vl::place("vacuum.a")->lane.size() == vl::MOST);
  vl::lost("vacuum.a");
  assert(!vl::place("vacuum.a"));
  // Four of its own widths are more than it drives between two answers.
  vl::found("vacuum.a", 7000, 900, 1970, false, 1000, 340);
  vl::begins("vacuum.a");
  vl::found("vacuum.a", 5500, 900, 1970, true, 50000, 340);
  vl::found("vacuum.a", 4500, 900, 1970, true, 52000, 340);
  const auto &gap = vl::place("vacuum.a")->lane;
  assert(gap.size() == 4 && gap[1] == vl::BLIND && gap[2].first == 5500 && gap[3].first == 4500);
  // A screen that started again halfway: the place that came with its state is no part of the lane, and the next lies near it.
  vl::begins("vacuum.a");
  vl::found("vacuum.a", 9000, 6000, 1970, false, 60000, 340);
  vl::found("vacuum.a", 9100, 6000, 1970, true, 62000, 340);
  assert(gap.size() == 3 && gap[1] == vl::BLIND && gap[2].first == 9100);
  vl::lost("vacuum.a");
  // ---- the whole lane, as the app writes it (vacuum_live.written of 3, 4, 5, 100, 2000, 2001) ----
  assert(!vl::drove("vacuum.b", 206, 110, true, "BB"));                        // a robot whose place is not known
  vl::found("vacuum.b", 5000, 5000, 1970, true, 1000, 340);
  const auto run = vl::place("vacuum.b")->run;
  assert(vl::drove("vacuum.b", 206, 110, true, "BB}A@jz@A"));
  const auto &all = vl::place("vacuum.b")->driven;
  assert(all.size() == 6 && all[0] == 3 && all[2] == 5 && all[3] == 100 && all[5] == 2001 && vl::place("vacuum.b")->run == run + 1);
  assert(vl::drove("vacuum.b", 206, 110, false, "BB}A@jz@A") && all.size() == 6 && vl::place("vacuum.b")->run == run + 1);   // said twice is there once
  assert(!vl::drove("vacuum.b", 206, 110, false, "~~~~~~~~") && !vl::drove("vacuum.b", 206, 110, false, "B") && !vl::drove("vacuum.b", 0, 110, true, "BB"));
  assert(!vl::drove("vacuum.b", 10, 10, true, "BB}A@jz@A"));                      // past its grid
  vl::drove("vacuum.b", 206, 110, true, "BB}A@jz@A");
  vl::begins("vacuum.b");
  assert(all.empty());
  // ---- its waves ----
  using map_robot::wave;
  assert(wave(0.5f, 0, 12) == 0 && wave(map_robot::REACH + 1, 0, 12) == 0);    // none on its body, none past its reach
  float near = 0, far = 0;                                                       // a wave grows from its body and fades as it goes
  for (float t = 0; t < map_robot::WAVE; t += 0.01f) { near = std::max(near, wave(1.4f, t, 12)); far = std::max(far, wave(map_robot::REACH - 0.1f, t, 12)); }
  assert(near > 0.6f && far > 0 && far < near * 0.2f);
  assert(std::fabs(wave(2, 0.7f, 12) - wave(2, 0.7f + map_robot::WAVE, 12)) < 1e-4f);  // and comes again
  puts("map robot: driven between two reports, never past the last, its lane, its start, its places and its waves");
}
