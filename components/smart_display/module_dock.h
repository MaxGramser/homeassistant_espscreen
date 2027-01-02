// The Dock (module dock, tier full; docs/MODULES.md): the pages as icons with their names on a floating shelf at the
// foot of the glass, the page on the glass on a patch of its own. A tap goes to a page, and the patch glides there.
//
// One shelf, in two places:
//  * over the page, brought up from the bottom edge by a finger or by a tap on the page dots, on every glass. The page
//    dims behind it; a tap beside it or a drag down puts it away. A lite screen goes home on that swipe and compiles
//    none of this.
//  * under the tiles, always there, on a glass larger than 4 inches whose setting "Dock always visible" is on. It
//    stands in the place of the page bar, and the tiles leave it room (place_page_lvgl.h, Foot).
//
// How wide it is, where it stands and how many pages show is dock_layout.h's; where its pages go under a finger and how
// the patch glides is dock_motion.h's, both tested on every glass. This file draws the shelf and hears the finger.
// Only what moves is drawn: the shelf on its way up, or the pages on it. Over the page it rides on the finger as an iOS
// sheet does and goes on at its speed when let go (screen_motion::settle); the dim behind it changes in one step, on
// the pixels that are on the glass where a board has a frame buffer (dim_on_glass), else through LVGL (dim).
//
// Included by runtime_tiles.h where the touch code needs it. ESPHome also puts every header of the component into
// main.cpp on its own: there the site is not defined and this file is empty.
#if defined(SD_MOD_DOCK) && defined(SMART_DISPLAY_MODULE_SITE) && !defined(SMART_DISPLAY_MODULE_DOCK)
#define SMART_DISPLAY_MODULE_DOCK
#include "dock_layout.h"
#include "dock_motion.h"
#include "kit.h"
#include "screen_motion.h"
namespace dock {
using namespace runtime_tiles;
using dock_layout::Kind;

// ---- The shelf ----
struct Shelf {
  lv_obj_t *panel = nullptr, *belt = nullptr, *patch = nullptr;
  std::array<lv_obj_t *, 2> fades{}, keys{};  // left and right; none where the glass or the layout has none
  dock_layout::Shelf l;
  std::vector<int> pages;
  int at = 0, to = 0;  // how far the pages have gone by, and where they are going
  int here = -1;       // which of them is on the glass
  dock_motion::Patch from, goal;
  dock_motion::Belt belt_rule() const { return {l.cell, l.step, l.most()}; }
};

// `root` is the page's dim with the shelf over it; `leaving` the one on its way out, which a new one deletes at once.
inline Shelf over, standing;
inline lv_obj_t *root = nullptr, *leaving = nullptr, *stand_room = nullptr;
inline int way = 0;  // from its place over the page to off the glass

constexpr uint32_t RISE_MS = 260, LEAVE_MS = 200, BACK_MS = 200, SETTLE_MS = 260;
constexpr uint32_t SHORTEST_MS = 120;  // however little of the way is left
constexpr uint32_t BELT_MS = 420, BELT_SHORTEST_MS = 180, GLIDE_MS = 340;
constexpr lv_opa_t DIM = LV_OPA_50;
// How strong the dim stands over the page: DIM where the glass shows a shade, and solid on a glass of ink, where half
// a black is a raster through every word under it (theme::solid).
inline lv_opa_t dim_of(bool on) { return on ? theme::solid(DIM) : LV_OPA_TRANSP; }

inline bool open() { return root != nullptr; }

// ---- Its pages ----
inline dock_layout::Glass glass_now() {
  const lv_font_t *icons = tile_icon_font(), *mini = mini_icon_font ? mini_icon_font : icons;
  return {overlay_card::screen_width(),
          overlay_card::screen_height(),
          grid_margin,
          tile_grid ? static_cast<int>(lv_obj_get_style_pad_column(tile_grid, LV_PART_MAIN)) : grid_margin,
          static_cast<int>(grid.columns),
          static_cast<int>(lv_font_get_line_height(icons)),
          static_cast<int>(lv_font_get_line_height(mini)),
          static_cast<int>(lv_font_get_line_height(small_font))};
}

// The pages it shows: every page of the swipe (a detail page, left out of it, is reached by its tile) that its page
// settings leave in the Dock.
inline std::vector<int> pages_shown() {
  std::vector<int> shown;
  for (int i = 0; i < static_cast<int>(page_count()); ++i)
    if (model.page_data.in_dock(i)) shown.push_back(i);
  return shown;
}

// A page's icon: the one its page settings or the app gave it (docs/PAGES.md), else, from an app that sends none, the
// house for the first page and the first tile's own for another.
inline std::string icon_of(int page, const lv_font_t *font) {
  constexpr uint32_t HOUSE = 0xF02DC;
  const auto &records = model.page_data.records;
  const std::string given =
      kit::glyph_in(font, static_cast<size_t>(page) < records.size() ? records[page].icon : 0, "");
  if (!given.empty()) return given;
  if (page > 0) {
    std::array<Placement, TILES_MAX> placement;
    place(model, placement);
    for (size_t i = 0; i < model.count; ++i)
      if (placement[i].page == page) return icon_for(model.tiles[i]);
  }
  return kit::glyph_in(font, HOUSE, "");
}

// ---- After each drawing of the glass ----
inline dock_motion::Pace pace;
inline bool stepped = false, glide_waits = false, leave_waits = false;
inline void drawn();
inline bool moving();

inline uint32_t drawing_from = 0;

inline void watch_glass() {
  static bool hooked = false;
  if (std::exchange(hooked, true)) return;
  auto *display = lv_display_get_default();
  lv_display_add_event_cb(
      display, [](lv_event_t *) { drawing_from = esphome::millis(); }, LV_EVENT_REFR_START, nullptr);
  lv_display_add_event_cb(display, [](lv_event_t *) { drawn(); }, LV_EVENT_REFR_READY, nullptr);
}

// Something of the Dock sets off: from here its pace counts (drawn).
inline void sets_off() {
  watch_glass();
  // One that stood still since its last drawing starts a count of its own.
  if (!moving()) pace = {};
  if (!pace.frames) pace.drawn(esphome::millis());
}

// A page's name: its own title. Without one its top bar says the screen's, which only the Home page may take here: a
// row of pages that all bear the screen's name tells none of them apart.
inline std::string name_of(int page) {
  const auto &records = model.page_data.records;
  const bool own = static_cast<size_t>(page) < records.size() && !records[page].title.empty();
  if (own || page == home_page()) {
    const std::string name = model.title_of(page);
    if (!name.empty()) return name;  // a screen without a name of its own has none to give
  }
  return fill(txt::tile_page, "n", page + 1);
}

inline Shelf *shelf_of(void *part) { return static_cast<Shelf *>(lv_obj_get_user_data(static_cast<lv_obj_t *>(part))); }

// The pages `at` pixels on. A page cut by an edge fades out there, as much as it is cut; whole ones stand clear.
inline void set_belt(void *belt, int32_t at) {
  auto *s = shelf_of(belt);
  if (s->belt != belt) return;  // of a shelf on its way out
  s->at = at;
  stepped = true;
  lv_obj_set_style_translate_x(s->belt, -at, 0);
  for (int side = 0; side < 2; ++side) {
    auto *fade = s->fades[side];
    if (!fade) continue;
    const int edge = side ? at + s->l.window : at, cell = s->l.cell;
    const int cut = edge <= 0 || edge >= s->l.belt() ? 0 : std::min(edge % cell, cell - edge % cell);
    const auto opa = static_cast<lv_opa_t>(std::min(255, cut * 510 / cell));
    lv_obj_set_style_bg_main_opa(fade, side ? LV_OPA_TRANSP : opa, 0);
    lv_obj_set_style_bg_grad_opa(fade, side ? opa : LV_OPA_TRANSP, 0);
  }
}

// The pages go to `to`, at the speed a finger let them go (px a second, on positive).
inline void run_belt(Shelf &s, int to, int speed = 0) {
  s.to = to;
  for (int side = 0; side < 2; ++side) page_bar::enable(s.keys[side], side ? to < s.l.most() : to > 0);
  lv_anim_delete(s.belt, set_belt);
  if (to == s.at) return;
  if (screen_motion::rests()) return set_belt(s.belt, to);
  sets_off();
  screen_motion::settle(s.belt, set_belt, s.at, to, to < s.at ? -speed : speed, s.l.window, BELT_SHORTEST_MS, BELT_MS);
}

inline void leaf(int direction) {
  auto &s = root ? over : standing;
  if (!s.belt) return;
  run_belt(s, dock_motion::leaf(s.belt_rule(), s.to, direction));
  ESP_LOGI("dock", "leafs to %d of %d px", s.to, s.l.most());
}

inline void set_patch(void *patch, int32_t ms) {
  auto *s = shelf_of(patch);
  if (s->patch != patch) return;
  const auto now = dock_motion::glide(s->from, s->goal, ms, GLIDE_MS);
  stepped = true;
  lv_obj_set_x(s->patch, now.left);
  lv_obj_set_width(s->patch, now.right - now.left);
}

inline void glide(Shelf &s) {
  lv_anim_delete(s.patch, set_patch);
  if (screen_motion::rests()) return set_patch(s.patch, GLIDE_MS);
  sets_off();
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, s.patch);
  lv_anim_set_exec_cb(&a, set_patch);
  lv_anim_set_values(&a, 0, GLIDE_MS);
  lv_anim_set_duration(&a, GLIDE_MS);
  screen_motion::start(&a);
}

// The page on the glass is `page`: its icon and name in ink, and its place for the patch. The caller lets the patch
// go there (glide); a page the Dock leaves out has none.
inline bool mark(Shelf &s, int page) {
  const auto found = std::find(s.pages.begin(), s.pages.end(), page);
  const int here = found == s.pages.end() ? -1 : static_cast<int>(found - s.pages.begin());
  if (here == s.here) return false;
  const int before = std::exchange(s.here, here);
  for (int i : {before, here}) {
    if (i < 0) continue;
    auto *item = lv_obj_get_child(s.belt, i + 1);  // after the patch
    for (uint32_t part = 0; part < lv_obj_get_child_count(item); ++part)
      lv_obj_set_style_text_color(lv_obj_get_child(item, part), theme::color(i == here ? theme::INK : theme::MUTED), 0);
  }
  set_hidden(s.patch, here < 0);
  if (here < 0) return false;
  s.goal = {here * s.l.cell, (here + 1) * s.l.cell};
  // From where it is now, also in the middle of its way; one that was away is there at once.
  const int left = lv_obj_get_style_x(s.patch, LV_PART_MAIN);
  s.from = before < 0 ? s.goal : dock_motion::Patch{left, left + (int) lv_obj_get_style_width(s.patch, LV_PART_MAIN)};
  return true;
}

inline lv_point_t point() {
  lv_point_t p{0, 0};
  if (auto *indev = lv_indev_active()) lv_indev_get_point(indev, &p);
  return p;
}

inline void pick(lv_event_t *e);
inline void on_drag(lv_event_t *e);

// Whether a page's item says that it locks: the screen's own lock. The editor's preview, which locks nothing, says it
// of the pages it was told (web/wasm/settings_transport.h).
inline bool (*says_lock)(int page) = lock_view::page_locks;

inline void make_item(Shelf &s, int index, const lv_font_t *icons) {
  const auto &l = s.l;
  const int page = s.pages[index];
  auto *item = kit::room(s.belt, {index * l.cell, 0, l.cell, l.h - 2 * l.pad});
  lv_obj_set_clickable(item, true);
  lv_obj_set_event_bubble(item, true);
  lv_obj_set_style_opa(item, LV_OPA_60, LV_STATE_PRESSED);
  lv_obj_add_event_cb(item, pick, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(page)));
  auto *icon = kit::icon(item, icon_of(page, icons), {.font = icons, .ink = theme::MUTED});
  lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, l.icon_y - l.pad);
  // A page that asks the code (docs/LOCK.md) says so before a finger goes there: a small lock at the icon's shoulder.
  if (says_lock(page)) {
    auto *lock = kit::icon(item, tile_icon::utf8(header_bar::LOCK_ICON),
                           {.font = mini_icon_font ? mini_icon_font : icons, .ink = theme::MUTED});
    lv_obj_align_to(lock, icon, LV_ALIGN_OUT_RIGHT_TOP, -ui::px(3), -ui::px(4));
  }
  const int air = std::max(2, l.pad / 2);
  kit::words(item, name_of(page),
             {.x = air,
              .y = l.name_y - l.pad,
              .w = l.cell - 2 * air,
              .font = small_font,
              .ink = theme::MUTED,
              .align = LV_TEXT_ALIGN_CENTER});
}

// An arrow in the room `at` of `parent`, its chevron `off` from the middle of it.
inline lv_obj_t *arrow(lv_obj_t *parent, const kit::Rect &at, bool left, int off) {
  auto *key = page_bar::half(parent, at.x, at.y, at.w, at.h, left, 0, leaf);
  if (auto *chevron = page_bar::glyph(key)) lv_obj_align(chevron, LV_ALIGN_CENTER, off, 0);
  return key;
}

// The shelf's own tone, so it is told from the tiles at a glance: as a phone's dock is a pane between the wallpaper and
// what lies on it. In the light look it lies between the page and a tile, and the page on the glass has a tile's white;
// in the dark look it is a little lighter than a tile. A glass of ink has no such tones: paper with a line around it.
struct Tones {
  kit::Colour ground, patch, line;
};

inline Tones tones() {
  if (screen_motion::still()) return {theme::RAISED, theme::TRACK, theme::RAISED_LINE};
  const uint32_t card = theme::hex(theme::CARD), track = theme::hex(theme::TRACK);
  if (theme::dark) return {theme::mix(track, card, 150), theme::mix(theme::hex(theme::INK), track, 28), theme::TRACK};
  return {theme::mix(card, theme::hex(theme::PAGE), 115), theme::CARD, theme::LINE};
}

// ---- A finger beside the pages ----
// The pages leave an edge of the shelf free around them, and the shelf floats a little off the foot of the glass. A
// finger that means a page often comes down there: of 41 taps on a D1001 twelve fell under the shelf, and of 50 later
// ones seven on its edge, a strip of 7 px. The page or the key above the finger hears it all, a press, its drag and its
// tap, so the shelf has no spot that does nothing.
inline lv_obj_t *aimed = nullptr;

inline lv_obj_t *above(const Shelf &s, int x) {
  lv_area_t a;
  for (auto *key : s.keys) {
    if (!key) continue;
    lv_obj_get_coords(key, &a);
    if (x >= a.x1 && x <= a.x2) return key;
  }
  lv_obj_get_coords(s.panel, &a);
  const int page = s.l.page_at(x - a.x1, s.at);
  return page < 0 ? nullptr : lv_obj_get_child(s.belt, page + 1);  // after the patch
}

inline void hand_over(lv_event_t *e) {
  if (lv_event_get_target(e) != lv_event_get_current_target(e)) return;  // a page's own, on its way up
  const auto code = lv_event_get_code(e);
  const auto &s = *static_cast<Shelf *>(lv_event_get_user_data(e));
  if (code == LV_EVENT_PRESSED) aimed = s.panel ? above(s, point().x) : nullptr;
  if (aimed) lv_obj_send_event(aimed, code, lv_event_get_param(e));
}

inline void hand_over_from(lv_obj_t *part, Shelf &s) {
  lv_obj_set_clickable(part, true);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_CLICKED})
    lv_obj_add_event_cb(part, hand_over, code, &s);
}

// The shelf at `x`, `y` of `parent`, its pages in place and `page` the one on the glass.
inline void make(Shelf &s, lv_obj_t *parent, const dock_layout::Shelf &l, std::vector<int> pages, int page, int x,
                 int y) {
  const Tones tone = tones();
  s = Shelf{};
  s.l = l;
  s.pages = std::move(pages);
  s.panel = kit::box(
      parent, {.at = {x, y, l.w, l.h}, .ground = tone.ground, .radius = l.corner, .line = tone.line, .stands = true});
  // Its hairline takes no room of what stands on it: LVGL counts a border as padding, so the parts step back by it.
  const int edge = lv_obj_get_style_border_width(s.panel, LV_PART_MAIN);
  hand_over_from(s.panel, s);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
    lv_obj_add_event_cb(s.panel, on_drag, code, &s);
  // The pages' window is as high as the patch and so lies wholly on the shelf, clear of its round corners: LVGL then
  // begins each drawing of them at the shelf. As high as the shelf it stood out at the corners, and every step of the
  // pages drew the dimmed page under them as well.
  const int high = l.h - 2 * l.pad;
  auto *window = kit::room(s.panel, {l.from - edge, l.pad - edge, l.window, high});
  lv_obj_set_event_bubble(window, true);
  s.belt = kit::room(window, {0, 0, l.belt(), high});
  lv_obj_set_event_bubble(s.belt, true);
  s.patch = kit::box(
      s.belt,
      {.at = {0, 0, l.cell, high}, .ground = tone.patch, .radius = std::max(2, l.corner - l.pad), .stands = true});
  lv_obj_set_user_data(s.belt, &s);
  lv_obj_set_user_data(s.patch, &s);
  set_hidden(s.patch, true);
  const lv_font_t *icons = l.large || !mini_icon_font ? tile_icon_font() : mini_icon_font;
  for (int i = 0; i < l.pages; ++i) make_item(s, i, icons);
  if (l.more && !screen_motion::still())
    for (int side = 0; side < 2; ++side) {
      const int wide = l.cell / 2;
      auto *fade =
          kit::box(s.panel, {.at = {l.from - edge + side * (l.window - wide), l.pad - edge, wide, l.h - 2 * l.pad},
                             .ground = tone.ground});
      lv_obj_set_style_bg_grad_color(fade, tone.ground.color(), 0);
      lv_obj_set_style_bg_grad_dir(fade, LV_GRAD_DIR_HOR, 0);
      s.fades[side] = fade;
    }
  if (mark(s, page)) set_patch(s.patch, GLIDE_MS);
  // The page on the glass in view, in the middle where it can be.
  const int middle = std::max(0, s.here) * l.cell - (l.window - l.cell) / 2;
  set_belt(s.belt, dock_motion::rest(s.belt_rule(), middle));
  s.to = s.at;
}

inline void enable_keys(Shelf &s) { run_belt(s, s.at); }

// ---- Below the shelf ----
// The strip of `parent` from `y` down, `h` high, under the shelf `s`.
inline void make_foot(Shelf &s, lv_obj_t *parent, int y, int h) {
  if (h <= 0) return;
  hand_over_from(kit::room(parent, {0, y, glass_now().w, h}), s);
}

// ---- Over the page ----
// The dim on the pixels that are on the glass, past LVGL (screen_motion::dim): LVGL keeps no picture of what it drew,
// so to dim the page it would draw every tile again, tens of milliseconds in which the shelf stands still and no
// finger is read. LVGL then learns the new dim with its invalidation off, so it goes on drawing what changes under the
// dim as it should and draws nothing now. The shelf's own rectangle is left alone; only its rounded corners, where the
// page shows, are drawn again, and so is whatever lies over the dim. False when the glass cannot (no frame buffer, a
// stream writing it).
inline bool dim_on_glass(bool on) {
  if (!root || !over.panel) return false;
  const lv_opa_t opa = dim_of(on);
  if (lv_obj_get_style_bg_opa(root, LV_PART_MAIN) == opa) return true;
  lv_obj_update_layout(lv_layer_top());
  lv_area_t a;
  lv_obj_get_coords(over.panel, &a);  // where it stands now, its translation included
  const glass::Rect keep{a.x1, a.y1, lv_area_get_width(&a),
                         std::min<int>(overlay_card::screen_height(), a.y2 + 1) - a.y1};
  if (!screen_motion::dim(root, DIM, keep, on)) return false;
  screen_motion::quietly(root, [&] { lv_obj_set_style_bg_opa(root, opa, 0); });
  const int r = over.l.corner;
  for (lv_area_t c :
       {lv_area_t{a.x1, a.y1, a.x1 + r - 1, a.y1 + r - 1}, lv_area_t{a.x2 - r + 1, a.y1, a.x2, a.y1 + r - 1},
        lv_area_t{a.x1, a.y2 - r + 1, a.x1 + r - 1, a.y2}, lv_area_t{a.x2 - r + 1, a.y2 - r + 1, a.x2, a.y2}})
    lv_obj_invalidate_area(root, &c);
  return true;
}

// While the shelf moves only the shelf is drawn: the dim behind it is a full-glass layer, and a dim that changed on
// every frame had the software renderer draw the whole glass, every tile under it, for every frame of the way. So the
// glass dims in one step, and clears in one step before the shelf leaves: on the glass itself where it can, else
// through LVGL, a whole redraw that waits until the shelf stands open.
inline void dim(bool on) {
  if (!root) return;
  const lv_opa_t opa = dim_of(on);
  if (lv_obj_get_style_bg_opa(root, LV_PART_MAIN) == opa || dim_on_glass(on)) return;
  lv_obj_set_style_bg_opa(root, opa, 0);
}

inline void settled(lv_anim_t *) { dim(true); }
// The shelf `v` pixels below its place. The page bar under it goes when the shelf comes to lie over it, and is back
// when the shelf has left it, so nothing of the bar peeps out around the shelf.
inline void set_rise(void *o, int32_t v) {
  stepped = true;
  lv_obj_set_style_translate_y(static_cast<lv_obj_t *>(o), v, 0);
  cover_page_bar(way - v > page_bar::band);
}

inline int risen() { return lv_obj_get_style_translate_y(over.panel, LV_PART_MAIN); }

// The rest of the way after a finger let go, starting at its speed: `speed` in px a second, down positive.
inline void carry(int32_t from, int32_t to, int speed, uint32_t longest, lv_anim_completed_cb_t done = nullptr) {
  sets_off();
  screen_motion::settle(over.panel, set_rise, from, to, to < from ? -speed : speed, way, SHORTEST_MS, longest, done);
}

// The shelf is off the glass: it goes.
inline void gone(lv_anim_t *a) {
  auto *o = lv_obj_get_parent(static_cast<lv_obj_t *>(a->var));
  if (o == leaving) leaving = nullptr;
  cover_page_bar(false);
  // Its layer lies over the whole glass and shows nothing any more, so it goes without a drawing: deleting it in sight
  // drew the whole page again, 120 to 170 ms on a D1001.
  screen_motion::quietly(o, [&] { lv_obj_set_hidden(o, true); });
  lv_obj_delete_async(o);
}

inline void drop_leaving() {
  leave_waits = false;
  if (!leaving) return;
  lv_obj_delete(leaving);  // with every animation on it
  leaving = nullptr;
}

// The finger that opened the Dock from the bottom edge carries it for the rest of its touch: the shelf's top stays
// under it, as a phone's sheet does. Fed from the touchscreen's own reports (touch_input::edge_move), not from LVGL,
// which waits for the release after an edge swipe.
struct Lift {
  bool on = false;
  int start_y = 0, last_y = 0, speed = 0;  // speed in px a second, down positive
  uint32_t last_ms = 0;
};

inline Lift lift;
inline bool lifting() { return lift.on && root; }

// Down and off the glass from wherever the shelf is now, at the speed the finger let it go (px a second, down
// positive): the dim goes at once, then only the shelf moves.
inline void close_at(int speed, bool after_page = false) {
  lift.on = false;
  if (!root) return;
  drop_leaving();
  dim(false);
  leaving = std::exchange(root, nullptr);
  lv_obj_set_clickable(leaving, false);
  lv_anim_delete(over.panel, set_rise);
  lv_obj_set_clickable(over.panel, false);
  if (after_page && !screen_motion::still()) {
    leave_waits = true;
    watch_glass();
    lv_obj_invalidate(over.panel);  // so there is a drawing to wait for, also when the page was already there
    return;
  }
  carry(risen(), way, speed, LEAVE_MS, gone);
}

inline void close() { close_at(0); }

// ---- A finger on the shelf ----
// Sideways takes the pages along, down puts a shelf over the page away; which of the two is settled once, after a
// finger's slack, and a finger that took something along never picks a page. Where nothing goes along (every page in
// view on a shelf that stands) it stays a tap, for as far as any tap may wander (touch_input::TAP_SLACK_MM). The speed
// is that of its last moment (dock_motion::Trace).
struct Drag {
  bool down = false, moved = false, sideways = false, away = false;
  int start_x = 0, start_y = 0, belt = 0;
  dock_motion::Trace x, y;
};

inline Drag drag;

inline void take(Shelf &s, const lv_point_t &p) {
  drag = Drag{};
  drag.down = true;
  drag.start_x = p.x;
  drag.start_y = p.y;
  drag.x.start(lv_tick_get(), p.x);
  drag.y.start(lv_tick_get(), p.y);
  // Pages on their way stop under the finger, and that touch is no tap.
  if (s.at == s.to) return;
  lv_anim_delete(s.belt, set_belt);
  drag.moved = drag.sideways = true;
  drag.belt = s.at;
}

inline void drag_on(Shelf &s, const lv_point_t &p) {
  drag.x.add(lv_tick_get(), p.x);
  drag.y.add(lv_tick_get(), p.y);
  const int dx = p.x - drag.start_x, dy = p.y - drag.start_y;
  if (!drag.moved) {
    if (std::max(std::abs(dx), std::abs(dy)) <= dock_motion::slack()) return;
    // A hand's flick slants: only a finger that goes down more than sideways puts the shelf away.
    drag.away = &s == &over && dy > std::abs(dx);
    drag.sideways = !drag.away && s.l.more && std::abs(dx) > std::abs(dy) / 2;
    drag.moved = drag.away || drag.sideways;
    if (!drag.moved) return;
    if (drag.away) lv_anim_delete(s.panel, set_rise);
    // From here the pages go with the finger, without a jump over the slack.
    drag.start_x = drag.sideways ? p.x : drag.start_x;
    drag.belt = s.at;
    return;
  }
  if (drag.sideways) set_belt(s.belt, dock_motion::give(s.belt_rule(), drag.belt - dx, ui::mm(12)));
  if (drag.away) set_rise(s.panel, std::max(0, dy));
}

inline void let_go(Shelf &s, const lv_point_t &p) {
  const uint32_t now = lv_tick_get();
  if (drag.sideways) {
    const int speed = -drag.x.speed(now), at = drag.belt - (p.x - drag.start_x);
    const int to = dock_motion::land(s.belt_rule(), drag.belt, at, speed);
    ESP_LOGI("touch", "dock: pages let go at %d px (%d px/s), to %d of %d", at, speed, to, s.l.most());
    run_belt(s, to, speed);
  }
  if (!drag.away) return;
  // Where the finger let go counts too: a panel read seldom may have reported only the start of the drag.
  const int down = std::max<int>(risen(), p.y - drag.start_y), speed = drag.y.speed(now);
  if (down > way / 4 || speed > ui::mm(150)) {  // a flick is some 15 cm a second, whatever the glass
    ESP_LOGI("touch", "dock: dragged away");
    return close_at(speed);
  }
  ESP_LOGI("touch", "dock: drag of %d px back (%d px/s)", down, speed);
  carry(risen(), 0, speed, BACK_MS);
}

inline void on_drag(lv_event_t *e) {
  auto &s = *static_cast<Shelf *>(lv_event_get_user_data(e));
  if (!s.panel || (&s == &over && !root)) return;
  if (lv_event_get_target(e) == s.panel) return;  // handed over, and heard again from the page it means
  const auto code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) return take(s, point());
  if (!drag.down) return;
  if (code == LV_EVENT_PRESSING) return drag_on(s, point());
  drag.down = false;
  let_go(s, point());
}

inline bool glide_over = false;  // the patch of a shelf over the page has a way to go when that shelf leaves

inline void pick(lv_event_t *e) {
  auto &guard = screen_input::touch_guard;
  if (drag.moved || !guard.accept_repeat(esphome::millis(), 14)) {
    ESP_LOGI("touch", "dock: no tap, %s", drag.moved ? "the finger took the shelf along" : guard.reason().c_str());
    return;
  }
  const int page = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  ESP_LOGI("touch", "dock: page %d", page + 1);
  // The page goes on the glass under the shelf. A shelf over the page stays until it is there: drawing it took a D1001
  // some 170 ms, nearly the whole way off the glass, and the shelf went in three steps. Then the patch glides to the
  // page while the shelf leaves (drawn).
  go_to_page(page, false);
  if (!root) return;
  glide_over = mark(over, page);
  close_at(0, true);
}

inline void backdrop(lv_event_t *e) {
  if (lv_event_get_target(e) == lv_event_get_current_target(e)) close();
}

// The shelf's top at the finger: as much of it shows as the finger has come up from where it touched. Past its place it
// gives a third of the way, 5 mm at most.
inline void lift_to(int y) {
  const int rest = way - (lift.start_y - y);
  set_rise(over.panel, rest >= 0 ? std::min(rest, way) : -std::min(ui::mm(5), -rest / 3));
}

inline void lift_move(int y) {
  if (!lifting()) return;
  const uint32_t now = lv_tick_get();
  // Two reports in the same millisecond say nothing about speed; half of the last keeps one quick report from
  // deciding alone.
  if (now != lift.last_ms)
    lift.speed = (lift.speed + (y - lift.last_y) * 1000 / static_cast<int>(now - lift.last_ms)) / 2;
  lift.last_y = y;
  lift.last_ms = now;
  lift_to(y);
}

// Let go: a flick up opens it, a flick down closes it, and otherwise more than a quarter in view opens it. The rest of
// the way goes on at the finger's speed (carry), and the page dims the moment the finger lifts where the glass can.
inline void lift_release() {
  const bool carried = lifting();
  lift.on = false;
  if (!carried) return;
  const int rise = risen(), flick = ui::mm(50);
  const bool closes = lift.speed > flick || (lift.speed > -flick && rise > way * 3 / 4);
  ESP_LOGI("touch", "dock: let go at %d of %d px (%d px/s), %s", way - rise, way, lift.speed,
           closes ? "closes" : "opens");
  if (closes) return close_at(lift.speed);
  dim_on_glass(true);
  carry(rise, 0, lift.speed, SETTLE_MS, settled);
}

inline bool build(bool finger) {
  drop_leaving();
  // No Dock on this screen: the swipe goes home as it does on a lite one.
  if (!model.page_data.has_dock(page_count())) return false;
  auto shown = pages_shown();
  ESP_LOGI("dock", "shows %d of %u pages", static_cast<int>(shown.size()), page_count());
  root = kit::page(lv_layer_top(), theme::scrim(), LV_OPA_TRANSP);
  lv_obj_add_event_cb(root, backdrop, LV_EVENT_CLICKED, nullptr);
  const auto glass = glass_now();
  const auto l =
      dock_layout::shelf(glass, static_cast<int>(shown.size()), screen_motion::still() ? Kind::PAPER : Kind::OVER);
  way = glass.h - l.y;
  ESP_LOGI("dock", "shelf %d,%d %dx%d, %s", l.x, l.y, l.w, l.h, l.more ? "more pages than fit" : "every page in view");
  make(over, root, l, std::move(shown), shown_page ? *shown_page : 0, l.x, l.y);
  if (l.key) {
    over.keys = {arrow(over.panel, {0, 0, l.key, l.h}, true, 0),
                 arrow(over.panel, {l.w - l.key, 0, l.key, l.h}, false, 0)};
    enable_keys(over);
  }
  make_foot(over, root, l.y + l.h, glass.h - l.y - l.h);
  // Under a finger the shelf is where the finger is; without one (a tap on the page dots, ui_dock) it rises by itself.
  if (finger) {
    lift_to(lift.last_y);
    return true;
  }
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, over.panel);
  lv_anim_set_exec_cb(&a, set_rise);
  lv_anim_set_values(&a, way, 0);
  lv_anim_set_duration(&a, RISE_MS);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_completed_cb(&a, settled);
  set_rise(over.panel, way);
  sets_off();
  screen_motion::start(&a);
  return true;
}

// ---- Under the tiles, always there ----
inline bool other_look = false;  // in the other look, over a page that is one drawing of it, a player's cover

// What the shelf that stands was made from: made again only when that changed, so a page turn moves the patch alone.
inline std::string made_from(const std::vector<int> &pages, const dock_layout::Glass &g) {
  std::string out = std::to_string(g.w) + ',' + std::to_string(g.h) + ',' + std::to_string(g.columns) +
                    (theme::screen_dark != other_look ? ",dark" : ",light");
  for (int page : pages) {
    out += '\n' + std::to_string(page) + name_of(page) + (says_lock(page) ? "\tlock" : "\t");
    if (static_cast<size_t>(page) < model.page_data.records.size())
      out += std::to_string(model.page_data.records[page].icon);
    if (!page || model.page_data.records[page].icon) continue;
    out += icon_of(page, tile_icon_font());
  }
  return out;
}

// The Dock under the tiles for `page`, or none (place_page: every page placed, and a change of look).
inline void stand(int page) {
  static std::string made;
  if (applied_foot != Foot::DOCK || !tile_grid || !nav_number) {
    if (stand_room) lv_obj_delete(stand_room);
    stand_room = nullptr;
    standing = Shelf{};
    glide_waits = false;
    made.clear();
    return;
  }
  auto pages = pages_shown();
  const auto glass = glass_now();
  std::string from = made_from(pages, glass);
  if (!stand_room || from != made) {
    if (stand_room) lv_obj_delete(stand_room);
    made = std::move(from);
    theme::LookScope look(other_look);
    const auto l = dock_layout::shelf(glass, static_cast<int>(pages.size()), Kind::STANDS);
    auto *parent = lv_obj_get_parent(tile_grid);
    stand_room = kit::room(parent, {0, l.y, glass.w, glass.h - l.y});
    lv_obj_set_ignore_layout(stand_room, true);
    lv_obj_move_to_index(stand_room, lv_obj_get_index(nav_number) + 1);
    make(standing, stand_room, l, std::move(pages), page, l.x, 0);
    if (l.key) {
      const int off = grid_margin / 2;
      standing.keys = {arrow(stand_room, {0, 0, l.key, l.h}, true, off),
                       arrow(stand_room, {glass.w - l.key, 0, l.key, l.h}, false, -off)};
      enable_keys(standing);
    }
    make_foot(standing, stand_room, l.h, glass.h - l.y - l.h);
    ESP_LOGI("dock", "stands at %d,%d %dx%d, %d pages of %d px", l.x, l.y, l.w, l.h, l.pages, l.cell);
  } else {
    theme::LookScope look(other_look);
    glide_waits = mark(standing, page) || glide_waits;
    if (glide_waits) watch_glass();
  }
  set_hidden(stand_room, calm_look);
}

inline bool moving() {
  // Asked of what is there alone: LVGL takes no NULL here, and the editor's preview stops at one.
  const auto runs = [](lv_obj_t *part, lv_anim_exec_xcb_t step) { return part && lv_anim_get(part, step); };
  return runs(over.panel, set_rise) || runs(over.belt, set_belt) || runs(standing.belt, set_belt) ||
         runs(standing.patch, set_patch);
}

inline void drawn() {
  if (std::exchange(stepped, false) && pace.frames) {
    const uint32_t now = esphome::millis();
    pace.drawn(now, static_cast<int>(now - drawing_from));
  }
  if (pace.frames && !moving()) {
    if (pace.frames > 2)
      ESP_LOGI("dock", "moved in %d drawings over %d ms, %d a second, longest wait %d ms, drawing %d ms (most %d)",
               pace.frames - 1, pace.lasted(), pace.a_second(), pace.longest, pace.busy, pace.busiest);
    pace = {};
  }
  if (std::exchange(leave_waits, false) && leaving) {
    if (glide_over) glide(over);
    carry(risen(), way, 0, LEAVE_MS, gone);
  }
  // The patch leaves when the new page is on the glass: drawing a page takes the loop longer than the first steps of
  // the way, which nobody would see.
  if (!std::exchange(glide_waits, false) || !standing.patch) return;
  glide(standing);
  run_belt(standing, dock_motion::reveal(standing.belt_rule(), standing.at, standing.here, standing.l.window));
}

// The look of the page on the glass. A page built off the glass (warm_page) is placed and put back without the display
// hearing of it: a Dock made anew for its look stood with that page marked, and the glass kept the mark before it.
inline void look_to(bool other) {
  if (warming) return;
  if (std::exchange(other_look, other) != other && stand_room) stand(applied_page);
}

inline bool show(bool finger, int start_y, int y, uint32_t pressed_ms);
// The page dots in the middle of the tile pages' bar are a third key: a tap there opens the Dock. It lies over the
// inner ends of the two halves (the last child is hit first) and is as wide as the dots it shows (dots_fit), so all
// the rest of the bar stays the chevrons'.
// How soon after a tap on a chevron a tap on the dots is still leafing: between two taps of someone who leafs quickly
// lay 210 to 450 ms in that same log.
constexpr uint32_t LEAFING_MS = 700;
// The dots' key: as wide as the dots (or "3 / 12"), `shown` px, and never less than a finger needs. Fixed at the room
// the look gives them (PAGE_NUMBER_W, a third of a 4-inch glass) it took the taps of someone who leafs quickly and
// lands well inside the chevron: read from a 4-inch's own log, taps at x = 348, 324, 377 and 340 of 480 turned the page
// and the next, at 317, opened the Dock, so the tap after it picked a page in there.
inline void dots_fit(lv_obj_t *number, int shown) {
  if (!number || shown <= 0) return;
  static const int room = lv_obj_get_style_width(number, LV_PART_MAIN);
  const int wide = std::min(room, std::max(ui::touch_min(), shown));
  if (lv_obj_get_style_width(number, LV_PART_MAIN) != wide) lv_obj_set_width(number, wide);
}

inline void dots_open(lv_obj_t *number) {
  if (!number) return;
  lv_obj_set_clickable(number, true);
  lv_obj_move_foreground(number);
  lv_obj_add_style(number, theme::style(theme::Paint::page_pressed), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(number, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_radius(number, LV_RADIUS_CIRCLE, 0);
  lv_obj_add_event_cb(
      number,
      [](lv_event_t *) {
        // Someone leafing quickly lands on the dots too: so soon after a chevron (LEAFING_MS) the tap is that
        // chevron's.
        for (auto [key, tile] : {std::pair<lv_obj_t *, int>{nav_prev, 11}, {nav_next, 12}}) {
          if (!key || !screen_input::touch_guard.just_used(esphome::millis(), tile, LEAFING_MS)) continue;
          if (!lv_obj_has_state(key, LV_STATE_DISABLED)) lv_obj_send_event(key, LV_EVENT_CLICKED, nullptr);
          return;
        }
        if (!screen_input::touch_guard.accept_repeat(esphome::millis(), 13) || !navigation_ready()) return;
        ESP_LOGI("touch", "page dots: dock");
        show(false, 0, 0, 0);
      },
      LV_EVENT_CLICKED, nullptr);
}

// Whether the Dock opened: with every page left out of it, or where it stands under the tiles already, the caller goes
// home instead. `finger` when a swipe up from the bottom edge opens it: the finger touched at `start_y` at `pressed_ms`
// and is at `y` now, and carries the shelf from there (lift_move, lift_release).
inline bool show(bool finger = false, int start_y = 0, int y = 0, uint32_t pressed_ms = 0) {
  static bool hooked = false;
  if (!std::exchange(hooked, true)) {
    // Every card closing (go_home, the settings swipe, standby) takes the shelf with it, and while it is open the
    // screen counts as away, so "Back to page 1" closes it in time.
    screen_hooks::cards_closed().push_back(close);
    screen_hooks::away().push_back(open);
  }
  if (applied_foot == Foot::DOCK || root) return false;
  settings_screen::close();
  if (dismiss) dismiss();
  lift = Lift{};
  if (finger) {
    lift.on = true;
    lift.start_y = start_y;
    lift.last_y = y;
    lift.last_ms = lv_tick_get();
    // The way so far as the first speed: a quick swipe may be let go before the panel reports again.
    lift.speed = (y - start_y) * 1000 / std::max(1, static_cast<int>(lift.last_ms - pressed_ms));
  }
  if (build(finger)) return true;
  lift.on = false;
  return false;
}
}  // namespace dock
#endif
