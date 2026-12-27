// A camera's controls in its full view (module camera_controls, tier full; docs/CAMERA.md, "Controls"). What the
// module's header promises, on the camera full view of runtime_tiles.h (camera_open), which builds the view and
// streams it; this file gives it the panel.
//
// The panel: a card on the view's dark page, at the right of the picture on glass lying down and under it on glass
// that is square or stands up (plan() in camera_controls.h). It holds what is used most and nothing more, as a light's
// colour card holds its slider: what shows on the picture at once, the pad (a disc with the four directions and the
// guard point in its middle), the zoom, and the privacy mode. The rest is a page of its own over the whole glass, as a
// light's lamps are (group_page.h): the tune key at the right of the top bar closes the view and opens it, with the
// camera's name and the back key in its bar, a card a row (the day and night mode and the saved positions, whose
// choices are that page again, and every other switch with its icon, its name and its state), paged with the pager
// every page shares. Its back key returns to the camera, live again.
//
// A finger on the pad: a camera with a stop (Reolink) turns while the finger stays and stops as it lets go, or as
// anything takes the finger away; one without (EZVIZ) moves a step at the press and a step every STEP_MS while held.
// A siren sounds while held. A switch shows its new state at once and the app's next message squares it. Privacy on,
// the camera sends nothing: the picture's room says so and offers to end it, and the pad and the zoom rest.
//
// Compiled on its own, as the doorbell module is: on Xtensa the literal pool of one object file must stay within reach
// of all of its code, and the full tier holds S3 boards too.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_CAMERA_CONTROLS
#include <cmath>
#include <functional>
#include <memory>
#include <vector>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#include "module_camera_controls.h"
#include "camera_controls.h"

namespace runtime_tiles {
namespace camera_panel {

namespace {
const char *const TAG = "camera_panel";
using camera_controls::Data;
using camera_controls::Kind;
// mdi: chevron-up, -down, -left, -right, home, minus, plus, eye-off, eye, crosshairs, weather-night, spotlight-beam,
// sleep, alarm-light, toggle-switch (power for anything else), home-map-marker, chevron-right (a row that opens
// choices).
const char *const GLYPH[4] = {"\U000F0143", "\U000F0140", "\U000F0141", "\U000F0142"};
const char *const HOME = "\U000F02DC", *const MINUS = "\U000F0374", *const PLUS = "\U000F0415";
const char *const EYE_OFF = "\U000F0209", *const EYE = "\U000F0208", *const POSITION = "\U000F05F8",
                  *const MORE = "\U000F0142";
const char *const TUNE = "\U000F1542";  // tune-variant: the key of the page with the rest
const char *const FULL = "\U000F0293", *const FULL_EXIT = "\U000F0294";  // fullscreen, fullscreen-exit
// Fullscreen: the camera's view opened again without its panel, the picture over the whole glass (its live stream
// asked for that room), until the key beside the name or the back key brings the panel back. `bare_next` is the
// camera whose next view is bare, `bare_now` the one whose view is.
std::string bare_next, bare_now;
// The keys this module put at the right of the view's bar, from its corner in: the sound key and the spinner of a live
// stream come beside them (bar_keys()).
int bar_count = 0;
constexpr uint32_t STEP_MS = 450, WATCH_MS = 400;

const char *icon_of(const camera_controls::Switch &s) {
  if (s.kind == Kind::PRIVACY) return EYE_OFF;
  if (s.kind == Kind::SIREN) return "\U000F078F";
  if (s.kind == Kind::LIGHT) return "\U000F04C9";
  if (s.role == "tracking") return "\U000F01A3";
  if (s.role == "ir") return "\U000F0594";
  if (s.role == "sleep") return "\U000F04B2";
  return "\U000F0425";  // power
}

struct View {
  std::string entity;
  std::shared_ptr<const Data> data, source;  // source: the app's block data was made of (follow)
  camera_controls::Plan plan;
  lv_obj_t *root = nullptr, *panel = nullptr, *pad = nullptr, *list = nullptr, *privacy = nullptr;
  lv_obj_t *petals[4] = {}, *arrows[4] = {}, *middle = nullptr;
  lv_obj_t *zoom_slider = nullptr, *zoom_value = nullptr, *zoom_keys = nullptr;  // zoom_keys: the column beside the pad
  std::vector<lv_obj_t *> switch_rows;                                           // in the order of data->switches
  int held = -1;                                                                 // the direction a finger holds, or -1
  int landed = -2;                                                               // the part it came down on (part_at)
  bool held_zoom_in = false;  // zoom keys held (a camera with zoom buttons)
  lv_timer_t *repeat = nullptr, *watch = nullptr;
  int next_y = 0;                // where the list's next row goes
  lv_obj_t *rest_key = nullptr;  // the top bar's key to the page of the rest
  bool all_on_page = false;      // no panel: the page holds everything
  float zoom = 0;                // where the zoom stands as this screen last set it
  std::vector<int8_t> own;       // a switch's state as a finger set it, until the app says (-1 none)
  bool privacy_own = false, privacy_set = false;
};

View view;
enum Menu { REST = 1, MODES = 2, POSITIONS = 3 };  // what the page of the rest shows
// What is on the panel itself: the directions, the zoom and the privacy mode; the rest is the page's.
bool on_main(const camera_controls::Switch &s) { return s.kind == Kind::PRIVACY; }
size_t rest_count(const Data &d) {
  size_t n = (d.modes.empty() ? 0 : 1) + (d.preset_list.empty() ? 0 : 1);
  for (const auto &s : d.switches) n += on_main(s) ? 0 : 1;
  return n;
}

const lv_font_t *name_font() { return label_font ? label_font : detail_font; }
const lv_font_t *note_font() { return small_font ? small_font : detail_font; }
const lv_font_t *icon_font() { return mini_icon_font ? mini_icon_font : detail_font; }
int line_of(const lv_font_t *f) { return f ? lv_font_get_line_height(f) : 16; }

// The tile of this camera whose block it is: the first one on the screen with the panel on.
std::shared_ptr<const Data> data_for(const std::string &entity) {
  for (size_t i = 0; i < model.count; ++i) {
    const auto &t = model.tiles[i];
    if (t.entity != entity) continue;
    const auto &d = t.extra().camera_controls;
    if (d && d->panel && d->any()) return d;
  }
  return nullptr;
}

void paint_on(lv_obj_t *disc, bool on) {
  if (!disc) return;
  lv_obj_set_style_bg_color(disc, theme::color(on ? theme::ACCENT : theme::CAMERA_TRACK), 0);
  if (auto *g = lv_obj_get_child(disc, 0))
    lv_obj_set_style_text_color(g, theme::color(on ? theme::ON_ACCENT : theme::CAMERA_INK), 0);
}

bool privacy_on() { return view.privacy_set ? view.privacy_own : view.data && view.data->privacy; }

// ---- what a finger sends
void press(const std::string &button) {
  if (!button.empty()) step_action("button.press", button);
}

void stop_moving() {
  if (view.repeat) {
    lv_timer_delete(view.repeat);
    view.repeat = nullptr;
  }
  if (view.held >= 0 && view.data && view.data->held()) press(view.data->stop);
  if (view.held >= 0 && view.petals[view.held]) lv_obj_add_flag(view.petals[view.held], LV_OBJ_FLAG_HIDDEN);
  if (view.held >= 0 && view.arrows[view.held])
    lv_obj_set_style_text_color(view.arrows[view.held], theme::color(theme::CAMERA_INK), 0);
  view.held = -1;
}

void start_moving(int direction) {
  if (!view.data || view.data->move[direction].empty() || privacy_on()) return;
  view.held = direction;
  if (view.petals[direction]) lv_obj_remove_flag(view.petals[direction], LV_OBJ_FLAG_HIDDEN);
  if (view.arrows[direction]) lv_obj_set_style_text_color(view.arrows[direction], theme::color(theme::ON_ACCENT), 0);
  press(view.data->move[direction]);
  ESP_LOGI(TAG, "%s %s", view.data->held() ? "turning" : "a step", view.data->move[direction].c_str());
  // A camera without a stop moves a step a press: held, it takes the next one every STEP_MS.
  if (!view.data->held())
    view.repeat = lv_timer_create(
        [](lv_timer_t *) {
          if (view.held >= 0 && view.data) press(view.data->move[view.held]);
        },
        STEP_MS, nullptr);
}

// The pad: which part a finger is on, from its place in the disc. The middle is the guard point; around it the four
// quarters, up at the top.
int part_at(lv_obj_t *pad) {
  lv_point_t p;
  lv_indev_t *input = lv_indev_active();
  if (!input) return -2;
  lv_indev_get_point(input, &p);
  lv_area_t a;
  lv_obj_get_coords(pad, &a);
  const int r = lv_area_get_width(&a) / 2, dx = p.x - (a.x1 + r), dy = p.y - (a.y1 + r);
  const int inner = view.middle ? lv_obj_get_width(view.middle) / 2 : r * 3 / 10;
  if (dx * dx + dy * dy <= inner * inner) return -1;
  if (std::abs(dy) >= std::abs(dx)) return dy < 0 ? camera_controls::UP : camera_controls::DOWN;
  return dx < 0 ? camera_controls::LEFT : camera_controls::RIGHT;
}

void pad_event(lv_event_t *e) {
  const auto code = lv_event_get_code(e);
  auto *pad = static_cast<lv_obj_t *>(lv_event_get_target(e));
  if (code == LV_EVENT_PRESSED) {
    view.landed = part_at(pad);
    if (view.landed >= 0) start_moving(view.landed);
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    stop_moving();
  } else if (code == LV_EVENT_CLICKED) {
    // The middle: a finger that turned the camera and lets go here was turning it.
    if (view.landed == -1 && part_at(pad) == -1 && view.data && !privacy_on()) press(view.data->home);
  }
}

void build_pad(const camera_controls::Rect &r) {
  const auto &d = *view.data;
  const int side = r.w;
  view.pad = kit::room(view.root, {r.x, r.y, side, side});
  lv_obj_add_flag(view.pad, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(view.pad, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(view.pad, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(view.pad, theme::color(theme::CAMERA_TRACK), 0);
  lv_obj_add_event_cb(view.pad, pad_event, LV_EVENT_ALL, nullptr);
  const bool home = !d.home.empty();
  const int inner = side * (home ? 34 : 22) / 100, ring = (side / 2 + inner / 2) / 2;
  const int petal = std::max(ui::touch_min(), side * 30 / 100);
  const int dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0};
  for (int i = 0; i < 4; ++i) {
    const int cx = side / 2 + dx[i] * ring, cy = side / 2 + dy[i] * ring;
    // The quarter a finger holds: a disc of the accent behind its arrow.
    view.petals[i] =
        kit::box(view.pad, {{cx - petal / 2, cy - petal / 2, petal, petal}, theme::ACCENT, LV_RADIUS_CIRCLE});
    lv_obj_add_flag(view.petals[i], LV_OBJ_FLAG_HIDDEN);
    if (d.move[i].empty()) continue;
    view.arrows[i] =
        kit::words(view.pad, GLYPH[i], {.font = icon_font(), .ink = theme::CAMERA_INK, .align = LV_TEXT_ALIGN_CENTER});
    lv_obj_align(view.arrows[i], LV_ALIGN_CENTER, dx[i] * ring, dy[i] * ring);
  }
  view.middle = kit::disc(view.pad, {.at = {(side - inner) / 2, (side - inner) / 2, inner, inner},
                                     .icon = home ? HOME : nullptr,
                                     .font = icon_font(),
                                     .ground = theme::CAMERA_PAGE,
                                     .ink = theme::CAMERA_INK,
                                     .strength = static_cast<lv_opa_t>(home ? LV_OPA_40 : LV_OPA_60)});
}

// ---- the list
int row_h() { return std::max(ui::touch_min(), ui::mm(9)); }
int row_gap() { return ui::px(ui::large() ? 10 : 6); }
lv_obj_t *row(int w) {
  auto *o = kit::room(view.list, {0, view.next_y, w, row_h()});
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  view.next_y += row_h() + row_gap();  // one under the other, paged where they are more (build_list)
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

// A row a finger works: its ground a key's, as wide as the list, its icon on a disc at the left, its name and its state
// beside it, the name above the state where both fit, else side by side.
lv_obj_t *button_row(int w, const char *glyph, const std::string &name, const char *state, bool more,
                     bool switchable = false) {
  auto *o = row(w);
  const int h = row_h(), in = ui::px(ui::large() ? 8 : 6), disc = h - 2 * in;
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(o, h / 2, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, theme::color(theme::CAMERA_TRACK), 0);
  lv_obj_set_style_bg_color(o, theme::color(theme::KEY_PRESSED), LV_STATE_PRESSED);
  kit::disc(o, {.at = {in, in, disc, disc},
                .icon = glyph,
                .font = icon_font(),
                .ground = theme::CAMERA_PAGE,
                .ink = theme::CAMERA_INK,
                .strength = LV_OPA_40});
  const int tx = in + disc + ui::px(10), tw = std::max(10, w - tx - in - (more ? line_of(icon_font()) : ui::px(6)));
  const int nh = line_of(name_font()), sh = line_of(note_font());
  auto *n = kit::words(o, name, {.font = name_font(), .ink = theme::CAMERA_INK});
  auto *s = kit::words(o, state, {.font = note_font(), .ink = theme::CAMERA_NOTE});
  // One line each: a long name ends in dots, never runs into its state.
  lv_obj_set_height(n, nh);
  lv_obj_set_height(s, sh);
  if (!*state && !switchable) {  // a choice: its name alone, in the middle
    lv_obj_set_pos(n, tx, (h - nh) / 2);
    lv_obj_set_width(n, tw);
  } else if (nh + sh <= h - ui::px(4)) {
    lv_obj_set_pos(n, tx, (h - nh - sh) / 2);
    lv_obj_set_width(n, tw);
    lv_obj_set_pos(s, tx, (h - nh - sh) / 2 + nh);
    lv_obj_set_width(s, tw);
  } else {
    lv_obj_set_pos(n, tx, (h - nh) / 2);
    lv_obj_set_width(n, tw * 2 / 3);
    lv_obj_set_pos(s, tx + tw * 2 / 3, (h - sh) / 2);
    lv_obj_set_width(s, tw / 3);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_RIGHT, 0);
  }
  if (more) {
    auto *m = kit::words(o, MORE, {.font = icon_font(), .ink = theme::CAMERA_NOTE, .align = LV_TEXT_ALIGN_CENTER});
    lv_obj_align(m, LV_ALIGN_RIGHT_MID, -in, 0);
  }
  return o;
}

// The disc of a row (its first child) and its state (its third).
lv_obj_t *disc_of(lv_obj_t *row) { return row ? lv_obj_get_child(row, 0) : nullptr; }
lv_obj_t *state_of(lv_obj_t *row) { return row ? lv_obj_get_child(row, 2) : nullptr; }

void build_list();
void paint();

void zoom_set(float value) {
  if (!view.data || view.data->zoom.empty()) return;
  view.zoom = value;
  action("number.set_value", view.data->zoom, "value", camera_controls::number_text(value, view.data->zoom_step), false,
         "", "", false);
  paint();
}

// A key's step from where this screen last set it.
void zoom_step(int sign) {
  Data at = *view.data;
  at.zoom_value = view.zoom;
  zoom_set(camera_controls::zoom_next(at, sign));
}

// The zoom's two keys: a zoom number steps a tap, zoom buttons zoom while held, as the directions of a camera with a
// stop turn.
void zoom_keys(lv_obj_t *minus, lv_obj_t *plus) {
  if (!view.data->zoom.empty()) {
    kit::taps(minus, [](lv_event_t *) {
      if (view.data && !privacy_on()) zoom_step(-1);
    });
    kit::taps(plus, [](lv_event_t *) {
      if (view.data && !privacy_on()) zoom_step(1);
    });
    return;
  }
  auto held = [](lv_event_t *e) {
    if (!view.data || privacy_on()) return;
    const bool in = lv_event_get_user_data(e) != nullptr;
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
      view.held_zoom_in = in;
      press(in ? view.data->zoom_in : view.data->zoom_out);
    } else if (view.data->held()) press(view.data->stop);
  };
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    lv_obj_add_event_cb(minus, held, code, nullptr);
    lv_obj_add_event_cb(plus, held, code, (void *) 1);
  }
}

// The zoom as a row: its keys at the ends, the bar between with the value over it (a zoom number), else its name.
void zoom_row(int w) {
  const auto &d = *view.data;
  auto *o = row(w);
  const int h = row_h(), k = h;
  auto *minus = kit::key(o, {.at = {0, 0, k, k}, .icon = MINUS, .font = icon_font(), .tone = kit::CAMERA});
  auto *plus = kit::key(o, {.at = {w - k, 0, k, k}, .icon = PLUS, .font = icon_font(), .tone = kit::CAMERA});
  zoom_keys(minus, plus);
  if (!d.zoom.empty()) {
    const int gap = ui::px(10), bw = w - 2 * k - 2 * gap, th = std::max(4, ui::px(8));
    view.zoom_slider = kit::slider(o, {.at = {k + gap, (h - th) / 2, bw, th},
                                       .grip = kit::Grip::ROUND,
                                       .track = theme::CAMERA_TRACK,
                                       .fill = theme::ACCENT,
                                       .knob = theme::CAMERA_INK,
                                       .handle = ui::px(6),
                                       .reach = (h - th) / 2});
    lv_obj_add_event_cb(
        view.zoom_slider,
        [](lv_event_t *e) {
          if (!view.data) return;
          const int at = lv_slider_get_value(static_cast<lv_obj_t *>(lv_event_get_target(e)));
          zoom_set(camera_controls::zoom_at(*view.data, at));
        },
        LV_EVENT_RELEASED, nullptr);
    // What it stands at, over the bar.
    view.zoom_value =
        kit::words(o, "", {.font = note_font(), .ink = theme::CAMERA_NOTE, .align = LV_TEXT_ALIGN_CENTER});
    lv_obj_set_pos(view.zoom_value, k + gap, 0);
    lv_obj_set_width(view.zoom_value, bw);
    return;
  }
  auto *z = kit::words(o, screen_text::tr(screen_text::txt::camera_zoom),
                       {.font = name_font(), .ink = theme::CAMERA_INK, .align = LV_TEXT_ALIGN_CENTER});
  lv_obj_set_width(z, w - 2 * k);
  lv_obj_align(z, LV_ALIGN_CENTER, 0, 0);
}

// The zoom standing beside the pad where the panel is too low for its row: + over -, what it stands at between.
void zoom_column(const camera_controls::Rect &r) {
  const int k = r.w;
  view.zoom_keys = kit::room(view.root, {r.x, r.y, r.w, r.h});
  auto *plus = kit::key(view.zoom_keys, {.at = {0, 0, k, k}, .icon = PLUS, .font = icon_font(), .tone = kit::CAMERA});
  auto *minus =
      kit::key(view.zoom_keys, {.at = {0, r.h - k, k, k}, .icon = MINUS, .font = icon_font(), .tone = kit::CAMERA});
  zoom_keys(minus, plus);
  view.zoom_value =
      kit::words(view.zoom_keys, view.data->zoom.empty() ? screen_text::tr(screen_text::txt::camera_zoom) : "",
                 {.font = note_font(), .ink = theme::CAMERA_NOTE, .align = LV_TEXT_ALIGN_CENTER});
  lv_label_set_long_mode(view.zoom_value, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(view.zoom_value, k);
  lv_obj_align(view.zoom_value, LV_ALIGN_CENTER, 0, 0);
}

void switch_event(lv_event_t *e) {
  const size_t i = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  if (!view.data || i >= view.data->switches.size()) return;
  const auto &s = view.data->switches[i];
  const auto code = lv_event_get_code(e);
  if (s.kind == Kind::SIREN) {
    // Held, it sounds; let go, it stops.
    if (code == LV_EVENT_PRESSED) {
      action("siren.turn_on", s.entity, "", "", false, "", "", false);
      paint_on(disc_of(view.switch_rows[i]), true);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
      action("siren.turn_off", s.entity, "", "", false, "", "", false);
      paint_on(disc_of(view.switch_rows[i]), false);
    }
    return;
  }
  if (code != LV_EVENT_CLICKED) return;
  const bool was = view.own[i] >= 0 ? view.own[i] == 1 : s.on;
  view.own[i] = was ? 0 : 1;
  const std::string domain = s.entity.substr(0, s.entity.find('.'));
  action(domain + (was ? ".turn_off" : ".turn_on"), s.entity, "", "", false, "", "", false);
  if (s.kind == Kind::PRIVACY) {
    view.privacy_set = true;
    view.privacy_own = !was;
  }
  ESP_LOGI(TAG, "%s %s", s.entity.c_str(), was ? "off" : "on");
  paint();
}

// The panel's own rows, beside or under the pad: the zoom (where it is no column beside the pad) and the privacy mode.
// The panel is planned for them (camera_controls::plan), so they are never more than its room.
void build_list() {
  if (!view.list || !view.data) return;
  lv_obj_clean(view.list);
  view.next_y = 0;
  view.zoom_slider = nullptr;
  if (!view.zoom_keys) view.zoom_value = nullptr;
  view.switch_rows.assign(view.data->switches.size(), nullptr);
  const auto &d = *view.data;
  const int w = view.plan.list.w;
  if (d.can_zoom() && view.plan.zoom.empty()) zoom_row(w);
  for (size_t i = 0; i < d.switches.size(); ++i) {
    if (!on_main(d.switches[i])) continue;
    auto *o = button_row(w, icon_of(d.switches[i]), d.switches[i].name, "", false, true);
    lv_obj_add_event_cb(o, switch_event, LV_EVENT_ALL, reinterpret_cast<void *>(i));
    view.switch_rows[i] = o;
  }
  paint();
}

// ---- the privacy room: the camera sends nothing, so its room says so, and offers to end it.
void privacy_room(bool on) {
  if (!on) {
    if (view.privacy) {
      lv_obj_delete(view.privacy);
      view.privacy = nullptr;
      pictures_round();
    }
    return;
  }
  if (view.privacy) return;
  const auto &r = view.plan.picture;
  view.privacy = kit::room(view.root, {r.x, r.y, r.w, r.h});
  lv_obj_add_flag(view.privacy, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(view.privacy, ui::px(ui::large() ? 16 : 10), 0);
  lv_obj_set_style_bg_opa(view.privacy, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(view.privacy, theme::color(theme::CAMERA_PAGE), 0);
  const lv_font_t *const large = large_icon_face(EYE_OFF), *const big = large ? large : icon_font();
  const int key_h = std::max(ui::touch_min(), ui::mm(9));
  const int block =
      line_of(big) + ui::px(10) + line_of(name_font()) + ui::px(4) + line_of(note_font()) + ui::px(16) + key_h;
  int y = std::max(0, (r.h - block) / 2);
  auto *g = kit::words(view.privacy, EYE_OFF, {.font = big, .ink = theme::CAMERA_NOTE, .align = LV_TEXT_ALIGN_CENTER});
  lv_obj_set_width(g, r.w);
  lv_obj_set_pos(g, 0, y);
  y += line_of(big) + ui::px(10);
  auto *t = kit::words(view.privacy, screen_text::tr(screen_text::txt::camera_privacy_on),
                       {.font = name_font(), .ink = theme::CAMERA_INK, .align = LV_TEXT_ALIGN_CENTER});
  lv_obj_set_width(t, r.w - ui::px(24));
  lv_obj_set_pos(t, ui::px(12), y);
  y += line_of(name_font()) + ui::px(4);
  auto *h = kit::words(view.privacy, screen_text::tr(screen_text::txt::camera_privacy_hint),
                       {.font = note_font(), .ink = theme::CAMERA_NOTE, .align = LV_TEXT_ALIGN_CENTER});
  lv_obj_set_width(h, r.w - ui::px(24));
  lv_obj_set_pos(h, ui::px(12), y);
  y += line_of(note_font()) + ui::px(16);
  const char *end = screen_text::tr(screen_text::txt::camera_privacy_end);
  lv_point_t size;
  lv_text_get_size(&size, end, name_font(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  const int kw = std::min(r.w - ui::px(24), static_cast<int>(size.x) + 2 * ui::px(24));
  kit::key(view.privacy,
           {.at = {(r.w - kw) / 2, y, kw, key_h},
            .words = end,
            .font = name_font(),
            .tone = kit::ACCENT,
            .on_tap = [](lv_event_t *) {
              if (!view.data) return;
              for (size_t i = 0; i < view.data->switches.size(); ++i)
                if (view.data->switches[i].kind == Kind::PRIVACY) {
                  action(view.data->switches[i].entity.substr(0, view.data->switches[i].entity.find('.')) + ".turn_off",
                         view.data->switches[i].entity, "", "", false, "", "", false);
                  if (i < view.own.size()) view.own[i] = 0;
                }
              view.privacy_set = true;
              view.privacy_own = false;
              paint();
            }});
}

// The states on the panel, as the app last said or a finger since set them.
void paint() {
  if (!view.data) return;
  const auto &d = *view.data;
  const bool resting = privacy_on();
  for (size_t i = 0; i < view.switch_rows.size() && i < d.switches.size(); ++i) {
    if (!view.switch_rows[i]) continue;
    const auto &s = d.switches[i];
    const bool on = s.kind == Kind::SIREN ? false : (i < view.own.size() && view.own[i] >= 0 ? view.own[i] == 1 : s.on);
    paint_on(disc_of(view.switch_rows[i]), on);
    if (auto *st = state_of(view.switch_rows[i]))
      lv_label_set_text(st, s.kind == Kind::SIREN
                                ? screen_text::tr(screen_text::txt::camera_hold)
                                : screen_text::tr(on ? screen_text::txt::ha_on : screen_text::txt::ha_off));
  }
  if (!d.zoom.empty() && d.zoom_max > d.zoom_min) {
    if (view.zoom_slider && !lv_obj_has_state(view.zoom_slider, LV_STATE_PRESSED))
      lv_slider_set_value(view.zoom_slider,
                          static_cast<int>(std::lround((view.zoom - d.zoom_min) * 1000 / (d.zoom_max - d.zoom_min))),
                          LV_ANIM_OFF);
    if (view.zoom_value) {
      const std::string text = std::string(screen_text::tr(screen_text::txt::camera_zoom)) + " " +
                               camera_controls::number_text(view.zoom, d.zoom_step);
      lv_label_set_text(view.zoom_value, text.c_str());
    }
  }
  for (auto *part : {view.pad, view.zoom_keys})
    if (part) lv_obj_set_style_opa(part, resting ? LV_OPA_40 : LV_OPA_COVER, 0);
  privacy_room(resting);
}

// The app's next message: its block takes the place of the one shown. Where only states changed, the rows are painted;
// where the rows changed, the list is built again, unless a finger is on it.
void follow(lv_timer_t *) {
  if (!view.root) return;
  auto next = data_for(view.entity);
  if (!next || next == view.source) return;
  view.source = next;  // the app's block as it came, before the panel kept a part of the one before
  const auto &was = *view.data;
  if (next->privacy && !next->can_zoom() && was.can_zoom()) {
    // Under its privacy mode a camera's zoom number is unavailable and says no range (a Reolink): the panel keeps the
    // zoom it had, locked and dimmed, so the rows stay where a finger left them.
    auto kept = std::make_shared<Data>(*next);
    kept->zoom = was.zoom;
    kept->zoom_min = was.zoom_min;
    kept->zoom_max = was.zoom_max;
    kept->zoom_step = was.zoom_step;
    kept->zoom_value = was.zoom_value;
    kept->zoom_in = was.zoom_in;
    kept->zoom_out = was.zoom_out;
    next = kept;
  }
  const bool same = next->switches.size() == was.switches.size() && next->modes.size() == was.modes.size() &&
                    next->preset_list.size() == was.preset_list.size() && next->can_zoom() == was.can_zoom() &&
                    next->mode_chosen == was.mode_chosen && next->preset == was.preset;
  view.data = next;
  // What the app says now squares what a finger set.
  view.own.assign(next->switches.size(), -1);
  view.privacy_set = false;
  view.zoom = next->zoom_value;
  if (!same && view.held < 0) build_list();
  else paint();
}

// ---- the page of the rest: over the whole glass, the camera's view closed under it (group_page.h's way)
struct Page {
  std::string entity, name;
  std::shared_ptr<const Data> data;
  lv_obj_t *root = nullptr;
  Menu menu = REST;
  int page = 0;
  bool all = false;  // the camera has no panel: its directions' and zoom's parts are not here, its privacy is
  std::vector<lv_obj_t *> discs, states;  // a switch's disc and state word, in the order of data->switches
  std::vector<int8_t> own;                // a switch as a finger set it, until the app says
  lv_timer_t *watch = nullptr;
};

Page pg;
void page_draw();
void page_close(bool back_to_camera) {
  if (pg.watch) {
    lv_timer_delete(pg.watch);
    pg.watch = nullptr;
  }
  if (pg.root) {
    lv_obj_delete(pg.root);
    pg.root = nullptr;
  }
  const std::string entity = pg.entity, name = pg.name;
  pg = Page{};
  if (back_to_camera && !entity.empty()) camera_open(entity, name, -1, "");
}

void page_later() {
  lv_async_call([](void *) { page_draw(); }, nullptr);
}

bool page_on(size_t i) {
  const auto &s = pg.data->switches[i];
  return s.kind != Kind::SIREN && (i < pg.own.size() && pg.own[i] >= 0 ? pg.own[i] == 1 : s.on);
}

void page_paint() {
  if (!pg.data) return;
  for (size_t i = 0; i < pg.discs.size() && i < pg.data->switches.size(); ++i) {
    if (!pg.discs[i]) continue;
    const bool on = page_on(i);
    lv_obj_set_style_bg_color(pg.discs[i], theme::color(on ? theme::ACCENT : theme::KEY), 0);
    if (auto *g = lv_obj_get_child(pg.discs[i], 0))
      lv_obj_set_style_text_color(g, theme::color(on ? theme::ON_ACCENT : theme::INK), 0);
    const auto &s = pg.data->switches[i];
    lv_label_set_text(pg.states[i], s.kind == Kind::SIREN
                                        ? screen_text::tr(screen_text::txt::camera_hold)
                                        : screen_text::tr(on ? screen_text::txt::ha_on : screen_text::txt::ha_off));
  }
}

void page_switch(lv_event_t *e) {
  const size_t i = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  if (!pg.data || i >= pg.data->switches.size()) return;
  const auto &s = pg.data->switches[i];
  const auto code = lv_event_get_code(e);
  if (s.kind == Kind::SIREN) {  // held, it sounds; let go, it stops
    if (code == LV_EVENT_PRESSED) action("siren.turn_on", s.entity, "", "", false, "", "", false);
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
      action("siren.turn_off", s.entity, "", "", false, "", "", false);
    else return;
    if (pg.discs[i])
      lv_obj_set_style_bg_color(pg.discs[i], theme::color(code == LV_EVENT_PRESSED ? theme::ACCENT : theme::KEY), 0);
    return;
  }
  if (code != LV_EVENT_CLICKED) return;
  const bool was = page_on(i);
  pg.own[i] = was ? 0 : 1;
  action(s.entity.substr(0, s.entity.find('.')) + (was ? ".turn_off" : ".turn_on"), s.entity, "", "", false, "", "",
         false);
  ESP_LOGI(TAG, "%s %s", s.entity.c_str(), was ? "off" : "on");
  page_paint();
}

// A card of the page: its icon on a disc, its name, and at the right its state (or a chevron to its choices).
lv_obj_t *page_row(int x, int y, int w, int h, const char *glyph, const std::string &name, const char *state, bool more,
                   lv_obj_t **disc_out, lv_obj_t **state_out) {
  const auto em = effects_page::screen_metrics();
  auto *c = kit::card(pg.root, {x, y, w, h}, em.radius);
  lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(c, theme::color(theme::KEY_PRESSED), LV_STATE_PRESSED);
  const int d = std::min(h - 2 * em.gap, ui::px(ui::large() ? 52 : 34));
  auto *disc = kit::disc(c, {.at = {em.inset, (h - d) / 2, d, d},
                             .icon = glyph,
                             .font = effects_page::icon_font ? effects_page::icon_font : icon_font(),
                             .stands = true});
  const lv_font_t *font = effects_page::row_font ? effects_page::row_font : name_font();
  const int tx = em.inset + d + em.gap, right = more ? line_of(icon_font()) + em.inset : em.inset;
  auto *st = kit::words(c, state, {.font = font, .ink = theme::MUTED, .align = LV_TEXT_ALIGN_RIGHT});
  lv_obj_update_layout(st);
  // A switch's state comes later (page_paint): its room is kept for the longest of its words.
  int least = 0;
  if (state_out)
    for (auto key : {screen_text::txt::ha_on, screen_text::txt::ha_off, screen_text::txt::camera_hold}) {
      lv_point_t size;
      lv_text_get_size(&size, screen_text::tr(key), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      least = std::max(least, static_cast<int>(size.x) + 2);
    }
  const int sw = std::min(std::max(least, static_cast<int>(lv_obj_get_width(st))), (w - tx - right) / 2);
  lv_obj_set_width(st, sw);
  lv_obj_align(st, LV_ALIGN_RIGHT_MID, -right, 0);
  auto *n = kit::words(c, name, {.w = std::max(10, w - tx - right - sw - em.gap), .font = font});
  lv_obj_align(n, LV_ALIGN_LEFT_MID, tx, 0);
  if (more) {
    auto *m = kit::words(c, MORE, {.font = icon_font(), .ink = theme::MUTED, .align = LV_TEXT_ALIGN_CENTER});
    lv_obj_align(m, LV_ALIGN_RIGHT_MID, -em.inset, 0);
  }
  if (disc_out) *disc_out = disc;
  if (state_out) *state_out = st;
  return c;
}

void page_back(lv_event_t *) {
  if (pg.menu != REST) {
    pg.menu = REST;
    pg.page = 0;
    page_later();
    return;
  }
  lv_async_call([](void *) { page_close(true); }, nullptr);
}

void page_step(int step) {
  pg.page = std::max(0, pg.page + step);
  page_later();
}

// Another list of the page, from its first row.
void page_menu(Menu menu) {
  pg.menu = menu;
  pg.page = 0;
  page_later();
}

// The two selects of a camera, each a list of its own: its day and night mode, and its places.
struct Select {
  const char *glyph;
  const std::string &entity, &name;
  const std::vector<camera_controls::Choice> &list;
  int chosen;
};

Select select_of(Menu menu) {
  const auto &d = *pg.data;
  if (menu == MODES) return {EYE, d.mode, d.mode_name, d.modes, d.mode_chosen};
  return {POSITION, d.presets, d.presets_name, d.preset_list, d.preset};
}

void choice_tap(lv_event_t *e) {
  const size_t i = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  const auto select = select_of(pg.menu);
  if (i < select.list.size())
    action("select.select_option", select.entity, "option", select.list[i].value, false, "", "", false);
  page_menu(REST);
}

using PageRow = std::function<void(int x, int y, int w, int h)>;

// A choice of the open list; the chosen one on the accent.
PageRow choice_row(size_t i) {
  return [i](int x, int y, int w, int h) {
    const auto select = select_of(pg.menu);
    lv_obj_t *disc = nullptr;
    auto *c = page_row(x, y, w, h, select.glyph, select.list[i].word, "", false, &disc, nullptr);
    if (static_cast<int>(i) == select.chosen) {
      lv_obj_set_style_bg_color(disc, theme::color(theme::ACCENT), 0);
      lv_obj_set_style_text_color(lv_obj_get_child(disc, 0), theme::color(theme::ON_ACCENT), 0);
    }
    kit::taps(c, choice_tap, reinterpret_cast<void *>(i));
  };
}

// The row that opens one of the two lists, with what is chosen in it.
PageRow select_row(Menu menu) {
  return [menu](int x, int y, int w, int h) {
    const auto select = select_of(menu);
    const char *now = select.chosen >= 0 ? select.list[select.chosen].word.c_str() : "";
    auto *c = page_row(x, y, w, h, select.glyph, select.name, now, true, nullptr, nullptr);
    kit::taps(
        c, [](lv_event_t *e) { page_menu(static_cast<Menu>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)))); },
        reinterpret_cast<void *>(static_cast<uintptr_t>(menu)));
  };
}

PageRow switch_row(size_t i) {
  return [i](int x, int y, int w, int h) {
    const auto &s = pg.data->switches[i];
    auto *c = page_row(x, y, w, h, icon_of(s), s.name, "", false, &pg.discs[i], &pg.states[i]);
    lv_obj_add_event_cb(c, page_switch, LV_EVENT_ALL, reinterpret_cast<void *>(i));
  };
}

std::vector<PageRow> page_rows() {
  const auto &d = *pg.data;
  std::vector<PageRow> rows;
  if (pg.menu != REST) {
    for (size_t i = 0; i < select_of(pg.menu).list.size(); ++i) rows.push_back(choice_row(i));
    return rows;
  }
  for (auto menu : {MODES, POSITIONS})
    if (!select_of(menu).list.empty()) rows.push_back(select_row(menu));
  for (size_t i = 0; i < d.switches.size(); ++i)
    if (pg.all || !on_main(d.switches[i])) rows.push_back(switch_row(i));
  return rows;
}

// Where a finger of a test finds the page's first row and its back key.
void page_log(const std::string &title, size_t rows, int pages, int first_y) {
  const auto back = detail_bar::back_slot(pg.root);
  ESP_LOGI(TAG, "page of %s: %s, %d rows, page %d of %d, first %d,%d, back %d,%d", pg.entity.c_str(), title.c_str(),
           static_cast<int>(rows), pg.page + 1, pages, overlay_card::screen_width() / 2, first_y,
           back.x + back.w / 2 + (int) lv_obj_get_style_pad_left(pg.root, LV_PART_MAIN), back.y + back.h / 2);
}

// Every row a card, as many as the glass holds above the pager.
void page_draw() {
  if (!pg.root) return;
  if (auto next = data_for(pg.entity)) pg.data = next;
  lv_obj_clean(pg.root);
  pg.discs.clear();
  pg.states.clear();
  if (!pg.data) {
    page_close(false);
    return;
  }
  const size_t switches = pg.data->switches.size();
  pg.discs.assign(switches, nullptr);
  pg.states.assign(switches, nullptr);
  if (pg.own.size() != switches) pg.own.assign(switches, -1);
  const std::string title = pg.menu == REST ? pg.name : select_of(pg.menu).name;
  detail_bar::make(pg.root, title, {detail_bar::BACK, page_back});
  const auto rows = page_rows();
  const int count = static_cast<int>(rows.size());
  const auto em = effects_page::screen_metrics();
  const int top = detail_bar::bottom() + em.gap, room = em.height - top - em.pad,
            h = std::max(ui::touch_min(), em.row_h + ui::px(ui::large() ? 18 : 10)), step = h + em.gap;
  auto fit = [&](int room) { return std::max(1, (room + em.gap) / step); };
  int per = fit(room), pages = 1;
  if (count > per) {
    per = fit(room - page_bar::height());
    pages = (count + per - 1) / per;
  }
  pg.page = std::min(pg.page, pages - 1);
  const int first = pg.page * per;
  for (int i = first; i < std::min(count, first + per); ++i)
    rows[i](em.pad, top + (i - first) * step, em.width - 2 * em.pad, h);
  if (pages > 1) page_bar::show(page_bar::make(pg.root, page_step), pg.page, pages);
  page_paint();
  page_log(title, rows.size(), pages, top + h / 2);
}

// The app's next message while the page is open: a new block draws it again, a finger's states squared.
void page_follow(lv_timer_t *) {
  if (!pg.root) return;
  auto next = data_for(pg.entity);
  if (!next || next == pg.data) return;
  pg.data = next;
  pg.own.assign(next->switches.size(), -1);
  if (lv_indev_get_active_obj()) {
    page_paint();
    return;
  }  // a finger is on it: the rows stay
  page_draw();
}

void page_open(const std::string &entity, bool all) {
  pg.entity = entity;
  pg.name = camera_name;
  pg.all = all;
  lv_async_call(
      [](void *) {
        const std::string entity = pg.entity, name = pg.name;
        const bool all = pg.all;
        camera_close();
        pg = Page{};
        pg.entity = entity;
        pg.name = name;
        pg.all = all;
        pg.data = data_for(entity);
        if (!pg.data) return;
        pg.root = effects_page::page_root();
        pg.watch = lv_timer_create(page_follow, WATCH_MS, nullptr);
        page_draw();
      },
      nullptr);
}

// The key to the page of the rest, beside the sound key at the right of the bar, as a light's lamps key stands beside
// its sparkles key; the name keeps the room between the back key and the two. `all`: without a panel, the page holds
// the panel's parts as well.
void reopen(const std::string &entity, bool bare) {
  bare_next = bare ? entity : std::string();
  static std::string pending;
  pending = entity;
  lv_async_call([](void *) { camera_open(pending, camera_name, -1, ""); }, nullptr);
}

void full_key(lv_obj_t *root, bool exit) {
  const auto slot = detail_bar::right_slot(root, bar_count++);
  const lv_event_cb_t in = [](lv_event_t *) { reopen(view.entity, true); },
                      out = [](lv_event_t *) { reopen(bare_now, false); };
  kit::key(root, {.at = slot, .icon = exit ? FULL_EXIT : FULL, .on_tap = exit ? out : in});
}

void rest_key(lv_obj_t *root, bool all) {
  view.all_on_page = all;
  if (!(all ? view.data->any() : rest_count(*view.data) > 0)) return;
  const auto slot = detail_bar::right_slot(root, bar_count++);
  view.rest_key = kit::key(
      root, {.at = slot, .icon = TUNE, .on_tap = [](lv_event_t *) { page_open(view.entity, view.all_on_page); }});
  if (camera_title) detail_bar::place_title(camera_title, root, bar_count + 1);
}
}  // namespace

bool wanted(const std::string &entity) { return bare_next != entity && data_for(entity) != nullptr; }
void bare(lv_obj_t *root, const std::string &entity) {
  if (bare_next != entity) {
    bare_next.clear();
    return;
  }
  bare_next.clear();
  bare_now = entity;
  bar_count = 0;
  full_key(root, true);
  if (camera_title) detail_bar::place_title(camera_title, root, bar_count + 1);
}

// The bar's back key: a camera in fullscreen gets its panel back; the panel itself has no pages (the rest is a page
// over the glass), so its back key closes the view.
bool back() {
  if (bare_now.empty()) return false;
  reopen(bare_now, false);
  return true;
}

bool page_shown() { return pg.root != nullptr; }
bool shown() { return view.panel != nullptr || !bare_now.empty(); }
// The privacy room holds the picture's room: the camera sends nothing, and a live stream there would write its last
// pictures over the room past LVGL (the PPA's, never under a part of LVGL), so the view's stream ends and waits.
// A camera under its privacy mode is unavailable in Home Assistant (a Reolink): its tile still opens, into the privacy
// room, as the one way back on the screen.
bool opens_resting(const std::string &entity) {
  auto d = data_for(entity);
  return d && d->privacy && d->has_privacy() && d->panel;
}

bool resting() { return view.panel != nullptr && view.privacy != nullptr; }
// The picture's own room: beside or above the panel, or in fullscreen the glass under the bar. Nothing of LVGL lies on
// it either way: the bar keeps its keys on the view's black, the picture (and a live stream's PPA) its room.
live_view::Rect area() {
  if (view.panel) {
    const auto &r = view.plan.picture;
    return {r.x, r.y, r.w, r.h};
  }
  const int top = detail_bar::bottom();
  return {0, top, overlay_card::screen_width(), overlay_card::screen_height() - top};
}

void build(lv_obj_t *root, const std::string &entity) {
  closing();
  view.data = view.source = data_for(entity);
  if (!view.data) return;
  view.entity = entity;
  view.root = root;
  view.zoom = view.data->zoom_value;
  const bool large = ui::large();
  camera_controls::Metrics m;
  m.width = overlay_card::screen_width();
  m.height = overlay_card::screen_height();
  const auto bar = detail_bar::metrics();
  m.top = detail_bar::bottom() + bar.gap;
  m.margin = bar.x;
  m.gap = ui::px(large ? 12 : 8);
  m.touch = ui::touch_min();
  m.row = row_h();
  m.mm40 = ui::mm(40);
  m.mm56 = ui::mm(56);
  m.pad_least = std::max(ui::mm(22), 3 * ui::touch_min());
  view.plan = camera_controls::plan(m, *view.data);
  const auto &d = *view.data;
  const bool own = d.can_move() || d.can_zoom() || d.has_privacy();
  if (!own || !view.plan.fits) {
    // Nothing for the panel (a camera with switches alone), or glass too small for a pad and a row: the picture
    // keeps the view, and everything is on the page of the rest, its key in the bar.
    if (own)
      ESP_LOGI(TAG, "no room for the panel of %s (%dx%d, top %d, gap %d, touch %d, row %d, pad least %d)",
               entity.c_str(), m.width, m.height, m.top, m.gap, m.touch, m.row, m.pad_least);
    rest_key(root, true);
    return;
  }
  const auto &p = view.plan;
  view.panel = kit::box(root, {.at = {p.panel.x, p.panel.y, p.panel.w, p.panel.h}, .radius = ui::px(large ? 16 : 10)});
  detail_bar::hazy(view.panel, theme::hex(theme::CAMERA_INK));
  lv_obj_add_flag(view.panel, LV_OBJ_FLAG_CLICKABLE);  // a finger beside a key is no tap on the page
  if (!p.pad.empty()) build_pad(p.pad);
  if (!p.zoom.empty()) zoom_column(p.zoom);
  view.list = kit::room(root, p.list);
  lv_obj_add_flag(view.list, LV_OBJ_FLAG_CLICKABLE);  // paged, never scrolled
  view.own.assign(view.data->switches.size(), -1);
  rest_key(root, false);
  // The fullscreen key beside the others: the picture over the whole glass for a good look.
  full_key(root, false);
  if (camera_title) detail_bar::place_title(camera_title, root, bar_count + 1);  // and the sound key beside them
  build_list();
  // The spinner and the note of the view stand in the picture's room.
  if (camera_spinner)
    lv_obj_align(camera_spinner, LV_ALIGN_TOP_LEFT, p.picture.x + (p.picture.w - lv_obj_get_width(camera_spinner)) / 2,
                 p.picture.y + (p.picture.h - lv_obj_get_height(camera_spinner)) / 2);
  if (camera_note) {
    lv_obj_set_width(camera_note, p.picture.w);
    lv_obj_set_style_text_align(camera_note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(camera_note, LV_ALIGN_TOP_LEFT, p.picture.x, p.picture.y + p.picture.h / 2);
  }
  view.watch = lv_timer_create(follow, WATCH_MS, nullptr);
  const auto rest = detail_bar::right_slot(root, 0), home = detail_bar::back_slot(root);
  const auto full = detail_bar::right_slot(root, view.rest_key ? 1 : 0);
  ESP_LOGI(TAG, "full %d,%d", full.x + full.w / 2, full.y + full.h / 2);
  ESP_LOGI(TAG, "panel for %s: picture %dx%d, panel %s, box %d,%d,%d,%d, pad %d,%d,%d, rest %d,%d, back %d,%d",
           entity.c_str(), p.picture.w, p.picture.h, p.beside ? "beside" : "under", p.panel.x, p.panel.y, p.panel.w,
           p.panel.h, p.pad.x, p.pad.y, p.pad.w, view.rest_key ? rest.x + rest.w / 2 : -1,
           view.rest_key ? rest.y + rest.h / 2 : -1, home.x + home.w / 2, home.y + home.h / 2);
}

void picture_shown(lv_obj_t *picture) {
  if (!picture || !shown()) return;
  const auto *src = static_cast<const lv_image_dsc_t *>(lv_image_get_src(picture));
  if (!src) return;
  const auto r = area();
  lv_obj_align(picture, LV_ALIGN_TOP_LEFT, r.x + (r.w - static_cast<int>(src->header.w)) / 2,
               r.y + (r.h - static_cast<int>(src->header.h)) / 2);
  lv_obj_move_background(picture);
}

int bar_keys() { return bar_count; }
void closing() {
  bare_now.clear();
  bar_count = 0;
  stop_moving();
  if (view.watch) lv_timer_delete(view.watch);
  // Its parts go with the view's root.
  view = View{};
}

}  // namespace camera_panel
}  // namespace runtime_tiles
#endif
