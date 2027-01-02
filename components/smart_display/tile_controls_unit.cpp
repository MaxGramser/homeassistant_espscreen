// Separate Xtensa literal pools; host keeps original inline implementation.
#define SD_GLOBALS_ELSEWHERE
#ifdef ESP_PLATFORM
#include "esphome/core/log.h"
#include "runtime_tiles.h"
namespace tile_controls {
std::vector<ClimateRow> climate_rows(const Tile &t) {
  std::vector<ClimateRow> rows;
  const auto &x = t.extra();
  if (!named_modes(t)) {
    auto values = water_heater(t) ? water_heater_modes(t) : list_values(x.hvac_modes, CLIMATE_ROW_MOST);
    // One mode is no choice, but it is what starts a water heater whose power key cannot.
    if (values.size() >= (water_heater(t) ? 1u : 2u)) {
      ClimateRow out;
      out.kind = 'm';
      out.icon = water_heater(t) ? "\U000F0F92"
                                 : "\U000F058E";  // water-boiler, water-percent: the device, whichever mode it is in
      out.current = current_mode(t);
      for (const auto &value : values) out.labels.push_back(thermostat_mode_text(t, value));
      out.values = std::move(values);
      rows.push_back(std::move(out));
    }
  }
  if (humidifier(t)) return rows;
  if (water_heater(t)) {
    // Its away mode, which Home Assistant's dialog offers with the flag for it (more-info-water_heater).
    if (t.supported & feature::WATER_AWAY) {
      ClimateRow out;
      out.kind = 'a';
      out.icon = "\U000F0B53";  // account-arrow-right
      out.current = x.away_mode;
      out.values = {"off", "on"};
      out.labels = {screen_text::tr(screen_text::txt::ha_off), screen_text::tr(screen_text::txt::ha_on)};
      rows.push_back(std::move(out));
    }
    return rows;
  }
  const struct {
    char kind;
    uint32_t flag;
    const char *icon;
    const std::string &modes;
    const std::string &current;
  } wanted[] = {
      {'f', feature::CLIMATE_FAN, glyph::FAN, x.fan_modes, x.fan_mode},
      {'s', feature::CLIMATE_SWING, "\U000F1C91", x.swing_modes, x.swing_mode},
  };
  for (const auto &row : wanted) {
    if (!(t.supported & row.flag)) continue;
    auto values = list_values(row.modes, CLIMATE_ROW_MOST);
    if (values.empty()) continue;
    ClimateRow out;
    out.kind = row.kind;
    out.icon = row.icon;
    out.current = row.current;
    for (const auto &value : values) out.labels.push_back(climate_setting_text(row.kind, value));
    out.values = std::move(values);
    rows.push_back(std::move(out));
  }
  return rows;
}

std::string climate_tile_line(const Tile &t, unsigned parts, bool stepper, unsigned drop) {
  parts &= ~drop;
  std::string line;
  auto add = [&line](const std::string &part) {
    if (!part.empty()) line += (line.empty() ? "" : " · ") + part;
  };
  if (climate_off(t)) {
    add(thermostat_mode_text(t, "off"));
  } else {
    if (parts & CLIMATE_PART_MODE) add(state_mode_text(t));
    if (parts & CLIMATE_PART_ACTION) add(climate_action_text(lower_case(t.extra().hvac_action)));
    if ((parts & CLIMATE_PART_TARGET) && !stepper) add(climate_target_text(t));
  }
  if ((parts & CLIMATE_PART_NOW) && std::isfinite(t.current))
    add(screen_text::fill(screen_text::txt::climate_now, "value", temperature_text(t.current)));
  return line;
}
}
#endif
