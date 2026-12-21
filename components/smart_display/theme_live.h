#pragma once
// A theme handed to a running program (docs/THEMES.md, "In the editor"): the editor's preview, which draws every screen
// and so cannot have one theme built in. A board never has this: its theme is constants (theme_design.h).
//
// The message is theming.py's live(), the same reading of the same file the build of a board takes its defines from,
// with every name already the number it has here. It has to come before the first widget: styles are filled from it once.
#ifdef THEME_LIVE
#include <ArduinoJson.h>
#include "theme.h"

namespace theme {
inline bool take(const char *message) {
  JsonDocument doc;
  if (!message || deserializeJson(doc, message)) return false;
  for (JsonArrayConst c : doc["colors"].as<JsonArrayConst>())
    if (c[0].as<size_t>() < ROLE_COUNT) ROLES.at[c[0].as<size_t>()] = Pair{c[1].as<uint32_t>(), c[2].as<uint32_t>()};
  state_moves.clear();
  for (JsonArrayConst c : doc["states"].as<JsonArrayConst>()) state_moves.push_back({c[0].as<uint32_t>(), c[1].as<uint32_t>()});
  for (JsonArrayConst c : doc["cards"].as<JsonArrayConst>())
    if (c[0].as<size_t>() < SWATCH_COUNT) { auto &s = SWATCHES.at[c[0].as<size_t>()]; s.light = c[1]; s.dark = c[2]; }
  for (JsonArrayConst c : doc["keys"].as<JsonArrayConst>())
    if (c[0].as<size_t>() < SWATCH_COUNT) { auto &s = KEY_SWATCHES.at[c[0].as<size_t>()]; s.key = c[1]; s.text = c[2]; }
  for (JsonArrayConst c : doc["corners"].as<JsonArrayConst>())
    if (c[0].as<size_t>() < static_cast<size_t>(Shape::COUNT)) CORNERS.at[c[0].as<size_t>()] = c[1].as<int16_t>();
  const JsonArrayConst lines = doc["lines"];
  if (lines.size() == 4) { design.card = lines[0]; design.key = lines[1]; design.part = lines[2]; design.bar = lines[3]; }
  design.strokes = doc["strokes"] | 100;
  design.tints = doc["tints"] | 100;
  design.graph_fill = doc["graph_fill"] | 100;
  for (JsonArrayConst c : doc["parts"].as<JsonArrayConst>()) {
    if (c.size() != 18 || c[0].as<size_t>() >= static_cast<size_t>(Part::COUNT) || c[1].as<size_t>() >= static_cast<size_t>(When::COUNT)) continue;
    const auto tone = [&](size_t at) { return Tone{c[at], c[at + 1], c[at + 2], c[at + 3].as<uint32_t>(), c[at + 4].as<uint32_t>()}; };
    RULES.at[c[0].as<size_t>()][c[1].as<size_t>()] = Rule{tone(2), tone(7), tone(12), c[17].as<int8_t>()};
  }
  for (JsonArrayConst c : doc["tiles"].as<JsonArrayConst>())
    if (c[0].as<size_t>() < static_cast<size_t>(Form::COUNT))
      ARRANGEMENTS.at[c[0].as<size_t>()] = Arrangement{{place_of(c[1]), place_of(c[2]), place_of(c[3])}};
  const JsonArrayConst forms = doc["drawings"];
  if (forms.size() == 6)
    DRAWINGS = {static_cast<SliderForm>(forms[0].as<uint8_t>()), static_cast<ToggleForm>(forms[1].as<uint8_t>()), static_cast<DialForm>(forms[2].as<uint8_t>()),
                static_cast<GraphForm>(forms[3].as<uint8_t>()), static_cast<PageForm>(forms[4].as<uint8_t>()), static_cast<ButtonForm>(forms[5].as<uint8_t>())};
  return true;
}
}  // namespace theme
#endif
