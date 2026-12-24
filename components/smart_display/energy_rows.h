#pragma once
// The energy card of a lite screen (a board with 4 MB of flash, docs/MODULES.md): the same moment of Home Assistant's
// live power view as the flow card of module energy_flow, as rows. The sun, the grid, the house and the battery, each a
// row with its icon in its colour, its word and its power, and an arrow for the way it goes where it can go both ways
// (the grid at the left of the house and the battery below it, as the flow card places them: power taken from the grid
// runs right, power sent back left; the battery charges down and gives up). The house's devices follow while there is
// room. A row with a sensor behind it opens that sensor's card, as a circle does.
//
// Pure arithmetic over energy_card.h's data, faces and words, free of LVGL, so tests/test_energy_rows.cpp checks it on
// a PC; energy_view.cpp paints the texts it plans. The flow's own planner (energy_card::build) is not compiled in.
#include "energy_card.h"

#include <algorithm>
#include <string>
#include <vector>

namespace energy_rows {
namespace ec = energy_card;

struct Row {
  uint32_t icon = 0, arrow = 0;  // the arrow: 0 where the power has one way only
  ec::Paint paint = ec::Paint::INK;
  std::string name, value, entity;
  int y = 0, h = 0;  // where it stands on the card, once planned
};

struct Plan {
  ec::Scene scene;        // texts only
  std::vector<Row> rows;  // what stands, top down, for a tap
};

// The rows of the moment, in the order the card shows them: the sources and the house, then the devices.
inline std::vector<Row> rows_of(const ec::Data &d, const ec::Words &wd) {
  std::vector<Row> out;
  if (d.solar)
    out.push_back({ec::ICON_SOLAR, 0, ec::Paint::SOLAR, wd.solar, ec::power(d.solar_w, wd.decimal), d.solar_entity});
  if (d.grid) {
    const bool back = d.to_grid > d.from_grid;
    const float w = back ? d.to_grid : d.from_grid;
    out.push_back({ec::ICON_GRID, w > 0 ? (back ? ec::ARROW_LEFT : ec::ARROW_RIGHT) : 0u,
                   back ? ec::Paint::GRID_OUT : ec::Paint::GRID_IN, wd.grid, ec::power(w, wd.decimal), d.grid_entity});
  }
  out.push_back({ec::ICON_HOME, 0, ec::Paint::INK, wd.home, ec::power(d.home, wd.decimal), ""});
  if (d.battery) {
    const bool charging = d.to_battery > d.from_battery;
    const float w = charging ? d.to_battery : d.from_battery;
    std::string name = wd.battery;
    if (d.soc >= 0) name += " " + std::to_string(d.soc) + wd.percent;
    out.push_back({ec::battery_glyph(d.soc), w > 0 ? (charging ? ec::ARROW_DOWN : ec::ARROW_UP) : 0u,
                   charging ? ec::Paint::BATTERY_IN : ec::Paint::BATTERY_OUT, name, ec::power(w, wd.decimal),
                   d.battery_entity});
  }
  const ec::Paint devices[] = {ec::Paint::DEVICE0, ec::Paint::DEVICE1, ec::Paint::DEVICE2, ec::Paint::DEVICE3};
  for (size_t i = 0; i < d.devices.size(); ++i) {
    const auto &dv = d.devices[i];
    out.push_back({dv.icon ? dv.icon : ec::ICON_FLASH, 0, dv.rest ? ec::Paint::REST : devices[i % 4], dv.name,
                   ec::power(dv.w, wd.decimal), dv.entity});
  }
  if (d.rest > 0) out.push_back({ec::ICON_OTHER, 0, ec::Paint::REST, wd.other, ec::power(d.rest, wd.decimal), ""});
  return out;
}

// `s` cut to `w` in face `f`, an ellipsis where it was cut (never inside a UTF-8 character).
inline std::string fit(const ec::Measure &m, ec::Face f, const std::string &s, int w) {
  if (w <= 0) return "";
  if (m.width(f, s) <= w) return s;
  std::string out = s;
  while (!out.empty()) {
    do out.pop_back();
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80);
    if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0xC0) out.pop_back();
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (m.width(f, out + "…") <= w) return out + "…";
  }
  return "";
}

// The card's rows in `w` x `h`: the largest text face of CONTROL and SMALL whose rows all fit, the icons a step
// smaller where the small text is taken. The sources and the house stand first; when even they do not fit, the house
// keeps its row and the sources before it as many as fit. Devices follow while there is room.
inline Plan plan(const ec::Data &d, const ec::Measure &m, int w, int h, const ec::Words &wd) {
  Plan out;
  std::vector<Row> all = rows_of(d, wd);
  // The sources and the house: the rows up to and including the battery after the house.
  size_t sources = 0;
  for (size_t i = 0; i < all.size(); ++i)
    if (all[i].paint == ec::Paint::SOLAR || all[i].paint == ec::Paint::GRID_IN || all[i].paint == ec::Paint::GRID_OUT ||
        all[i].icon == ec::ICON_HOME || all[i].paint == ec::Paint::BATTERY_IN || all[i].paint == ec::Paint::BATTERY_OUT)
      sources = i + 1;
  ec::Face text = ec::CONTROL, icon = ec::ICON_MINI;
  auto row_h = [&](ec::Face t, ec::Face i) { return std::max(m.line[t], m.line[i]); };
  auto gap = [&](ec::Face t) { return std::max(1, m.line[t] / 4); };
  auto fits = [&](ec::Face t, ec::Face i, size_t n) { return int(n) * (row_h(t, i) + gap(t)) - gap(t) <= h; };
  if (!m.line[ec::CONTROL] || !fits(ec::CONTROL, ec::ICON_MINI, sources)) {
    text = ec::SMALL;
    icon = m.line[ec::ICON_WATCH] ? ec::ICON_WATCH : ec::ICON_MINI;
  }
  const int rh = row_h(text, icon), g = gap(text);
  size_t room = size_t(std::max(1, (h + g) / std::max(1, rh + g)));
  std::vector<Row> shown;
  if (room >= sources) {
    shown.assign(all.begin(), all.begin() + std::min(all.size(), room));
  } else {
    // The house first of what stays, then the sources before it in their order.
    for (size_t i = 0; i < sources && shown.size() + 1 < room; ++i)
      if (all[i].icon != ec::ICON_HOME) shown.push_back(all[i]);
    for (auto &r : all)
      if (r.icon == ec::ICON_HOME) {
        shown.push_back(r);
        break;
      }
  }
  const int total = int(shown.size()) * (rh + g) - g, y0 = std::max(0, (h - total) / 2);
  const int iw = m.line[icon], pad = std::max(2, m.line[text] / 3);
  // Names give way first: without the room for a few letters of a name beside the widest value, the icons say it.
  int widest = 0, arrows = 0;
  for (auto &r : shown) {
    widest = std::max(widest, m.width(text, r.value));
    if (r.arrow) arrows = m.line[icon];
  }
  const int name_x = iw + pad, name_w = w - name_x - widest - arrows - pad;
  const bool names = name_w >= m.width(text, std::string(4, 'n'));
  for (size_t i = 0; i < shown.size(); ++i) {
    Row &r = shown[i];
    r.y = y0 + int(i) * (rh + g);
    r.h = rh;
    const int ty = r.y + (rh - m.line[text]) / 2, iy = r.y + (rh - m.line[icon]) / 2;
    out.scene.texts.push_back({ec::utf8(r.icon), icon, 0, iy, iw, true, r.paint});
    if (names)
      out.scene.texts.push_back({fit(m, text, r.name, name_w), text, name_x, ty, name_w, false, ec::Paint::INK});
    const int vw = m.width(text, r.value), vx = std::max(name_x, w - vw);
    out.scene.texts.push_back({r.value, text, vx, ty, w - vx, false, ec::Paint::INK});
    if (r.arrow)
      out.scene.texts.push_back(
          {ec::utf8(r.arrow), icon, vx - pad / 2 - m.line[icon], iy, m.line[icon], true, r.paint});
  }
  out.scene.ok = true;
  out.rows = std::move(shown);
  return out;
}

// The row under (x, y), with a sensor behind it; nullptr elsewhere. A finger's room above and below a thin row.
inline const Row *hit(const Plan &p, int y, int touch) {
  const Row *best = nullptr;
  int dist = touch;
  for (auto &r : p.rows) {
    if (r.entity.empty()) continue;
    const int mid = r.y + r.h / 2, off = std::abs(y - mid) - r.h / 2;
    if (off <= 0) return &r;
    if (off < dist / 2) {
      dist = off * 2;
      best = &r;
    }
  }
  return best;
}

}  // namespace energy_rows
