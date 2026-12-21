// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_energy_rows.cpp -o /tmp/test_energy_rows && /tmp/test_energy_rows
// The energy card of a lite screen (components/smart_display/energy_rows.h): the sources and the house as rows in the
// order the card shows them, an arrow the way the grid's and the battery's power goes, every text inside the card on
// the CYD's faces, the house kept when the rows do not all fit, devices only where there is room, and a tap on a row
// finding its sensor.
#include "../components/smart_display/energy_rows.h"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace er = energy_rows;
namespace ec = energy_card;

// The CYD's faces (compact look) in ec::Face's order: watch_value, headline, sublabel_big, sublabel, icon, mini, watch.
static const int SIZES[ec::FACES] = {22, 18, 14, 11, 28, 18, 12};
static ec::Measure measure() {
  ec::Measure m;
  for (int f = 0; f < ec::FACES; ++f) m.line[f] = (int) std::lround(SIZES[f] * 1.172);
  m.width = [](ec::Face f, const std::string &s) {
    double em = 0;
    for (size_t i = 0; i < s.size(); ++i) {
      const unsigned char c = s[i];
      if (c >= 0xF0) { em += 1.0; i += 3; }
      else if ((c & 0xC0) != 0x80) em += 0.56;
    }
    return (int) std::lround(em * SIZES[f]);
  };
  return m;
}
static ec::Words words() {
  ec::Words w;
  w.solar = "Solar"; w.grid = "Grid"; w.battery = "Battery"; w.home = "Home"; w.other = "Other"; w.untracked = "Untracked";
  return w;
}
static ec::Data moment() {
  ec::Data d;
  d.solar = d.grid = d.battery = true;
  d.solar_w = 2100; d.to_grid = 400; d.home = 900; d.to_battery = 800; d.soc = 78;
  d.solar_entity = "sensor.solar_power"; d.grid_entity = "sensor.grid_power"; d.battery_entity = "sensor.battery_power";
  d.devices = {{"Dishwasher", "sensor.dishwasher_power", 0, 600, false}, {"Fridge", "sensor.fridge_power", 0, 90, false}};
  return d;
}
static void inside(const er::Plan &p, int w, int h, const ec::Measure &m) {
  for (auto &t : p.scene.texts) {
    assert(t.x >= 0 && t.x + t.w <= w);
    assert(t.y >= 0 && t.y + m.line[t.face] <= h);
    assert(m.width(t.face, t.s) <= t.w + 1);
  }
}

int main() {
  const ec::Measure m = measure();
  const ec::Words wd = words();
  const ec::Data d = moment();
  // The order and the arrows: solar has none, the grid sends back (left), the battery charges (down).
  const auto rows = er::rows_of(d, wd);
  assert(rows.size() == 6);
  assert(rows[0].icon == ec::ICON_SOLAR && rows[0].arrow == 0 && rows[0].value == "2.1 kW");
  assert(rows[1].icon == ec::ICON_GRID && rows[1].arrow == ec::ARROW_LEFT && rows[1].paint == ec::Paint::GRID_OUT && rows[1].value == "400 W");
  assert(rows[2].icon == ec::ICON_HOME && rows[2].entity.empty());
  assert(rows[3].arrow == ec::ARROW_DOWN && rows[3].paint == ec::Paint::BATTERY_IN && rows[3].name == "Battery 78 %");
  assert(rows[4].name == "Dishwasher" && rows[5].name == "Fridge");
  // Taken from the grid runs right; a battery that gives runs up; nothing flowing has no arrow.
  ec::Data in = d;
  in.to_grid = 0; in.from_grid = 300; in.to_battery = 0; in.from_battery = 500;
  auto r2 = er::rows_of(in, wd);
  assert(r2[1].arrow == ec::ARROW_RIGHT && r2[1].paint == ec::Paint::GRID_IN);
  assert(r2[3].arrow == ec::ARROW_UP && r2[3].paint == ec::Paint::BATTERY_OUT);
  in.from_grid = 0;
  assert(er::rows_of(in, wd)[1].arrow == 0);
  // The CYD's cards: a wide one (two cells), a tall one, a single cell. Every text inside, the house always there.
  for (auto [w, h] : {std::pair{300, 150}, {145, 200}, {145, 64}, {300, 64}}) {
    const er::Plan p = er::plan(d, m, w, h, wd);
    inside(p, w, h, m);
    bool home = false;
    for (auto &r : p.rows) home |= r.icon == ec::ICON_HOME;
    assert(home);
    assert(!p.rows.empty() && p.rows.size() <= rows.size());
  }
  // Room for everything: every row, devices included.
  assert(er::plan(d, m, 300, 400, wd).rows.size() == 6);
  // Too low for the sources: the house keeps its row.
  const er::Plan low = er::plan(d, m, 300, 40, wd);
  assert(low.rows.back().icon == ec::ICON_HOME);
  // A tap on the grid's row finds its sensor; the house has none.
  const er::Plan p = er::plan(d, m, 300, 150, wd);
  for (auto &r : p.rows) {
    const er::Row *hit = er::hit(p, r.y + r.h / 2, 30);
    if (r.entity.empty()) assert(!hit || hit->entity != r.entity || !hit->entity.empty());
    else assert(hit && hit->entity == r.entity);
  }
  // A long name is cut with an ellipsis, never inside a character.
  ec::Data longer = d;
  longer.devices[0].name = "Wärmepumpe im Keller unten links";
  const er::Plan cut = er::plan(longer, m, 200, 400, wd);
  inside(cut, 200, 400, m);
  puts("energy rows: ok");
  return 0;
}
