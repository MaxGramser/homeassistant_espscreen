// The graph on a tile: the trend of a sensor's last day, as a picture where the board has PSRAM and as a line of LVGL's
// where it has not. Where its points go and how the picture is computed is graph_picture.h; the open card's graph with
// its values is history_card_lvgl.h.
//
// Compiled on its own, as climate_view.cpp and weather_view.cpp are: every header of this component lands in main.cpp,
// and on Xtensa the literal pool of one object file must stay within reach of all of its code. With ESPHome 2026.12
// (GCC 15) this function stood farthest from its literals, 4.6 KB under the reach on the reTerminal Sticky
// (2026-12-23; docs/RELEASING.md, "The Xtensa literal range").
// What proves it: tests/test_graph_picture.cpp and the host render's graph tiles.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "runtime_tiles.h"

namespace runtime_tiles {
// The trend of the manager's 24 history samples, an illustration (12-09): the averages gentled and placed
// (graph_picture::place), a monotone curve through them, one even, light tone beneath and soft sides (extra_edges). A
// board with PSRAM draws it as a picture of its own, one smooth line computed between pixels (graph_picture.h); a board
// without draws the same curve with LVGL's line through rounded points a few pixels apart (curve_steps). The open card
// shows the values themselves (history_card_lvgl.h); this one only their shape.
void render_graph(Widgets &w, const Tile &t, int x, int y, int width, int height) {
  const bool large = ui::large();
  begin_extra(w, Drawn::GRAPH, x + width, y + height);
  const int stroke = ui::px(large ? 3 : 2);
  float xs[graph_picture::MOST], ys[graph_picture::MOST];
  const unsigned n = graph_picture::place(t.history.data(), t.history.size(), width, height, stroke, xs, ys);
  w.fill_x = x;
  w.fill_y = y;
  w.fill_base = height;
  w.fill_opa = theme::area(0).opa;
  w.fill_w = width;
  if (graph_as_picture()) {
    if (w.parts[0]) lv_obj_add_flag(w.parts[0], LV_OBJ_FLAG_HIDDEN);
    auto &g = state_on<GraphPicture>(w);
    const bool same = g.n == n && g.x == x && g.y == y && g.w == width && g.h == height && g.stroke == stroke &&
                      std::equal(xs, xs + n, g.xs) && std::equal(ys, ys + n, g.ys);
    std::copy(xs, xs + n, g.xs);
    std::copy(ys, ys + n, g.ys);
    g.n = n;
    g.x = x;
    g.y = y;
    g.w = width;
    g.h = height;
    g.stroke = stroke;
    if (!same) lv_obj_invalidate(w.extra);
    return;
  }
  w.face_state.reset();
  unsigned count =
      n >= 2 ? history_view::monotone(xs, ys, n, history_view::curve_steps(xs[1] - xs[0], ui::px(large ? 7 : 5)),
                                      w.points, POINT_BUFFER)
             : 0;
  for (unsigned i = 0; i < count; ++i) {
    w.points[i].x = std::clamp<lv_value_precise_t>(w.points[i].x, 0, width - 1);
    w.points[i].y = std::clamp<lv_value_precise_t>(w.points[i].y, 0, height - 1);
  }
  auto *line = part_line(w, 0, w.points, count, stroke, x, y);
  lv_obj_remove_flag(line, LV_OBJ_FLAG_HIDDEN);
  w.fill_points = w.points;
  w.fill_count = count;
}
}  // namespace runtime_tiles
