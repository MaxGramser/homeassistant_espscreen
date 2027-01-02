// Separate Xtensa literal pools; host keeps original inline implementation.
#define SD_GLOBALS_ELSEWHERE
#ifdef ESP_PLATFORM
#include "esphome/core/log.h"
#include "runtime_tiles.h"
namespace weather_chart {
void draw_week(Sink &layer, const lv_area_t &area, const Chart &c) {
  const int width = lv_area_get_width(&area), height = lv_area_get_height(&area);
  const Metrics m = metrics(c.fonts, c.large);
  const Plan p = plan_of(c, m, width, height);
  if (!p.ok()) return;
  const Place r = place(m, p, height);
  const Level &l = c.fonts.levels[p.level];
  const int cw = width / p.cols, x0 = area.x1 + (width - cw * p.cols) / 2, x1 = x0 + cw * p.cols, y0 = area.y1;
  const int inset = ui::px(p.level > 1 ? 8 : 5);
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const uint32_t rule = theme::hex(theme::dark ? theme::RAISED_LINE : theme::LINE);
  // The light grid: a line under the icons and one over the rain, short of the card's sides, and a line between
  // every two days from the first line to the foot of the last row of numbers.
  if (r.rule1 >= 0) rect(layer, x0 + inset, y0 + r.rule1, x1 - inset - 1, y0 + r.rule1, rule);
  if (r.rule2 >= 0) rect(layer, x0 + inset, y0 + r.rule2, x1 - inset - 1, y0 + r.rule2, rule);
  // A card of one row has no line across: its lines between the days run the height of the days.
  const int head = r.rule1 >= 0 ? r.rule1 : r.name, foot = r.bar >= 0 ? r.bar + r.bar_h
                                                           : r.words >= 0
                                                               ? r.words + m.h[p.level][RAIN]
                                                               : r.low + m.h[p.level][r.rule1 >= 0 ? LOW : HIGH];
  for (int k = 1; k < p.cols; ++k) rect(layer, x0 + k * cw, y0 + head, x0 + k * cw, y0 + foot, rule);
  Conditions conds;
  for (int k = 0; k < p.cols; ++k) conds.push_back(c.days[k].condition);
  const bool tone = two_tone(c.fonts, l.icon, conds);
  float most = c.unit == "in" ? 0.4f : 10;
  for (int k = 0; k < p.cols; ++k)
    if (std::isfinite(c.days[k].mm)) most = std::max(most, c.days[k].mm);
  for (int k = 0; k < p.cols; ++k) {
    const auto &d = c.days[k];
    const int x = x0 + k * cw;
    text(layer, d.name, x, y0 + r.name, cw, l.name, k ? muted : ink);
    icon(layer, c.fonts, d.condition, x + cw / 2, y0 + r.icon, l.icon, l.small, tone);
    if (p.tier == 0) {
      // the high in its face and the low beside it in the smaller one, on one baseline
      // An hour has no low: its temperature stands alone in the middle.
      const std::string hi = degrees(d.high), lo = std::isfinite(d.low) ? degrees(d.low) : "";
      const int hw = text_w(hi, l.high), lw = lo.empty() ? 0 : text_w(lo, l.low),
                gap = lo.empty() ? 0 : pair_gap(p.level), sx = x + (cw - hw - gap - lw) / 2;
      const int drop = (l.high->line_height - l.high->base_line) - (l.low->line_height - l.low->base_line);
      text(layer, hi, sx, y0 + r.high, hw + 2, l.high, ink, LV_TEXT_ALIGN_LEFT);
      if (!lo.empty()) text(layer, lo, sx + hw + gap, y0 + r.high + drop, lw + 2, l.low, muted, LV_TEXT_ALIGN_LEFT);
      if (r.words >= 0)
        text(layer, rain_words(d, c.unit), x, y0 + r.words, cw, l.rain, theme::foreground(theme::ha::RAIN));
      continue;
    }
    text(layer, degrees(d.high), x, y0 + r.high, cw, l.high, ink);
    text(layer, degrees(d.low), x, y0 + r.low, cw, l.low, muted);
    if (r.bar >= 0 && wet(d.mm, c.unit)) {
      // A flat bar hung from the line, nearly the column's width, as long as the day is wet on one scale for the week
      // (10 mm at least), never thinner than a stroke; the amount under it in ink.
      const int bh = std::max(ui::px(3), (int) std::lround(r.bar_h * d.mm / most)), pad = ui::px(p.level > 1 ? 6 : 4);
      rect(layer, x + pad, y0 + r.bar, x + cw - pad - 1, y0 + r.bar + bh - 1, theme::foreground(theme::ha::RAIN));
      text(layer, amount(d.mm, c.unit), x, y0 + r.rain, cw, l.rain, ink);
    }
    if (r.words >= 0)
      text(layer, rain_words(d, c.unit), x, y0 + r.words, cw, l.rain, theme::foreground(theme::ha::RAIN));
    if (r.chance >= 0 && std::isfinite(d.chance)) {
      char b[8];
      snprintf(b, sizeof(b), "%.0f%%", d.chance);
      text(layer, b, x, y0 + r.chance, cw, l.rain, muted);
    }
  }
  if (p.tier < 2) return;
  // The temperature through the week on one scale, from now to the end of the last column.
  const int last = 24 * p.cols;
  float lo = INFINITY, hi = -INFINITY;
  for (int h = c.now; h <= last; ++h) {
    const float v = through(c.days, c.hours, h);
    if (std::isfinite(v)) {
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
  }
  if (!std::isfinite(lo)) return;
  const float lw = std::max(1.5f, ui::px(p.level > 1 ? 5 : 4) / 2.f), in = lw + ui::px(4),
              span = std::max(1.f, hi - lo);
  const int fx = (int) std::ceil(x0 + c.now * cw / 24.f);
  Heights ys;
  Colors colors;
  ys.reserve(std::max(0, x1 - fx));
  colors.reserve(std::max(0, x1 - fx));
  for (int x = fx; x < x1; ++x) {
    const float v = through(c.days, c.hours, std::max<float>(c.now, (x - x0) * 24.f / cw));
    ys.push_back(r.curve + in + (r.curve_h - 2 * in) * (hi - v) / span);
    colors.push_back(theme::foreground(theme::temperature(celsius(c, v))));
  }
  if (ys.empty()) return;
  curve(layer, fx, ys, colors, y0, lw);
  dot(layer, fx, y0 + ys.front(), ui::px(p.level > 1 ? 5 : 4), colors.front());
}
}
#endif
