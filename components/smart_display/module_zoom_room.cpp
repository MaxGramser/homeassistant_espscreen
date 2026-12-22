// The panel of a Zoom meeting (module_zoom_room.h says what it is). A compilation unit of its own, as module_call.cpp
// is.
//
// The panel is a card on the call's dark page. From the top: how many are in the meeting, the two views as one switch,
// the people (who waits outside first, each with a key that lets them in), and for a host the key that mutes everyone.
// It is built of the kit's parts (kit.h), in the tones below. A row that changes is painted again in place; the list is
// made again only when somebody came or went, so it never jumps under a finger. On a small glass the head holds a key
// to a submenu instead of the switch, and nothing stands under the people.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_CALL
#include <algorithm>
#include "esphome/core/log.h"
#include "kit.h"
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
  lv_obj_t *line, *disc, *letter, *name, *note, *mark, *key;
};

struct {
  lv_obj_t *panel = nullptr, *title = nullptr, *list = nullptr, *none = nullptr;
  std::vector<Row> rows;
  std::vector<lv_obj_t *> views;    // everyone and who speaks, as one switch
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

// The panel's tones on the call's dark page: a key, a microphone that is off, the key that lets somebody in, the view
// that is not chosen, and a person's row.
constexpr kit::Tone DARK{theme::CAMERA_PAGE, theme::ACCENT, theme::CAMERA_INK, kit::Tone::NEVER};
constexpr kit::Tone MUTED{theme::CAMERA_PAGE, theme::ACCENT, theme::CAMERA_NOTE, kit::Tone::NEVER};
constexpr kit::Tone ADMIT{theme::ACCENT, theme::ACCENT_PRESSED, theme::ON_ACCENT, kit::Tone::NEVER};
constexpr kit::Tone UNCHOSEN{theme::ACCENT, theme::ACCENT, theme::CAMERA_NOTE, kit::Tone::NEVER, LV_OPA_TRANSP};
constexpr kit::Tone ROW{theme::CAMERA_PAGE, theme::CAMERA_PAGE, theme::CAMERA_INK, kit::Tone::NEVER, LV_OPA_TRANSP};
void *with(uintptr_t what) { return reinterpret_cast<void *>(what); }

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
  say(kit::face(r.key), waits ? CHECK : mic ? MIC : MIC_OFF);
  auto tone = waits ? ADMIT : mic ? DARK : MUTED;
  if (!meeting.host) tone.strength = LV_OPA_TRANSP;
  kit::wear(r.key, tone);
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
    view.none =
        kit::words(view.list, screen_text::tr(screen_text::txt::zoom_nobody),
                   {.x = in, .y = in, .w = w - 2 * in, .lines = 0, .font = note_font(), .ink = theme::CAMERA_NOTE});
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
    // Who waits cannot be pinned: their row is no key. A row that is pinned shows its ground and its rim.
    const kit::Rect at{0, y, w, h};
    r.line = waits ? kit::room(view.list, at)
                   : kit::key(view.list, {.at = at, .tone = ROW, .row = true, .on_tap = row_cb, .user = with(p.id)});
    lv_obj_set_style_border_color(r.line, theme::color(theme::ACCENT), 0);
    lv_obj_set_style_border_width(r.line, ui::px(2), 0);
    y += h + ui::px(2);
    r.disc = kit::disc(r.line, {.at = {in, (h - disc) / 2, disc, disc}, .ground = theme::CAMERA_PAGE});
    r.letter = kit::icon(r.disc, "", {.font = name_font(), .ink = theme::CAMERA_INK});
    lv_obj_center(r.letter);
    // The microphone: a key for a host, a sign for anyone else. Who waits has the key that lets them in.
    r.key = kit::key(r.line, {.at = {w - k - in / 2, (h - k) / 2, k, k},
                              .icon = MIC,
                              .font = mini_icon_font,
                              .tone = DARK,
                              .on_tap = meeting.host ? key_cb : nullptr,
                              .user = with(p.id)});
    if (!meeting.host) lv_obj_remove_flag(r.key, LV_OBJ_FLAG_CLICKABLE);  // a finger on it is the row's
    r.mark = kit::icon(
        r.line, PIN,
        {.x = w - k - in - icon - ui::px(2), .y = (h - icon) / 2, .font = mini_icon_font, .ink = theme::ACCENT});
    if (!marked) lv_obj_set_style_opa(r.mark, LV_OPA_TRANSP, 0);
    if (!faced) lv_obj_add_flag(r.disc, LV_OBJ_FLAG_HIDDEN);
    const int x = faced ? in + disc + ui::px(10) : 2 * in + ui::px(6),
              words = std::max(20, w - x - k - in - (marked ? icon + ui::px(6) : ui::px(2)));
    const int nh = line_of(name_font()), sh = line_of(note_font());
    r.name = kit::words(r.line, "", {.x = x, .w = words, .font = name_font(), .ink = theme::CAMERA_INK});
    r.note = kit::words(
        r.line, "", {.x = x, .y = (h - nh - sh) / 2 + nh, .w = words, .font = note_font(), .ink = theme::CAMERA_NOTE});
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
  for (size_t i = 0; i < view.views.size(); ++i)
    kit::wear(view.views[i], !pinned() && meeting.speaker == (i == 1) ? kit::CHOSEN : UNCHOSEN);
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

// A small glass: the head holds the submenu's key at the right, or the way back at the left, with the words beside it.
static void build_small() {
  const int p = pad(), k = key_side(), line = line_of(note_font());
  view.title = kit::words(view.panel, "",
                          {.x = in_options ? p + k + ui::px(10) : p + ui::px(4),
                           .y = p + (k - line) / 2,
                           .w = view.width - k - ui::px(12),
                           .font = note_font(),
                           .ink = theme::CAMERA_INK});
  auto *turn = kit::key(view.panel, {.at = {in_options ? p : p + view.width - k, p, k, k},
                                     .icon = in_options ? BACK : OPTIONS,
                                     .font = mini_icon_font,
                                     .tone = DARK,
                                     .on_tap = options_cb});
  lv_area_t r;
  lv_obj_update_layout(view.panel);
  lv_obj_get_coords(turn, &r);
  ESP_LOGI("call", "zoom options at %d,%d", (int) (r.x1 + r.x2) / 2, (int) (r.y1 + r.y2) / 2);
  const int y = p + k + ui::px(8);
  auto *body = kit::scroller(view.panel, {p, y, view.width, std::max(1, view.at.h - p - y)});
  if (!in_options) {
    view.list = body;
    return;
  }
  const int icon = mini_icon_font ? line_of(mini_icon_font) : 24;
  for (size_t i = 0; i < options_there(); ++i) {
    auto *o = kit::key(body, {.at = {0, static_cast<int>(i) * (k + ui::px(6)), view.width, k},
                              .tone = DARK,
                              .row = true,
                              .on_tap = option_cb,
                              .user = with(i)});
    kit::words(o, screen_text::tr(option(i).text),
               {.x = ui::px(14),
                .y = (k - line) / 2,
                .w = view.width - 2 * ui::px(14) - icon,
                .font = note_font(),
                .ink = theme::CAMERA_INK});
    view.options.push_back(kit::icon(
        o, "",
        {.x = view.width - icon - ui::px(12), .y = (k - icon) / 2, .font = mini_icon_font, .ink = theme::ACCENT}));
  }
}

static void build_large() {
  const int p = pad(), k = key_side();
  view.title = kit::words(
      view.panel, "", {.x = p + ui::px(4), .y = p, .w = view.width, .font = title_font(), .ink = theme::CAMERA_INK});
  int y = p + line_of(title_font()) + ui::px(10), bottom = view.at.h - p;
  view.views = kit::segments(view.panel, {.at = {p, y, view.width, k},
                                          .labels = {screen_text::tr(screen_text::txt::zoom_everyone),
                                                     screen_text::tr(screen_text::txt::zoom_speaker)},
                                          .font = note_font(),
                                          .track = theme::CAMERA_PAGE,
                                          .even = true});
  for (size_t i = 0; i < view.views.size(); ++i)
    lv_obj_add_event_cb(view.views[i], view_cb, LV_EVENT_SHORT_CLICKED, with(i));
  y += k + ui::px(8);
  if (meeting.host) {
    kit::key(view.panel, {.at = {p, bottom - k, view.width, k},
                          .words = screen_text::tr(screen_text::txt::zoom_mute_all),
                          .font = note_font(),
                          .tone = DARK,
                          .margin = k / 2,
                          .on_tap = mute_all_cb});
    bottom -= k + ui::px(8);
  }
  view.list = kit::scroller(view.panel, {p, y, view.width, std::max(1, bottom - y)});
}

void build(lv_obj_t *root, const live_view::Rect &at, bool small) {
  view = {};
  const int p = pad(), k = key_side();
  view.width = at.w - 2 * p;
  view.at = at;
  view.panel = kit::box(root, {{at.x, at.y, at.w, at.h}, theme::CAMERA_TRACK, ui::px(ui::large() ? 24 : 16)});
  view.asked_small = small;
  view.small = small || at.h - 2 * p - line_of(title_font()) - 2 * k - ui::px(26) < 4 * row_h();
  if (view.small) build_small();
  else build_large();
  paint();
  say_row();
}

void closing() { view = {}; }
}  // namespace zoom_room
}  // namespace runtime_tiles
#endif
