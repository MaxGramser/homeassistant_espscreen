// Separate Xtensa literal pools; host keeps original inline implementation.
#define SD_GLOBALS_ELSEWHERE
#ifdef ESP_PLATFORM
#include "esphome/core/log.h"
#include "runtime_tiles.h"
namespace runtime_tiles {
void week_head(WeatherParts &parts, const Tile &t, const TileWeather &now, const WeekPlan &plan, int width,
                      int height) {
  const bool large = ui::large(), low = plan.head == WeekPlan::Head::LOW;
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const int gap = ui::px(large ? 10 : 6), circle = low ? std::min(now.circle, height) : now.circle, x = circle + gap;
  const int bold_h = line_of(now.bold), text_h = line_of(now.text), y = (circle - bold_h - text_h) / 2;
  const auto left = [&](unsigned i, const lv_font_t *font, int at_x, int at_y, int w, const std::string &s,
                        uint32_t color) { parts.words(i, font, at_x, at_y, w, LV_TEXT_ALIGN_LEFT, s, color); };
  parts.sky(t, now, 0, low ? (height - circle) / 2 : 0, circle, parts.w.icon_font);
  if (low) {
    const int face_h = line_of(plan.temperature), under = face_h + text_h <= height ? text_h : 0;
    const int top = (height - face_h - under) / 2;
    left(4, plan.temperature, x, top, plan.column - x, now.now, ink);
    if (under) left(3, now.text, x, top + face_h, plan.column - x, now.condition, muted);
    week_rule(parts, plan.column + gap, height);
    return;
  }
  if (plan.head == WeekPlan::Head::COLUMN) {
    const std::string range = high_low(t);
    const int face_h = line_of(plan.temperature),
              top = now.circle + (height - circle - face_h - line_of(plan.line)) / 2;
    left(2, now.bold, x, y, plan.column - x, t.name, ink);
    left(3, now.text, x, y + bold_h, plan.column - x, now.condition, muted);
    left(4, plan.temperature, 0, top, plan.column, now.now, ink);
    if (!range.empty()) left(7, plan.line, 0, top + face_h, plan.column, range, muted);
    week_rule(parts, plan.column + gap, height);
    return;
  }
  // The temperature large at the end of the row where it fits beside the name; the line under the name says the
  // condition, and feels like where there is room for it.
  int right = width;
  const int now_w = text_width(now.now, plan.temperature), face_h = line_of(plan.temperature);
  if (face_h <= circle + ui::px(6) && width - now_w - x >= ui::px(large ? 110 : 70)) {
    parts.words(4, plan.temperature, width - now_w - 2, (circle - face_h) / 2, now_w + 2, LV_TEXT_ALIGN_RIGHT, now.now,
                ink);
    right = width - now_w - gap;
  }
  const std::string both = now.condition + " · " + now.feels;
  const bool feels = !now.feels.empty() && text_width(both, now.text) <= right - x;
  left(2, now.bold, x, y, right - x, t.name, ink);
  left(3, now.text, x, y + bold_h, right - x, feels ? both : now.condition, muted);
}
}
#endif
