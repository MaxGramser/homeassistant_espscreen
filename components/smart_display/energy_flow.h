// The energy card's flow: power-flow-card-plus's picture, the scene energy_card.h
// builds, painted in one object's draw event, with the dots on a timer of their own. Included by
// energy_view.cpp inside its namespace, after the helpers it needs (paint, meets, view_of, reading).
// The numbers it draws are held to Home Assistant's own by tests/test_energy_flow.py.
// ESPHome also includes every header of a component on its own (esphome.h): there this file is empty, which is what
// ENERGY_VIEW_PARTS is for.
#ifdef ENERGY_VIEW_PARTS
// A dot: its place on its line and a picture of it at that sub-pixel place, so it runs smoothly and stays in the
// middle of a line LVGL draws on whole pixels (an object can only stand on whole pixels).
struct Dot {
  // How far along its line, 0..1, and when it was last moved: a new value changes the pace, never the place.
  float phase = 0;
  uint32_t moved = 0;
  float cx = -1e6f, cy = -1e6f;
  int x0 = 0, y0 = 0, size = 0;
  uint32_t color = 0;
  std::vector<uint8_t> pixels;  // a few hundred bytes, read by every frame: these stay inside the chip
  lv_image_dsc_t picture{};
};

// The energy cards that exist, on the glass or kept with a page off it (kept_pages.h). A kept page comes back on the
// glass without being drawn again, so nothing would wake a timer that rested: it rests only when no card exists.
static int views = 0;
struct View : rt::FaceState {
  View() { ++views; }
  ~View() override { --views; }
  ec::Scene scene;
  std::shared_ptr<const ec::Data> data;
  std::string widest;  // the widest number this card showed: a car passing 10 kW makes room once, not back and forth
  int width = 0, height = 0;
  ec::List<Dot> dots;
  std::array<const lv_font_t *, ec::FACES> faces{};
  lv_color_t ground{};  // the card's own colour, which the circles are filled with
  bool told = false;    // the host build logged where the circles stand
  // Every width the fit has measured, by face and text. The fit tries every form and font step and asks the same
  // few dozen strings some 8000 times; through LVGL's glyph tables that held the whole screen for about a second at
  // every new value. The words and most numbers stay from one value to the next, so the widths stay too.
  ec::ChoiceCache choice;  // the form, fonts and places the card chose, kept while its shape stays (energy_card.h)
  // PSRAM first: 256 of them are 10 KB, for each energy card on a kept page.
  using Widths = std::unordered_map<std::string, int, std::hash<std::string>, std::equal_to<std::string>,
                                    roomy::Allocator<std::pair<const std::string, int>>>;
  std::shared_ptr<Widths> widths = std::make_shared<Widths>();
};

static lv_timer_t *timer = nullptr;
constexpr uint32_t FRAME_MS = 40;  // 25 frames a second: a dot moves at most a few pixels a frame

// The dot's picture at its centre (cx, cy), relative to the card: a disc of radius r, each pixel covered as far as the
// disc reaches over it.
static void paint_dot(Dot &dot, float cx, float cy, float r) {
  dot.cx = cx;
  dot.cy = cy;
  dot.size = int(std::ceil(2 * r)) + 3;
  dot.x0 = int(std::floor(cx - r)) - 1;
  dot.y0 = int(std::floor(cy - r)) - 1;
  // Only how much of each pixel the disc covers (A8): LVGL paints it in the dot's colour, a quarter of a colour
  // picture.
  dot.pixels.assign(size_t(dot.size * dot.size), 0);
  for (int j = 0; j < dot.size; ++j)
    for (int i = 0; i < dot.size; ++i) {
      const float dx = dot.x0 + i + 0.5f - cx, dy = dot.y0 + j + 0.5f - cy;
      const float cover = std::clamp(r + 0.5f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f);
      dot.pixels[size_t(j * dot.size + i)] = uint8_t(cover * 255 + 0.5f);
    }
  auto &h = dot.picture.header;
  h.magic = LV_IMAGE_HEADER_MAGIC;
  h.cf = LV_COLOR_FORMAT_A8;
  h.w = dot.size;
  h.h = dot.size;
  h.stride = dot.size;
  dot.picture.data = dot.pixels.data();
  dot.picture.data_size = dot.pixels.size();
}

#if defined(USE_HOST) || defined(ESP_SCREEN_HOST)
// Where the circles stand on the glass, once per scene, for the render harness's taps (tools/render/energy_tiles.py).
static void tell(View &view, const lv_area_t &at) {
  if (view.told) return;
  view.told = true;
  for (auto &c : view.scene.circles) {
    // The house and Other have no sensor: they are named by what they are (tools/render/energy_history.py taps the
    // house).
    const char *name = !c.entity.empty() ? c.entity.c_str() : c.paint == ec::Paint::REST ? "other" : "house";
    ESP_LOGI("energy", "energy: circle %s at %d,%d", name, at.x1 + int(c.c.x), at.y1 + int(c.c.y));
  }
}
#endif

// Hands LVGL the parts of a scene that meet the area being redrawn: a moving dot redraws a few pixels, not the card.
struct Painter {
  lv_layer_t *layer;
  const lv_area_t at;  // the card on the glass
  const View &view;
  const lv_area_t clip = layer->_clip_area;

  int x(float v) const { return at.x1 + int(v); }
  int y(float v) const { return at.y1 + int(v); }
  bool seen(const lv_area_t &a) const { return meets(clip, a.x1, a.y1, a.x2, a.y2); }
  // A box of the card's own coordinates on the glass.
  lv_area_t box(int left, int top, int w, int h) const {
    return {at.x1 + left, at.y1 + top, at.x1 + left + w - 1, at.y1 + top + h - 1};
  }

  void part(const ec::Line &l) const {
    if (!seen({x(std::min(l.a.x, l.b.x)) - l.width, y(std::min(l.a.y, l.b.y)) - l.width,
               x(std::max(l.a.x, l.b.x)) + l.width, y(std::max(l.a.y, l.b.y)) + l.width}))
      return;
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.color = paint(l.paint);
    dsc.width = l.width;
    dsc.p1.x = x(l.a.x);
    dsc.p1.y = y(l.a.y);
    dsc.p2.x = x(l.b.x);
    dsc.p2.y = y(l.b.y);
    lv_draw_line(layer, &dsc);
  }

  void part(const ec::Arc &arc) const {
    const int cx = x(arc.c.x), cy = y(arc.c.y), r = arc.radius;
    if (!seen({cx - r, cy - r, cx + r, cy + r})) return;
    lv_draw_arc_dsc_t dsc;
    lv_draw_arc_dsc_init(&dsc);
    dsc.color = paint(arc.paint);
    dsc.width = arc.width;
    dsc.rounded = 0;
    dsc.center.x = cx;
    dsc.center.y = cy;
    dsc.radius = r;
    dsc.start_angle = int(std::lround(arc.a0));
    dsc.end_angle = int(std::lround(arc.a1 >= 360 ? 360 : arc.a1));
    lv_draw_arc(layer, &dsc);
  }

  void part(const ec::Arrow &arrow) const {
    const auto [left, right] = std::minmax({arrow.tip.x, arrow.left.x, arrow.right.x});
    const auto [top, bottom] = std::minmax({arrow.tip.y, arrow.left.y, arrow.right.y});
    if (!seen({x(std::floor(left)), y(std::floor(top)), x(std::ceil(right)), y(std::ceil(bottom))})) return;
    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.color = words(arrow.paint);
    dsc.opa = LV_OPA_COVER;
    int i = 0;
    for (const ec::P &p : {arrow.tip, arrow.left, arrow.right})
      dsc.p[i++] = {at.x1 + int(std::lround(p.x)), at.y1 + int(std::lround(p.y))};
    lv_draw_triangle(layer, &dsc);
  }

  void part(const Dot &dot) const {
    const lv_area_t a = box(dot.x0, dot.y0, dot.size, dot.size);
    if (dot.pixels.empty() || !seen(a)) return;
    lv_draw_image_dsc_t dsc;
    lv_draw_image_dsc_init(&dsc);
    dsc.src = &dot.picture;
    dsc.recolor = lv_color_hex(dot.color);
    dsc.recolor_opa = LV_OPA_COVER;
    lv_draw_image(layer, &dsc, &a);
  }

  void part(const ec::Circle &c) const {
    const lv_area_t a = box(int(std::lround(c.c.x - c.d / 2.f)), int(std::lround(c.c.y - c.d / 2.f)), c.d, c.d);
    if (!seen(a)) return;
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.radius = LV_RADIUS_CIRCLE;
    dsc.bg_color = view.ground;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = c.border;
    dsc.border_color = paint(c.paint);
    dsc.border_opa = c.border ? LV_OPA_COVER : LV_OPA_TRANSP;
    lv_draw_rect(layer, &dsc, &a);
  }

  void part(const ec::Text &t) const {
    const lv_font_t *font = view.faces[t.face];
    if (!font) return;
    const lv_area_t a = box(t.x, t.y, t.w, lv_font_get_line_height(font));
    if (!seen(a)) return;
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = font;
    dsc.color = words(t.paint);
    dsc.text = t.s.c_str();
    dsc.align = t.centre ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
    draw_text::label(layer, dsc, a);
  }

  template <typename T>
  void all(const ec::List<T> &parts) const {
    for (const T &p : parts) part(p);
  }
};

// The scene, painted in the order of power-flow-card-plus's layers: lines, dots, circles, the house's ring, words.
static void draw(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  rt::CardScope look(canvas);  // drawn by LVGL, in its card's look (docs/THEME.md "A card's look")
  View *view = view_of(canvas);
  if (!view) return;
  lv_area_t at;
  lv_obj_get_coords(canvas, &at);
#if defined(USE_HOST) || defined(ESP_SCREEN_HOST)
  tell(*view, at);
#endif
  const Painter p{lv_event_get_layer(e), at, *view};
  const ec::Scene &sc = view->scene;
  p.all(sc.lines);
  p.all(sc.arcs);
  p.all(sc.arrows);
  p.all(view->dots);
  p.all(sc.circles);
  p.all(sc.ring);
  p.all(sc.texts);
}

// Moves a card's dots to where they are now, redrawing the pixels each one leaves and enters.
static void advance(Widgets &w, uint32_t now) {
  View *view = rt::state_of<View>(w, rt::Drawn::ENERGY);
  auto *canvas = w.parts[0];
  if (!view || !canvas || view->dots.size() != view->scene.flows.size()) return;
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  for (size_t i = 0; i < view->dots.size(); ++i) {
    auto &flow = view->scene.flows[i];
    auto &dot = view->dots[i];
    // Each dot moves on by the time since its last frame at its line's pace now. Its place worked out from the time
    // since the card started instead jumped at every new value: after an hour a pace a hundredth of a second shorter
    // moves it a whole line. A pause (the screen asleep, the card off the glass) resumes where it stopped.
    const float dt = dot.moved ? std::min(0.2f, (now - dot.moved) / 1000.f) : 0.f;
    dot.moved = now;
    dot.phase = std::fmod(dot.phase + dt / flow.seconds, 1.f);
    const ec::P p = ec::along(flow.path, dot.phase);
    if (std::fabs(p.x - dot.cx) < 0.05f && std::fabs(p.y - dot.cy) < 0.05f) continue;
    if (!dot.pixels.empty()) {
      lv_area_t old{a.x1 + dot.x0, a.y1 + dot.y0, a.x1 + dot.x0 + dot.size - 1, a.y1 + dot.y0 + dot.size - 1};
      lv_obj_invalidate_area(canvas, &old);
    }
    paint_dot(dot, p.x, p.y, view->scene.dot_r);
    lv_area_t now_area{a.x1 + dot.x0, a.y1 + dot.y0, a.x1 + dot.x0 + dot.size - 1, a.y1 + dot.y0 + dot.size - 1};
    lv_obj_invalidate_area(canvas, &now_area);
  }
}

// The dots' timer: it moves only cards on the glass, only while the screen is awake, and rests when no card exists.
static void tick(lv_timer_t *) {
  if (!rt::awake()) return;
  // A card open over the page hides the dots: nothing under it is drawn again.
  if (rt::detail_root && !lv_obj_has_flag(rt::detail_root, LV_OBJ_FLAG_HIDDEN)) return;
  const uint32_t now = esphome::millis();
  for (auto &w : rt::widgets) {
    const View *view = rt::state_of<View>(w, rt::Drawn::ENERGY);
    if (!view || !w.extra || lv_obj_has_flag(w.extra, LV_OBJ_FLAG_HIDDEN) || !w.parts[0]) continue;
    if (w.tile && lv_obj_has_flag(w.tile, LV_OBJ_FLAG_HIDDEN)) continue;
    if (view->scene.flows.empty()) continue;
    advance(w, now);
  }
  if (!views && timer) lv_timer_pause(timer);
}

// How high and wide words are in the board's faces.
static ec::Measure measure(View &view) {
  // The board's fixed fonts the card may use, largest first.
  view.faces = {rt::watch_value_font, rt::watch_font,     rt::control_font,   rt::small_font,
                rt::tile_icon_font(), rt::mini_icon_font, rt::watch_icon_font};
  ec::Measure m;
  for (int f = 0; f < ec::FACES; ++f) m.line[f] = view.faces[f] ? lv_font_get_line_height(view.faces[f]) : 0;
  if (view.widths->size() > 256) view.widths->clear();  // a long run of new numbers does not grow it for ever
  m.width = [faces = view.faces, widths = view.widths](ec::Face f, const std::string &s) {
    if (!faces[f]) return 1 << 20;
    std::string key(1, char(f));
    key += s;
    auto found = widths->find(key);
    if (found != widths->end()) return found->second;
    const int w = rt::text_width(s, faces[f]);
    widths->emplace(std::move(key), w);
    return w;
  };
  return m;
}

static ec::Words words_for(const Tile &t) {
  ec::Words words;
  words.solar = rt::tr(rt::txt::energy_solar);
  words.grid = rt::tr(rt::txt::energy_grid);
  words.battery = rt::tr(rt::txt::energy_battery);
  words.home = rt::tr(rt::txt::energy_home);
  words.other = rt::tr(rt::txt::energy_other);
  words.untracked = rt::tr(rt::txt::energy_untracked);
  words.decimal = screen_text::decimal_mark();
  words.percent = screen_text::percent_sign();
  // The house is named as Home Assistant names it in its live power view: the home's own name.
  if (t.extra().energy && !t.extra().energy->home_name.empty()) words.home = t.extra().energy->home_name;
  return words;
}

// The widest number shown so far keeps its room (measured in the smallest face, which orders them alike).
static void remember_widest(View &view, const ec::Measure &m, char decimal) {
  const ec::Data &d = *view.data;
  for (float v : {d.solar_w, d.from_grid, d.to_grid, d.from_battery, d.to_battery, d.home}) {
    const std::string s = ec::power(v, decimal);
    if (view.widest.empty() || m.width(ec::SMALL, s) > m.width(ec::SMALL, view.widest)) view.widest = s;
  }
}

// Too small for the diagram (a size the editor does not offer): the house's use alone, as a watch card says it.
static void use_alone(ec::Scene &sc, const View &view, const ec::Measure &m, char decimal) {
  const std::string value = ec::power(view.data->home, decimal);
  int face = ec::WATCH_VALUE;
  while (face < ec::SMALL && (!view.faces[face] || m.width(ec::Face(face), value) > view.width)) ++face;
  const int icon_h = m.line[ec::ICON_MINI], top = std::max(0, (view.height - icon_h - m.line[face]) / 2);
  sc.texts.push_back({ec::utf8(ec::ICON_HOME), ec::ICON_MINI, 0, top, view.width, true, ec::Paint::INK});
  sc.texts.push_back({value, ec::Face(face), 0, top + icon_h, view.width, true, ec::Paint::INK});
}

// The moment as a drawing, for the size the card has.
static ec::Scene scene_of(View &view, const Tile &t) {
  const ec::Measure m = measure(view);
  ec::Scene sc;
  if (view.data && view.data->any()) {
    const ec::Words words = words_for(t);
    remember_widest(view, m, words.decimal);
    sc = ec::build(*view.data, m, view.width, view.height, words, view.widest, &view.choice,
                   t.energy_lines ? ec::Style::LINES : ec::Style::DOTS);
    if (!sc.ok) use_alone(sc, view, m, words.decimal);
  } else if (view.data) {
    // Home Assistant knows no power sensor in its Energy settings: say where to add them, as it hides its own view.
    sc.texts.push_back({rt::tr(rt::txt::energy_no_power), ec::SMALL, 0,
                        std::max(0, view.height / 2 - m.line[ec::SMALL]), view.width, true, ec::Paint::MUTED});
  }
  return sc;
}

static uint32_t dot_colour(const ec::Flow &flow) { return lv_color_to_u32(paint(flow.paint)) & 0xFFFFFF; }

// A new value that leaves every circle, line and turn where it was (most of them: a number changes) is painted in
// place, as docs/CARD_PARTS.md asks of every card: only the words that changed and the house's ring are drawn again,
// and the dots go on as they were, at their lines' new pace from the next frame on.
static void change_in_place(View &view, lv_obj_t *canvas, ec::Scene &&sc) {
  lv_area_t at;
  lv_obj_get_coords(canvas, &at);
  const auto again = [&](int x1, int y1, int x2, int y2) {
    lv_area_t r{at.x1 + x1, at.y1 + y1, at.x1 + x2, at.y1 + y2};
    lv_obj_invalidate_area(canvas, &r);
  };
  for (size_t i = 0; i < sc.texts.size(); ++i) {
    const auto &was = view.scene.texts[i], &now = sc.texts[i];
    if (was.s == now.s && was.paint == now.paint) continue;
    const lv_font_t *font = view.faces[now.face];
    again(now.x, now.y, now.x + now.w - 1, now.y + (font ? lv_font_get_line_height(font) : 0) - 1);
  }
  if (!ec::same(view.scene.ring, sc.ring))
    for (const ec::List<ec::Arc> *ring : {&std::as_const(view.scene.ring), &std::as_const(sc.ring)})
      for (auto &r : *ring)
        again(int(r.c.x) - r.radius, int(r.c.y) - r.radius, int(r.c.x) + r.radius, int(r.c.y) + r.radius);
  view.scene = std::move(sc);
  for (size_t i = 0; i < view.dots.size(); ++i) view.dots[i].color = dot_colour(view.scene.flows[i]);
}

// A dot for each line of the new drawing. They keep running where they were: every value from Home Assistant is a new
// moment (a new `data`), so a dot follows its line, not its index: a line that runs from the same place to the same
// place keeps its dot, and only a line that is new starts one. Restarting them all at each value kept a slow dot (6 s
// at a few W) from ever reaching the end of its line.
static ec::List<Dot> dots_for(const View &view, const ec::Scene &sc) {
  ec::List<Dot> dots(sc.flows.size());
  for (size_t i = 0; i < dots.size(); ++i) {
    dots[i].color = dot_colour(sc.flows[i]);
    for (size_t j = 0; j < view.scene.flows.size() && j < view.dots.size(); ++j) {
      if (!ec::same_way(view.scene.flows[j].path, sc.flows[i].path)) continue;
      dots[i].phase = view.dots[j].phase;
      dots[i].moved = view.dots[j].moved;
      break;
    }
  }
  return dots;
}

void render(Widgets &w, const Tile &t, int width, int height) {
  rt::begin_extra(w, rt::Drawn::ENERGY, width, height);
  View &view = rt::state_on<View>(w);
  auto *&canvas = w.parts[0];
  if (!canvas) canvas = kit::canvas(w.extra, draw);
  lv_obj_set_pos(canvas, 0, 0);
  lv_obj_set_size(canvas, width, height);
  // The circles take the card's own colour (a card may have a background of its own); a card without one, the page's.
  view.ground = lv_obj_get_style_bg_opa(w.tile, LV_PART_MAIN) > LV_OPA_50
                    ? lv_obj_get_style_bg_color(w.tile, LV_PART_MAIN)
                    : theme::color(theme::PAGE);
  const bool resized = view.width != width || view.height != height;
  view.data = t.extra().energy;
  view.width = width;
  view.height = height;
  view.told = false;
  // A circle's sensor open over the card follows the card's moment.
  Sensor sensor;
  if (rt::detail_index == rt::SENSOR_DETAIL && view.data && reading(*view.data, rt::detail_sensor.entity, sensor))
    rt::sensor_detail_update(sensor.entity, sensor.state);

  ec::Scene sc = scene_of(view, t);
  if (!resized && view.dots.size() == sc.flows.size() && ec::same_drawing(view.scene, sc))
    return change_in_place(view, canvas, std::move(sc));
  // Anything else (another source, a new line, another size) draws the card whole.
  view.dots = dots_for(view, sc);
  view.scene = std::move(sc);
  lv_obj_invalidate(canvas);
  // The dots travel, so a still glass has none: its lines and arrows say which way the power goes.
  if (screen_motion::still()) return;
  advance(w, esphome::millis());
  if (view.scene.flows.empty()) return;
  if (!timer) timer = lv_timer_create(tick, FRAME_MS, nullptr);
  else lv_timer_resume(timer);
}

// The circle under a finger, or none.
static const ec::Circle *circle_at(const Widgets &w, const View *view, const lv_point_t &point, lv_area_t &at) {
  auto *canvas = w.parts[0];
  if (!view || !canvas || !view->scene.ok) return nullptr;
  lv_obj_get_coords(canvas, &at);
  return ec::hit(view->scene, float(point.x - at.x1), float(point.y - at.y1), ui::touch_min());
}

bool part_at(const Widgets &w, const Tile &, const lv_point_t &point, lv_area_t &area, int &radius) {
  radius = LV_RADIUS_CIRCLE;
  const View *view = rt::state_of<View>(w, rt::Drawn::ENERGY);
  lv_area_t at;
  const ec::Circle *hit = circle_at(w, view, point, at);
  Sensor sensor;
  if (!hit || !view->data || !reading(*view->data, hit->entity, sensor)) return false;
  const int x = at.x1 + int(std::lround(hit->c.x)) - hit->d / 2, y = at.y1 + int(std::lround(hit->c.y)) - hit->d / 2;
  area = {x, y, x + hit->d - 1, y + hit->d - 1};
  return true;
}

#ifdef SD_MOD_ENERGY_HISTORY
// With the energy history (module energy_history) the card's card is the history, and a circle opens its own part of
// it: the house and the grid what the house used and where it came from, the battery its Storage, the sun what it
// made, a device what it took, Other and Untracked (the devices the card has no circle for, and what none measures) the
// devices' list. A tap beside the circles opens the house's use (tile_tap_lvgl.h). False for a circle without a part.
static bool open_history(const ec::Data &data, const ec::Circle &hit) {
  namespace eh = energy_history;
  using energy_history_view::start;
  const bool named = !hit.entity.empty(), rest = hit.paint == ec::Paint::REST;
  if (!data.battery_entity.empty() && hit.entity == data.battery_entity) return start(eh::STORAGE), true;
  if ((!named && !rest) || hit.entity == data.grid_entity) return start(eh::USAGE), true;
  if (hit.entity == data.solar_entity) return start(eh::SOLAR), true;
  if (rest) return start(eh::DEVICES), true;
  for (auto &d : data.devices)
    if (d.entity == hit.entity) return start(eh::DEVICE, d.entity, d.name), true;
  return false;
}
#endif

bool tap(Widgets &w, const Tile &, const lv_point_t &point) {
  const View *view = rt::state_of<View>(w, rt::Drawn::ENERGY);
  lv_area_t at;
  const ec::Circle *hit = circle_at(w, view, point, at);
  if (!hit || !view->data) return false;
#ifdef SD_MOD_ENERGY_HISTORY
  if (open_history(*view->data, *hit)) return true;
#endif
  Sensor sensor;
  if (!reading(*view->data, hit->entity, sensor)) return false;
  rt::open_sensor_detail(sensor.entity, sensor.name, sensor.state, sensor.unit);
  return true;
}
#endif  // ENERGY_VIEW_PARTS
