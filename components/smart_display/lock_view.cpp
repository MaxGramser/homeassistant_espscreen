// The screen's lock on the glass (docs/LOCK.md): the keypad that asks its code, over the whole glass or in the place of
// a page's tiles, and what a locked screen does with a finger.
//
// A locked screen is a view of its own (glass_owner.h, View::LOCK): a sheet nobody sees lies over the page and takes
// every finger, and the first tap brings the keypad. Whatever ranks above it, a ring, a call, an alert, the alarm, has
// the glass as always; whatever ranks below waits under it. So nothing on a page has to ask whether the screen is
// locked. What a finger does without LVGL (a swipe from an edge, a board's own key) and what those higher views change
// in the house ask here: screen_closed() and code_first().
//
// A locked page is placed without its tiles (place_page_lvgl.h): nothing of it is drawn, kept or fetched, and its
// keypad stands in their place. The page bar, the Dock and the swipes go on working beside it.
//
// What it knows nothing of: who may come in and how long a wrong code waits (glass_lock.h), where the keys stand
// (lock_layout.h), and when the screen rests (screen_standby.h).
// What proves it: tests/test_glass_lock.py, web/wasm/test_lock.mjs (a finger on the real drawing).
//
// Compiled on its own, as clock_tile.cpp is: on Xtensa the literal pool of one object file must stay within reach of
// all of its code (docs/RELEASING.md, "The Xtensa literal range").
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "lock_view.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "glass_lock.h"
#include "lock_layout.h"
#include "runtime_tiles.h"
#include "screen_standby.h"

namespace lock_view {
using namespace runtime_tiles;
using glass_owner::Rank;
using glass_owner::View;
static const char *const TAG = "lock";

// How long a wrong code is said: its dots in red and the words under them.
static constexpr uint32_t WRONG_MS = 4000;
static uint32_t wrong_at = 0;  // 0: nothing wrong is being said

static glass_lock::Lock &lock_now() { return glass_lock::the(); }
static glass_owner::Owner &owner() { return glass_owner::the(); }
static screen_standby::Standby &standby() { return screen_standby::the(); }

// ---- The keypad ----
struct Pad {
  lv_obj_t *root = nullptr;  // everything of it; on a card's keypad the page's placeholders and its dim as well
  lv_obj_t *sign = nullptr, *dots = nullptr, *line = nullptr;
  std::array<lv_obj_t *, 12> keys{};
  ui::Rect row;  // the dots' room, and the size of one
  int dot = 0;
  bool card = false, bad = false;
  int shown = 0;  // what the dots show now, `bad` in red: one more than the digits, 0 before the first drawing

  explicit operator bool() const { return root != nullptr; }
  void drop() {
    if (root && lv_obj_is_valid(root)) lv_obj_delete(root);
    *this = Pad{};
  }
};

static Pad whole, page;       // the locked screen's, and the locked page's
static lv_obj_t *sheet;       // what takes the finger of a locked screen
static uint64_t page_id = 0;  // the page that asks
static uint32_t page_at = 0;  // since when it does
static bool marked = false;   // the top bar says the screen is locked

static void settle_soon();
static void close_whole();
static void build_page(int at);

static bool says_wrong(uint32_t now) { return wrong_at && now - wrong_at < WRONG_MS; }

// What the keypad shows now: the dots, the words, the sign, and which keys answer. Only what differs is drawn.
static void paint(Pad &pad) {
  if (!pad) return;
  const uint32_t now = esphome::millis();
  auto &lock = lock_now();
  const bool waits = lock.waits(now), bad = says_wrong(now) && !lock.typed() && !waits;
  const int typed = bad ? int(lock_layout::DOTS) : int(lock.typed());
  if (pad.shown != typed + 1 || pad.bad != bad) {
    pad.shown = typed + 1;
    pad.bad = bad;
    code_pad::Dots dots{pad.row, pad.dot, unsigned(typed), lock_layout::DOTS};
    if (bad) dots.full = theme::state(alarm_panel::RED);
    if (pad.card) dots.empty = kit::NONE;
    code_pad::draw_dots(pad.dots, dots);
  }
  label(pad.line, waits ? fill(txt::alarm_try_again, "time", countdown(shown_left(lock.wait_left_s(now))))
                        : tr(bad ? txt::alarm_wrong_code : txt::ha_alarm_action_enter_code));
  lv_obj_set_style_text_color(pad.line,
                              bad ? lv_color_hex(theme::foreground(alarm_panel::RED)) : theme::color(theme::MUTED), 0);
  if (pad.sign) label(pad.sign, waits ? lock_panel::glyph::LOCK_CLOCK : lock_panel::glyph::LOCK);
  for (int i = 0; i < 12; ++i) {
    if (!pad.keys[i] || i == lock_layout::CLOSE_KEY) continue;
    const bool off = waits || (i == lock_layout::ERASE_KEY && !lock.typed());
    if (lv_obj_has_state(pad.keys[i], LV_STATE_DISABLED) == off) continue;
    if (off) lv_obj_add_state(pad.keys[i], LV_STATE_DISABLED);
    else lv_obj_remove_state(pad.keys[i], LV_STATE_DISABLED);
  }
}

static void paint() {
  paint(whole);
  paint(page);
}

// A digit's tap. It names itself nowhere: not in the guard's line, not in a log.
static void digit_tap(lv_event_t *e) {
  const int digit = int(intptr_t(lv_event_get_user_data(e)));
  const uint32_t now = esphome::millis();
  if (!screen_input::touch_guard.accept_repeat(now, 900 + digit)) return;
  const auto answer = lock_now().digit(digit, now);
  if (answer == glass_lock::Answer::NOTHING) return;
  wrong_at = 0;
  if (answer == glass_lock::Answer::WRONG) {
    wrong_at = now ? now : 1;
    ESP_LOGW(TAG, "wrong code, %u in a row, the next try in %u s", lock_now().failures(),
             unsigned(lock_now().wait_left_s(now)));
    for (auto *pad : {&whole, &page})
      if (*pad) code_pad::shake(pad->dots, pad->dot);
  }
  paint();
  if (answer == glass_lock::Answer::RIGHT) {
    ESP_LOGI(TAG, "unlocked");
    settle_soon();
  }
}

static void erase_tap(lv_event_t *) {
  if (!screen_input::touch_guard.accept_repeat(esphome::millis(), 910)) return;
  lock_now().erase();
  wrong_at = 0;
  paint();
}

// Out of the keypad that came over a ring or an alert, back to it.
static void close_tap(lv_event_t *) {
  if (!screen_input::touch_guard.accept_repeat(esphome::millis(), 911)) return;
  lv_async_call([](void *) { close_whole(); }, nullptr);
}

static void sheet_tap(lv_event_t *);

// The parts of a keypad on `pad.root`, or on its card, where `l` has them.
static void build(Pad &pad, lv_obj_t *on, const lock_layout::Layout &l, const lv_font_t *text, const std::string &name,
                  const lv_font_t *name_font, bool closes) {
  pad.row = l.dots;
  pad.dot = l.dot;
  const lv_font_t *icons = tile_icon_font();
  if (!l.sign.empty()) {
    if (pad.card) kit::box(on, {l.sign, theme::KEY, kit::ROUND});
    pad.sign = kit::icon(on, lock_panel::glyph::LOCK, {.font = icons});
    lv_obj_update_layout(pad.sign);
    lv_obj_set_pos(pad.sign, l.sign.cx() - lv_obj_get_width(pad.sign) / 2,
                   l.sign.cy() - lv_obj_get_height(pad.sign) / 2);
  }
  if (!l.name.empty())
    kit::words(on, name,
               {.x = l.name.x, .y = l.name.y, .w = l.name.w, .font = name_font, .align = LV_TEXT_ALIGN_CENTER});
  pad.dots = kit::room(on, {l.dots.x, l.dots.y});
  pad.line = kit::words(
      on, "",
      {.x = l.line.x, .y = l.line.y, .w = l.line.w, .font = text, .ink = theme::MUTED, .align = LV_TEXT_ALIGN_CENTER});
  lv_label_set_long_mode(pad.line, LV_LABEL_LONG_WRAP);
  lv_obj_set_height(pad.line, l.line.h);
  const auto &cell = l.keys[0];
  const lv_font_t *digits = code_pad::digits(cell);
  const lv_font_t *glyphs = icons && lv_font_get_line_height(icons) <= cell.h - ui::px(6) ? icons
                            : mini_icon_font                                              ? mini_icon_font
                                                                                          : text;
  for (int i = 0; i < 12; ++i) {
    const bool erase = i == lock_layout::ERASE_KEY, leave = i == lock_layout::CLOSE_KEY;
    if (leave && !closes) continue;
    const int digit = i < 9 ? i + 1 : 0;
    const std::string words = std::to_string(digit);
    pad.keys[i] = kit::key(on, {.at = l.keys[i],
                                .icon = erase   ? alarm_panel::glyph::ERASE
                                        : leave ? alarm_panel::glyph::CLOSE
                                                : words.c_str(),
                                .font = erase || leave ? glyphs : digits,
                                .tone = pad.card ? kit::GREY : code_pad::key_tone(),
                                .radius = l.radius,
                                .faded = LV_OPA_50,
                                .on_tap = erase   ? erase_tap
                                          : leave ? close_tap
                                                  : digit_tap,
                                .user = (void *) intptr_t(digit)});
  }
  paint(pad);
}

// The faces and the sizes a keypad is laid out by.
struct Faces {
  const lv_font_t *text, *name;
  alarm_panel::Metrics m;
  Faces() {
    const bool large = ui::large();
    // No card opened yet: the cards' own font is found with the first one (detail_show_lvgl.h).
    const lv_font_t *own = detail_font        ? detail_font
                           : widgets[0].title ? lv_obj_get_style_text_font(widgets[0].title, LV_PART_MAIN)
                                              : control_font;
    text = large || !control_font ? own : control_font;
    name = header_text_font ? header_text_font : text;
    m.large = large;
    m.touch = ui::touch_min();
    m.text_h = lv_font_get_line_height(text);
    m.icon_h = lv_font_get_line_height(tile_icon_font());
    m.side = overlay_card::pad();
  }
};

// ---- The locked screen ----
static void open_whole(bool over) {
  if (whole) whole.drop();
  const Faces faces;
  wrong_at = 0;
  const auto at = lock_layout::open(faces.m, overlay_card::screen_width(), 0, overlay_card::screen_height());
  whole.root = kit::page(lv_layer_top(), theme::PAGE);
  lv_obj_set_hidden(whole.root, true);  // arrange() shows it
  build(whole, whole.root, at, faces.text, "", nullptr, over);
}

// The keypad goes and the screen stays locked; one that came over a ring or an alert gives it the glass back.
static void close_whole() {
  lock_now().typed_wipe();
  whole.drop();
  if (owner().held(View::LOCK) && owner().rank(View::LOCK) != Rank::LOCK)
    owner().claim(glass_owner::View::LOCK, Rank::LOCK, true);
  paint();
}

static void sheet_tap(lv_event_t *) {
  if (!allowed(esphome::millis(), 912, "the locked screen")) return;
  lv_async_call(
      [](void *) {
        if (screen_closed() && !whole) {
          open_whole(false);
          arrange();
        }
      },
      nullptr);
}

void arrange() {
  if (!screen_closed()) {
    whole.drop();
    if (sheet) lv_obj_delete(sheet);
    sheet = nullptr;
    return;
  }
  if (!sheet) {
    sheet = kit::page(lv_layer_top(), kit::NONE);
    lv_obj_set_hidden(sheet, true);
    kit::taps(sheet, sheet_tap);
  }
  // Not in standby, where the waking tap is the standby's, nor over the touch calibration, which a screen needs before
  // anyone can type on it.
  const bool takes =
      owner().on(View::LOCK) && !standby().in_standby() && !(standby().glass.owned() & screen_standby::CALIBRATION);
  for (auto *part : {sheet, whole.root}) {
    if (!part || takes != lv_obj_is_hidden(part)) continue;
    lv_obj_set_hidden(part, !takes);
    if (takes) lv_obj_move_foreground(part);
  }
}

bool code_first() {
  if (!screen_closed()) return false;
  if (whole && owner().on(View::LOCK)) return true;  // it is asked already
  open_whole(owner().any() && !owner().on(View::LOCK));
  owner().claim_over(View::LOCK);
  arrange();
  return true;
}

// ---- The locked page ----
static uint64_t id_of(int at) {
  const auto &records = model.page_data.records;
  return at >= 0 && size_t(at) < records.size() ? records[at].id : 0;
}

bool has_code() { return lock_now().code(); }
bool screen_closed() { return lock_now().screen_closed(); }
bool page_closed(int at) { return lock_now().page_closed(id_of(at)); }
bool tile_closed(size_t index) {
  if (screen_closed()) return true;
  std::array<Placement, TILES_MAX> placement;
  place(model, placement);
  return index < model.count && page_closed(placement[index].page);
}

bool page_locks(int at) { return lock_now().page_locks(id_of(at)); }
bool code_asked() { return (whole && !lv_obj_is_hidden(whole.root)) || (page && !screen_closed()) || alarm_pad.open; }

// The page's tiles as empty cards, where its own will stand: a page that waits, and nothing of what is on it.
static void placeholders(lv_obj_t *on, int at, int top) {
  std::array<Placement, TILES_MAX> placement;
  place(model, placement);
  const int g = lv_obj_get_style_pad_row(tile_grid, LV_PART_MAIN);
  const int across = lv_obj_get_style_pad_column(tile_grid, LV_PART_MAIN);
  const int x0 = lv_obj_get_style_space_left(tile_grid, LV_PART_MAIN) + lv_obj_get_x(tile_grid);
  const int y0 = lv_obj_get_style_space_top(tile_grid, LV_PART_MAIN) + top;
  const int w = lv_obj_get_content_width(tile_grid), h = lv_obj_get_content_height(tile_grid);
  const int columns = std::max<int>(1, grid.columns), rows = std::max<int>(1, grid.rows);
  const int cell_w = (w - (columns - 1) * across) / columns, cell_h = (h - (rows - 1) * g) / rows;
  for (size_t i = 0; i < model.count; ++i) {
    if (placement[i].page != at || placement[i].slot >= grid.slots()) continue;
    const auto &tile = model.tiles[i];
    const int column = tile.full ? 0 : placement[i].slot % columns, row = tile.full ? 0 : placement[i].slot / columns;
    const int span_x = tile.column_span(), span_y = tile.row_span();
    const int cw = span_x * cell_w + (span_x - 1) * across, ch = span_y * cell_h + (span_y - 1) * g;
    auto *card = kit::card(on, {x0 + column * (cell_w + across), y0 + row * (cell_h + g), cw, ch},
                           widgets[0].tile ? lv_obj_get_style_radius(widgets[0].tile, LV_PART_MAIN) : ui::px(24));
    const int disc = std::min(cell_h * 45 / 100, ui::px(54)), x = ui::px(12), bar = std::max(6, ui::px(12));
    kit::box(card, {{x, (cell_h - disc) / 2, disc, disc}, theme::KEY, kit::ROUND});
    const int bx = x + disc + ui::px(12), bw = cell_w - bx - ui::px(16);
    if (bw <= ui::px(20)) continue;
    kit::box(card, {{bx, cell_h / 2 - bar - ui::px(3), bw * 8 / 10, bar}, theme::KEY, bar / 2});
    kit::box(card, {{bx, cell_h / 2 + ui::px(5), bw / 2, bar * 3 / 4}, theme::KEY, bar / 2});
  }
}

static void build_page(int at) {
  auto *home = lv_obj_get_parent(tile_grid);
  const Faces faces;
  const int width = lv_obj_get_width(home), height = lv_obj_get_height(home);
  const int top = lv_obj_get_y(tile_grid);
  // Down to what stands at the foot of the page: the page bar or the Dock.
  const int foot = height - foot_height(applied_foot);
  page.card = lock_layout::on_card();
  if (page.card) {
    page.root = kit::room(home, {0, 0, width, height});
    placeholders(page.root, at, top);
    auto *dim = kit::box(page.root, {{0, 0, width, height}, theme::SCRIM});
    lv_obj_set_style_bg_opa(dim, LV_OPA_60, 0);
    const auto l = lock_layout::card(faces.m, width, foot, lv_font_get_line_height(faces.name));
    auto *card = kit::box(page.root, {l.card, theme::RAISED, ui::px(24), theme::RAISED_LINE});
    build(page, card, l, faces.text, model.title_of(at), faces.name, false);
  } else {
    page.root = kit::room(home, {0, top, width, foot - top});
    build(page, page.root, lock_layout::open(faces.m, width, 0, foot - top), faces.text, "", nullptr, false);
  }
  // Over the tiles' ground and under everything else of the page: the page bar, the Dock, a card.
  lv_obj_set_ignore_layout(page.root, true);
  lv_obj_set_clickable(page.root, true);
  lv_obj_move_to_index(page.root, lv_obj_get_index(tile_grid) + 1);
}

void turned(int at) { lock_now().on_glass(id_of(at)); }

void page_placed(int at) {
  const uint64_t id = id_of(at);
  const bool closed = page_closed(at);
  page.drop();
  if (!closed || !tile_grid) {
    page_id = 0;
    return;
  }
  if (id != page_id) {
    page_id = id;
    page_at = esphome::millis();
    wrong_at = 0;
  }
  build_page(at);
}

void restyle() {
  if (whole) {
    const bool over = whole.keys[lock_layout::CLOSE_KEY] != nullptr;
    open_whole(over);
    arrange();
  }
  if (page) {
    page.drop();
    build_page(applied_page);
  }
}

// ---- What changed comes on the glass ----
// The locked screen claims the glass, or lets go of it.
static void claim() {
  const bool closed = screen_closed();
  if (closed && !owner().held(View::LOCK)) owner().claim(glass_owner::View::LOCK, Rank::LOCK, true);
  if (!closed) owner().release(glass_owner::View::LOCK);
  arrange();
}

static void settle() {
  const bool closed = screen_closed();
  claim();
  // The page on the glass opened or closed: placed again, with its tiles or without. One that closes under someone
  // takes the cards along that were opened from it, but not the keypad of an alarm that is going off (as
  // screen_standby.h).
  if (applied_page >= 0 && model.configured && transfer.whole(model.ready()) &&
      bool(page) != page_closed(applied_page)) {
    if (!page && !(standby().glass.owned() & screen_standby::ALARM)) standby().glass.close_cards();
    apply_page(applied_page);
  }
  if (applied_page >= 0 && model.configured) dock_stand(applied_page);  // its locks
  if (marked != closed) {
    marked = closed;
    refresh_header_only();
  }
}

// From a key of the keypad itself, or from the depth of the API's call: one pass of LVGL later.
static void settle_soon() {
  lv_async_call([](void *) { settle(); }, nullptr);
}

void choose(bool screen, std::vector<uint64_t> pages) {
  ESP_LOGI(TAG, "the screen %s, %u pages lock", screen ? "locks" : "does not lock", unsigned(pages.size()));
  lock_now().choose(screen, std::move(pages));
  if (standby().left_alone()) lock_now().rest();
  // A page that locks is never kept (prepared_pages_lvgl.h), and one kept before it did goes.
  shelf.forget();
  settle_soon();
}

bool set_code(const std::string &salt, const std::string &hash) {
  if (salt.empty() && hash.empty()) lock_now().clear_code();
  else if (!lock_now().set_code(salt, hash)) {
    ESP_LOGW(TAG, "a code came that is none: nothing changed");
    return false;
  }
  settings_screen::restyle();
  ESP_LOGI(TAG, lock_now().code() ? "a new code" : "no code any more");
  wrong_at = 0;
  if (standby().left_alone()) lock_now().rest();
  shelf.forget();
  settle_soon();
  paint();
  return true;
}

// ---- The screen rests ----
bool lock() {
  const bool was_open = lock_now().rest();
  wrong_at = 0;
  close_whole();
  // The finger is kept out at once; the page is drawn without its tiles a pass later, where the loop's stack has the
  // room (screen_standby.h: a standby may come from inside the API's call).
  claim();
  if (was_open) settle_soon();
  return was_open;
}

void tick(uint32_t now) {
  auto &rules = lock_now();
  if (!rules.code()) return;
  rules.tick(now);
  const uint32_t idle = standby().since_finger(now);
  if (idle >= glass_lock::FORGET_MS) {
    if (whole) close_whole();
    else rules.typed_wipe();
  }
  // A page that asks and nobody answers makes way for the Home page, on a locked screen too; the Home page itself goes
  // on asking.
  if (page && !standby().in_standby() && !standby().touched() && applied_page != home_page() &&
      std::min(idle, now - page_at) >= glass_lock::LEAVE_MS) {
    page_at = now;
    standby().go_home(now);
  }
  if (wrong_at && now - wrong_at >= WRONG_MS) wrong_at = 0;
  if (whole && lv_obj_get_width(whole.root) != overlay_card::screen_width()) restyle();  // the glass was turned
  arrange();  // a calibration that ended, a screen that woke
  paint();
}

// ---- At the start ----
static esphome::ESPPreferenceObject kept;

void start() {
  kept = esphome::global_preferences->make_preference<glass_lock::Saved>(0x474C4F31);  // "GLO1"
  auto &rules = lock_now();
  glass_lock::Saved saved;
  if (kept.load(&saved)) rules.restore(saved, esphome::millis());
  rules.save = [](const glass_lock::Saved &now) {
    kept.save(&now);
    esphome::global_preferences->sync();  // at once: pulling the plug must not win back a try
  };
  settings_screen::has_code = has_code;
  claim();
}
}  // namespace lock_view
