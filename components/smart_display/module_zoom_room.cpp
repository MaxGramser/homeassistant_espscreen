// The panel of a Zoom meeting (module_zoom_room.h says what it is). A compilation unit of its own, as module_call.cpp
// is.
//
// The panel is a card on the call's dark page. From the top: how many are in the meeting, the two views as one switch,
// the people (who waits outside first, each with a key that lets them in), and for a host the key that mutes everyone.
// A row that changes is painted again in place; the list is made again only when somebody came or went, so it never
// jumps under a finger. On a small glass the head holds a key to a submenu instead of the switch, and nothing stands
// under the people.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_CALL
#include <algorithm>
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#include "module_zoom_room.h"
#include "zoom_people.h"

namespace runtime_tiles {
namespace zoom_room {
std::function<void(const std::string &)> ask;
std::function<void()> changed;
std::vector<Choice> choices;

namespace {
using zoom_people::Note;
using zoom_people::Person;
const char *const MIC = "\U000F036C", *const MIC_OFF = "\U000F036D", *const CHECK = "\U000F012C",
                  *const HAND = "\U000F0E46", *const PIN = "\U000F0403", *const BACK = "\U000F004D",
                  *const OPTIONS = "\U000F0493";

zoom_people::Meeting meeting;
bool asked_open = false, in_options = false;
struct Row {
  uint32_t id;
  lv_obj_t *line, *disc, *letter, *name, *note, *mark, *key, *glyph;
};

struct {
  lv_obj_t *panel = nullptr, *title = nullptr, *all = nullptr, *speaker = nullptr, *list = nullptr, *none = nullptr;
  std::vector<Row> rows;
  std::vector<lv_obj_t *> options;  // the submenu's checks, one an option
  int width = 0;
  bool small = false, asked_small = false;
  live_view::Rect at{};
} view;

const lv_font_t *name_font() { return label_font ? label_font : detail_font; }
const lv_font_t *title_font() { return ui::large() && control_font ? control_font : name_font(); }
const lv_font_t *note_font() { return small_font ? small_font : detail_font; }
int line_of(const lv_font_t *f) { return f ? lv_font_get_line_height(f) : 16; }
int pad() { return ui::px(ui::large() ? 14 : 8); }
int key_side() { return std::max(ui::touch_min(), ui::large() ? ui::mm(9) : 0); }  // a row's key, under a thumb
int row_h() { return std::max(key_side() + ui::px(6), line_of(name_font()) + line_of(note_font()) + ui::px(10)); }

lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h) {
  auto *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, theme::Role ink) {
  auto *l = lv_label_create(parent);
  if (font) lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, theme::color(ink), 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_label_set_text(l, text);
  return l;
}

void ground(lv_obj_t *o, theme::Role role, int radius) {
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, theme::color(role), 0);
  lv_obj_set_style_radius(o, radius, 0);
}

lv_obj_t *key(lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t cb, uintptr_t with) {
  auto *k = plain(parent, x, y, w, h);
  ground(k, theme::CAMERA_PAGE, LV_RADIUS_CIRCLE);
  lv_obj_set_style_bg_color(k, theme::color(theme::ACCENT), LV_STATE_PRESSED);
  lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(k, cb, LV_EVENT_SHORT_CLICKED, reinterpret_cast<void *>(with));
  return k;
}

void send(const std::string &what) {
  if (ask && !what.empty()) ask(what);
}

uint32_t who_of(lv_event_t *e) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))); }
void paint();
void show(bool speaker);
void mute_all_cb(lv_event_t *);

void view_cb(lv_event_t *e) {
  show(who_of(e) == 1);
  paint();
}

void row_cb(lv_event_t *e) {
  const uint32_t id = who_of(e);
  auto *p = meeting.find(id);
  if (!p || p->is(zoom_people::WAITS)) return;
  const bool on = !p->is(zoom_people::PINNED);
  for (auto &other : meeting.rows) other.flags &= ~zoom_people::PINNED;
  if (on) p->flags |= zoom_people::PINNED;
  send("pin " + std::to_string(id));
  paint();
}

void key_cb(lv_event_t *e) {
  const uint32_t id = who_of(e);
  auto *p = meeting.find(id);
  if (!p) return;
  send(p->is(zoom_people::WAITS) ? "admit " + std::to_string(id) : meeting.microphone(id));
  paint();
}

void mute_all_cb(lv_event_t *) {
  for (auto &p : meeting.rows)
    if (!p.is(zoom_people::WAITS)) p.flags &= ~(zoom_people::MIC | zoom_people::TALKS);
  send("mute_all");
  paint();
}

const char *note_text(Note note) {
  using namespace screen_text::txt;
  switch (note) {
    case Note::WAITS: return screen_text::tr(zoom_waits);
    case Note::HAND: return screen_text::tr(zoom_hand);
    case Note::TALKS: return screen_text::tr(zoom_speaks);
    case Note::PINNED: return screen_text::tr(zoom_pinned);
    case Note::ASKED: return screen_text::tr(zoom_asked);
    case Note::HOST: return screen_text::tr(zoom_host);
    default: return "";
  }
}

void say(lv_obj_t *l, const std::string &text) {
  if (text != lv_label_get_text(l)) lv_label_set_text(l, text.c_str());
}

void paint_switch(lv_obj_t *part, bool on) {
  lv_obj_set_style_bg_opa(part, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_text_color(lv_obj_get_child(part, 0), theme::color(on ? theme::ON_ACCENT : theme::CAMERA_NOTE), 0);
}

void paint_row(const Row &r, const Person &p) {
  const Note note = zoom_people::note_of(p, meeting.was_asked(p.id));
  const bool waits = p.is(zoom_people::WAITS), pinned = p.is(zoom_people::PINNED), hand = p.is(zoom_people::HAND),
             mic = p.is(zoom_people::MIC);
  const int h = row_h(), nh = line_of(name_font()), sh = line_of(note_font());
  say(r.name, p.name.empty() ? "Zoom" : p.name);
  say(r.letter, zoom_people::letter(p.name));
  say(r.note, note_text(note));
  const bool two = note != Note::NONE;
  lv_obj_set_y(r.name, two ? (h - nh - sh) / 2 : (h - nh) / 2);
  lv_obj_set_style_text_color(
      r.note, theme::color(note == Note::HOST || note == Note::ASKED ? theme::CAMERA_NOTE : theme::ACCENT), 0);
  // The disc of who speaks stands in the accent, as the rim around their picture does.
  lv_obj_set_style_bg_color(r.disc,
                            theme::color(p.is(zoom_people::TALKS) || waits ? theme::ACCENT : theme::CAMERA_PAGE), 0);
  lv_obj_set_style_text_color(
      r.letter, theme::color(p.is(zoom_people::TALKS) || waits ? theme::ON_ACCENT : theme::CAMERA_INK), 0);
  lv_obj_set_style_bg_opa(r.line, pinned ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_opa(r.line, pinned ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  if (hand || pinned) lv_obj_remove_flag(r.mark, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(r.mark, LV_OBJ_FLAG_HIDDEN);
  say(r.mark, hand ? HAND : PIN);
  if (waits) lv_obj_set_style_bg_color(r.key, theme::color(theme::ACCENT), 0);
  say(r.glyph, waits ? CHECK : mic ? MIC : MIC_OFF);
  lv_obj_set_style_text_color(r.glyph,
                              theme::color(waits ? theme::ON_ACCENT
                                           : mic ? theme::CAMERA_INK
                                                 : theme::CAMERA_NOTE),
                              0);
}

void mute_all_key(lv_obj_t *parent, int x, int y) {
  const int k = key_side();
  auto *all = key(parent, x, y, view.width, k, mute_all_cb, 0);
  auto *l = label(all, screen_text::tr(screen_text::txt::zoom_mute_all), note_font(), theme::CAMERA_INK);
  lv_obj_set_width(l, view.width - k);
  lv_obj_set_height(l, line_of(note_font()));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(l);
}

void make_rows() {
  const int32_t was = lv_obj_get_scroll_y(view.list);
  lv_obj_clean(view.list);
  view.rows.clear();
  view.none = nullptr;
  const int w = view.width, h = row_h(), k = key_side(), in = ui::px(6),
            disc = std::min(h - 2 * in, ui::px(ui::large() ? 44 : 32));
  const int icon = mini_icon_font ? line_of(mini_icon_font) : 24;
  if (meeting.rows.empty()) {
    view.none = label(view.list, screen_text::tr(screen_text::txt::zoom_nobody), note_font(), theme::CAMERA_NOTE);
    lv_label_set_long_mode(view.none, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(view.none, w - 2 * in);
    lv_obj_set_pos(view.none, in, in);
    return;
  }
  // The name goes first: without room for it beside the disc and the mark, those are left out. The note and the rim say
  // the same.
  const int least = ui::mm(18);
  const bool marked = w - k - 3 * in - disc - icon - ui::px(16) >= least,
             faced = marked || w - k - 3 * in - disc - ui::px(12) >= least;
  int y = 0;
  for (const auto &p : meeting.rows) {
    Row r{};
    r.id = p.id;
    const bool waits = p.is(zoom_people::WAITS);
    r.line = plain(view.list, 0, y, w, h);
    y += h + ui::px(2);
    ground(r.line, theme::CAMERA_PAGE, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_color(r.line, theme::color(theme::ACCENT), 0);
    lv_obj_set_style_border_width(r.line, ui::px(2), 0);
    if (!waits) {
      lv_obj_add_flag(r.line, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_event_cb(r.line, row_cb, LV_EVENT_SHORT_CLICKED,
                          reinterpret_cast<void *>(static_cast<uintptr_t>(p.id)));
    }
    r.disc = plain(r.line, in, (h - disc) / 2, disc, disc);
    ground(r.disc, theme::CAMERA_PAGE, LV_RADIUS_CIRCLE);
    r.letter = label(r.disc, "", name_font(), theme::CAMERA_INK);
    lv_label_set_long_mode(r.letter, LV_LABEL_LONG_CLIP);
    lv_obj_center(r.letter);
    // The microphone: a key for a host, a sign for anyone else. Who waits has the key that lets them in.
    r.key = plain(r.line, w - k - in / 2, (h - k) / 2, k, k);
    ground(r.key, theme::CAMERA_PAGE, LV_RADIUS_CIRCLE);
    if (meeting.host) {
      lv_obj_add_flag(r.key, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_style_bg_color(r.key, theme::color(theme::ACCENT), LV_STATE_PRESSED);
      lv_obj_add_event_cb(r.key, key_cb, LV_EVENT_SHORT_CLICKED,
                          reinterpret_cast<void *>(static_cast<uintptr_t>(p.id)));
    } else lv_obj_set_style_bg_opa(r.key, LV_OPA_TRANSP, 0);
    r.glyph = label(r.key, MIC, mini_icon_font, theme::CAMERA_INK);
    lv_label_set_long_mode(r.glyph, LV_LABEL_LONG_CLIP);
    lv_obj_center(r.glyph);
    r.mark = label(r.line, PIN, mini_icon_font, theme::ACCENT);
    lv_label_set_long_mode(r.mark, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(r.mark, w - k - in - icon - ui::px(2), (h - icon) / 2);
    if (!marked) lv_obj_set_style_opa(r.mark, LV_OPA_TRANSP, 0);
    if (!faced) lv_obj_add_flag(r.disc, LV_OBJ_FLAG_HIDDEN);
    const int x = faced ? in + disc + ui::px(10) : 2 * in + ui::px(6),
              words = std::max(20, w - x - k - in - (marked ? icon + ui::px(6) : ui::px(2)));
    const int nh = line_of(name_font()), sh = line_of(note_font());
    r.name = label(r.line, "", name_font(), theme::CAMERA_INK);
    lv_obj_set_size(r.name, words, nh);
    lv_obj_set_x(r.name, x);
    r.note = label(r.line, "", note_font(), theme::CAMERA_NOTE);
    lv_obj_set_size(r.note, words, sh);
    lv_obj_set_pos(r.note, x, (h - nh - sh) / 2 + nh);
    view.rows.push_back(r);
  }
  lv_obj_update_layout(view.list);
  lv_obj_scroll_to_y(view.list, std::min<int32_t>(was, std::max<int32_t>(0, y - lv_obj_get_height(view.list))),
                     LV_ANIM_OFF);
}

bool pinned() {
  bool any = meeting.share;
  for (const auto &p : meeting.rows) any |= p.is(zoom_people::PINNED);
  return any;
}

void show(bool speaker) {
  meeting.speaker = speaker;
  meeting.share = false;
  for (auto &p : meeting.rows) p.flags &= ~zoom_people::PINNED;
  send(speaker ? "speaker" : "all");
}

// The submenu of a small glass: the two views, what mutes everyone, and the keys of the call that found no room.
size_t options_there() { return 2 + (meeting.host ? 1 : 0) + choices.size(); }
Choice option(size_t i) {
  if (i < 2)
    return {i ? screen_text::txt::zoom_speaker : screen_text::txt::zoom_everyone,
            [i]() { return !pinned() && meeting.speaker == (i == 1); }, [i]() { show(i == 1); }};
  if (meeting.host && i == 2) return {screen_text::txt::zoom_mute_all, nullptr, []() { mute_all_cb(nullptr); }};
  const size_t at = i - (meeting.host ? 3 : 2);
  return at < choices.size() ? choices[at] : Choice{};
}

void option_cb(lv_event_t *e) {
  const auto chosen = option(who_of(e));
  if (chosen.press) chosen.press();
  paint();
}

// Made again where it stands: a host's keys came or went, or the submenu opened or shut.
void remake() {
  if (!view.panel) return;
  auto *root = lv_obj_get_parent(view.panel);
  const auto at = view.at;
  const bool small = view.asked_small;
  lv_obj_delete(view.panel);
  build(root, at, small);
}

void options_cb(lv_event_t *) {
  in_options = !in_options;
  lv_async_call([](void *) { remake(); }, nullptr);  // not from inside its own key's event
}

void paint() {
  if (!view.panel) return;
  say(view.title, view.small && in_options ? std::string(screen_text::tr(screen_text::txt::zoom_options))
                                           : std::string(screen_text::tr(screen_text::txt::zoom_people)) + "  " +
                                                 std::to_string(meeting.people()));
  if (view.all) {
    paint_switch(view.all, !meeting.speaker && !pinned());
    paint_switch(view.speaker, meeting.speaker && !pinned());
  }
  for (size_t i = 0; i < view.options.size(); ++i) say(view.options[i], option(i).on && option(i).on() ? CHECK : "");
  if (!view.list) return;
  bool same = view.rows.size() == meeting.rows.size() && (view.none != nullptr) == meeting.rows.empty();
  for (size_t i = 0; same && i < view.rows.size(); ++i)
    same = view.rows[i].id == meeting.rows[i].id &&
           lv_obj_has_flag(view.rows[i].line, LV_OBJ_FLAG_CLICKABLE) != meeting.rows[i].is(zoom_people::WAITS);
  if (!same) make_rows();
  for (size_t i = 0; i < view.rows.size(); ++i) paint_row(view.rows[i], meeting.rows[i]);
}
}  // namespace

const char *const NEXT = "zoom";
namespace {
std::string next_said;
bool next_there = false;
}  // namespace
void on_next(const std::string &line, bool any) {
  if (line == next_said && any == next_there) return;
  next_said = line;
  next_there = any;
  for (size_t i = 0; i < model.count; ++i)
    if (model.tiles[i].is_call() && model.tiles[i].call_to == NEXT) refresh_tile(i, redraw_log::TileWhy::state);
}

const std::string &next_line() { return next_said; }
bool next_any() { return next_there; }

void begin(const std::string &call, bool zoom) { meeting.begin(call, zoom); }
void end() {
  meeting = {};
  asked_open = in_options = false;
  choices.clear();
}

bool here() { return meeting.zoom; }
bool open() { return asked_open && meeting.zoom; }
void toggle() {
  asked_open = !asked_open;
  in_options = false;
}

int people() { return meeting.people(); }
int waiting() { return meeting.waiting(); }

void on_room(const std::string &call, bool host, const std::string &shown, int total, const std::string &text,
             bool append, bool more) {
  if (call != meeting.call) meeting.begin(call, meeting.zoom);  // it may come before the call's `live`
  JsonDocument doc;
  if (deserializeJson(doc, text)) return;
  std::vector<Person> part;
  for (JsonObject o : doc.as<JsonArray>()) {
    Person p;
    p.id = o["id"] | 0u;
    p.flags = static_cast<uint8_t>(o["f"] | 0u);
    p.name = o["n"] | "";
    if (p.id) part.push_back(std::move(p));
  }
  if (!meeting.take(std::move(part), append, more)) return;
  const bool host_changed = host != meeting.host;
  meeting.host = host;
  meeting.speaker = shown == "speaker";
  meeting.share = shown == "share";
  meeting.total = std::max<int>(total, meeting.rows.size());
  ESP_LOGI("call", "the meeting: %d people, %d waiting%s", meeting.people(), meeting.waiting(),
           host ? ", this screen is a host" : "");
  if (host_changed) remake();
  else paint();
  if (changed) changed();
}

// For the host render (tools/render/run.py): where its finger finds the first person, on the part of the row that
// shows.
static void say_row() {
  for (size_t i = 0; i < view.rows.size(); ++i) {
    if (meeting.rows[i].is(zoom_people::WAITS)) continue;
    lv_obj_update_layout(view.panel);
    lv_area_t name, row, list;
    lv_obj_get_coords(view.rows[i].name, &name);
    lv_obj_get_coords(view.rows[i].line, &row);
    lv_obj_get_coords(view.list, &list);
    const int top = std::max<int>(row.y1, list.y1), bottom = std::min<int>(row.y2, list.y2);
    ESP_LOGI("call", "zoom row at %d,%d", (int) name.x1 + 8, (top + bottom) / 2);
    break;
  }
}

void build(lv_obj_t *root, const live_view::Rect &at, bool small) {
  view = {};
  const int p = pad(), radius = ui::px(ui::large() ? 24 : 16), k = key_side();
  view.width = at.w - 2 * p;
  view.at = at;
  view.panel = plain(root, at.x, at.y, at.w, at.h);
  ground(view.panel, theme::CAMERA_TRACK, radius);
  int y = p;
  view.title = label(view.panel, "", title_font(), theme::CAMERA_INK);
  lv_obj_set_size(view.title, view.width, line_of(title_font()));
  lv_obj_set_pos(view.title, p + ui::px(4), y);
  view.asked_small = small;
  view.small = small || at.h - 2 * p - line_of(title_font()) - 2 * k - ui::px(26) < 4 * row_h();
  if (view.small) {
    // The head: the submenu's key at the right, or the way back at the left, and the words beside it.
    auto *turn = key(view.panel, in_options ? p : p + view.width - k, y, k, k, options_cb, 0);
    auto *g = label(turn, in_options ? BACK : OPTIONS, mini_icon_font, theme::CAMERA_INK);
    lv_label_set_long_mode(g, LV_LABEL_LONG_CLIP);
    lv_obj_center(g);
    if (note_font()) lv_obj_set_style_text_font(view.title, note_font(), 0);
    lv_obj_set_size(view.title, view.width - k - ui::px(12), line_of(note_font()));
    lv_obj_set_pos(view.title, in_options ? p + k + ui::px(10) : p + ui::px(4), y + (k - line_of(note_font())) / 2);
    y += k + ui::px(8);
    auto *body = plain(view.panel, p, y, view.width, std::max(1, at.h - p - y));
    lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_ACTIVE);
    lv_area_t r;
    lv_obj_update_layout(root);
    lv_obj_get_coords(turn, &r);
    ESP_LOGI("call", "zoom options at %d,%d", (int) (r.x1 + r.x2) / 2, (int) (r.y1 + r.y2) / 2);
    if (!in_options) view.list = body;
    const int icon = mini_icon_font ? line_of(mini_icon_font) : 24;
    for (size_t i = 0; in_options && i < options_there(); ++i) {
      auto *o = key(body, 0, i * (k + ui::px(6)), view.width, k, option_cb, i);
      auto *l = label(o, screen_text::tr(option(i).text), note_font(), theme::CAMERA_INK);
      lv_obj_set_size(l, view.width - 2 * ui::px(14) - icon, line_of(note_font()));
      lv_obj_set_pos(l, ui::px(14), (k - line_of(note_font())) / 2);
      auto *check = label(o, "", mini_icon_font, theme::ACCENT);
      lv_label_set_long_mode(check, LV_LABEL_LONG_CLIP);
      lv_obj_set_pos(check, view.width - icon - ui::px(12), (k - icon) / 2);
      view.options.push_back(check);
    }
    paint();
    say_row();
    return;
  }
  y += line_of(title_font()) + ui::px(10);
  // The two views in one bar, the one that shows filled.
  auto *bar = plain(view.panel, p, y, view.width, k);
  ground(bar, theme::CAMERA_PAGE, LV_RADIUS_CIRCLE);
  const auto part = [&](int x, uint16_t text, uintptr_t which) {
    auto *o = key(bar, x, 0, view.width / 2, k, view_cb, which);
    lv_obj_set_style_bg_color(o, theme::color(theme::ACCENT), 0);
    auto *l = label(o, screen_text::tr(text), note_font(), theme::CAMERA_NOTE);
    lv_obj_set_style_text_color(l, lv_obj_get_style_text_color(o, LV_PART_MAIN), 0);
    lv_obj_set_width(l, view.width / 2 - ui::px(12));
    lv_obj_set_height(l, line_of(note_font()));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return o;
  };
  view.all = part(0, screen_text::txt::zoom_everyone, 0);
  view.speaker = part(view.width - view.width / 2, screen_text::txt::zoom_speaker, 1);
  y += k + ui::px(8);
  int bottom = at.h - p;
  if (meeting.host) {
    mute_all_key(view.panel, p, bottom - k);
    bottom -= k + ui::px(8);
  }
  view.list = plain(view.panel, p, y, view.width, std::max(1, bottom - y));
  lv_obj_add_flag(view.list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(view.list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(view.list, LV_SCROLLBAR_MODE_ACTIVE);
  paint();
  say_row();
}

void closing() { view = {}; }
}  // namespace zoom_room
}  // namespace runtime_tiles
#endif
