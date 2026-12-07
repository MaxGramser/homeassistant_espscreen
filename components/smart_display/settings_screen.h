#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <cstdio>
#include <string>
#include <type_traits>
#include <vector>
#include "battery_status.h"
#include "screen_hooks.h"
#include "screen_settings.h"
#include "screen_text.h"
#include "text_icons.h"
#include "ui_scale.h"

// The settings page on the screen itself (firmware 0.2.44+). It changes the same values ESP Screen
// Manager writes, for the moments you stand in front of the panel instead of behind a browser.
//
// Everything the page shows is one table: `pages[]` of `Row`s. A row knows how to read and write its
// value and what kind of control it needs, so a new setting is one line in that table -- no drawing
// code, no layout. docs/SETTINGS.md walks through adding one end to end.
//
// The model (rows, stepping, the texts) is free of LVGL so tests/test_settings_screen.cpp covers it
// on a PC; the drawing below it is behind SETTINGS_SCREEN_TEST.
namespace settings_screen {

// Values that are not part of the persisted `screen_settings::Settings` block, because that format is
// frozen at version 1: each of these keeps its own preference, so a new option never rewrites the
// old ones. The manager sends the older ones as their own keys in the layout message; dark_mode (firmware
// 0.2.54+) only exists as the screen's own setting and entity, like page_buttons (firmware 0.2.69+): off, the
// Previous and Next bar under the tiles goes and the tiles take its room.
// Swiping is off until someone turns it on, as it always was: a screen that never saved its settings
// stores no choice, so a default of on would turn it on for every screen out there with the update. A screen set
// up with New screen starts with it on instead: its own YAML says SWIPE_PAGES_DEFAULT "1", which the boot
// lambda of packages/core.yaml puts here before runtime_tiles::load_settings() reads a stored choice.
// The house at the far left of the top bar (firmware 0.2.100+, home_button): one tap and the screen is back on page 1,
// from wherever it stands. On page 1 there is nowhere to go, so it is not drawn there and the page title starts at the
// margin as it always did. Off, the bar is exactly what it was.
// They are one record, `beside` (the add-on's SETTINGS_BESIDE_BLOCK, the same keys), which set() compares whole as it
// compares the frozen block: a value added here takes part without a line of its own there. Each keeps its name in
// this namespace, a reference into the record, which is how the rest of the firmware reaches it.
struct Beside {
  int32_t swipe_pages = 0, rotation = 0, auto_home = 1, auto_home_seconds = 120, dark_mode = 0, page_buttons = 1,
          loop_pages = 1, home_button = 1;
  bool operator==(const Beside &other) const { return std::memcmp(this, &other, sizeof(Beside)) == 0; }
};
static_assert(std::has_unique_object_representations_v<Beside>, "int32_t values alone, so they compare byte for byte");
inline Beside beside;
inline int32_t &swipe_pages = beside.swipe_pages, &rotation = beside.rotation, &auto_home = beside.auto_home,
               &auto_home_seconds = beside.auto_home_seconds, &dark_mode = beside.dark_mode,
               &page_buttons = beside.page_buttons, &loop_pages = beside.loop_pages, &home_button = beside.home_button;
// Debug mode: the screen's whole log while on (INFO, and DEBUG where its YAML builds that level), its warnings and
// errors alone while off, which is how a screen starts. Every line the screen writes, to its UART or to a subscriber of
// its log in Home Assistant or Tessera, came with a flash on the live tiles of a Guition 10.1 (2026-10-27,
// docs/PLATFORM_PLAN.md 4.7): two lines of a stream's report every 10 s were enough, and with the log silent a quarter
// of an hour passed without one. The records a crash leaves are warnings and errors and come either way; the
// troubleshooting report turns the mode on for its own 45 seconds of log and back (screen_manager/app/reports.py). The
// logger follows it in runtime_tiles::apply_debug_mode.
inline int32_t debug_mode = 0;
// Whether this board's backlight takes levels (firmware 0.2.90+). The Waveshare's is one line on an I2C expander:
// the panel is lit or it is not, and anything above a hair of a level lights it. A percentage there is a number
// that lies, so the board's own file says so (BACKLIGHT_DIMMABLE) and the rows below follow: the normal brightness
// goes, and standby and night become the switch they really are. ESP Screens reads the same fact from boards.json.
inline bool dimmable = true;
// Whether this board's screen can go dark at all (firmware 0.2.91+). The Waveshare's backlight line also enables
// the boost converter behind its LEDs, and switching that on from a dark screen pulls the 3.3 V rail under the
// brownout level: measured on 2026-09-21, every wake from a dark standby ended in a reset or a dead I2C bus. A
// board that says CAN_STANDBY false never dims, so it has no standby and no night (night is standby with a clock):
// these rows, the entities behind them and the add-on's Settings leave them out, and screen_standby::enter does
// nothing there.
inline bool can_standby = true;
// Whether the glass has a light of its own. A glass of ink has none (docs/PAPER.md): it is read by the light of the
// room, so it has no brightness and no night, and "standby" is the picture it keeps while it rests. Its dark look
// stays: ink and paper traded.
inline bool lit = true;
// What this screen is able to do, in the words ESP Screens reads from its "Screen features" sensor (firmware
// 0.2.99+): one word per ability, space separated, and "none" for a screen that can do none of them. The add-on
// used to read these facts from a table it keeps per board, which is right until a board is changed: a Waveshare
// whose backlight was rewired to a PWM pin (docs/WAVESHARE7.md) really does dim, and the table would keep saying it
// cannot. The screen is the one that knows. One line per ability below, and the add-on skips a word it does not
// know (FEATURES in screen_manager/app/core.py), so this list may grow without an older app minding.
// Whether the glass prints greys now, bound by the profile to the kind of glass (glass_kind::greys).
inline bool (*greys)() = nullptr;
inline std::string features() {
  const struct { bool able; const char *word; } list[] = {
    {dimmable, "dimmable"},     // the backlight takes levels, not only lit or dark
    {can_standby, "standby"},   // the screen can go dark and come back
    {!lit, "paper"},            // its glass is ink without a light: no brightness and no night
    // its glass prints four greys now (the board's setting Greys, features/paper-greys.yaml): the app paints the
    // pictures it sends in four inks, and in two for a paper screen that does not say so
    {greys && greys(), "greys"},
    // it has a battery the top bar can show (firmware 0.41.0, runtime_tiles::find_battery, docs/BATTERY.md)
    {static_cast<bool>(battery_status::level), "battery"},
    // it draws an icon that stands in a text (firmware 0.70.0, text_icons.h): the app sends a known emoji as its icon
    {text_icons::bound, "text_icons"},
  };
  std::string words;
  for (const auto &item : list) {
    if (!item.able) continue;
    if (!words.empty()) words += ' ';
    words += item.word;
  }
  return words.empty() ? "none" : words;
}
// Turning: a half turn keeps the canvas, the grid and the whole size table, so every screen offers it (firmware
// 0.2.80+); a quarter turn only a square screen, whose canvas is the same either way. packages/core.yaml sets this
// from DISPLAY_W == DISPLAY_H at boot.
inline bool quarter_turns = false;

// ------------------------------------------------------------------ the table
// A row is one of these. `group` is no row of its own: it starts the next card of a page, with the words of its label
// above the card when the page has more than one (Standby and Night on Standby & night), and none for a card that only
// stands apart (Debug mode and Restart under This screen's facts).
enum class Kind : uint8_t { page, toggle, number, duration, moment, choice, info, action, group };
// The colour of a part's disc in the menu: the app's own for the same part (PART_LOOK in web/src/model/settings-parts.ts),
// so a part looks the same on the screen as in Screen settings. The colours are theme.h's (theme::PART_*, the drawing
// below); a row without a tone has its glyph without a disc.
enum class Tone : uint8_t { none, display, standby, navigation, screen, extras, plugins };
using Read = int32_t (*)();
using Write = void (*)(int32_t);
using Text = std::string (*)();
using Shown = bool (*)();
using Run = void (*)();

// The page's words are keys into the screen's language (screen.settings in screen_manager/translations, app 0.2.90):
// the table stays constexpr, the text is looked up when a row is drawn.
constexpr uint16_t NO_TEXT = 0xFFFF;
// A row of a plugin (docs/PLUGINS.md, plugin_host.cpp): its own words instead of a key, and its own reader, writer,
// action and text with a context, since a plugin's row reads an entity of its own. Apart from Row, so Tessera's own
// rows, which are constant tables in flash, grow by one pointer and not by seven.
struct Own {
  const char *words = nullptr, *confirm = nullptr;
  void *ctx = nullptr;
  int32_t (*read)(void *) = nullptr;
  void (*write)(void *, int32_t) = nullptr;
  void (*run)(void *) = nullptr;
  std::string (*text)(void *) = nullptr;
  bool (*active)(void *) = nullptr;   // an action that runs now (a test): its row is lit until it stops
};
struct Row {
  Kind kind = Kind::info;
  uint16_t label = NO_TEXT;
  const char *icon = "";              // page rows and actions; a Material Design Icons glyph
  Read read = nullptr;                // toggle, number, duration, moment, choice
  Write write = nullptr;
  int32_t low = 0, high = 0, step = 0;  // number: fixed step; duration: seconds, step from the ladder
  const char *unit = "";              // straight after a number ("%")
  const char *const *options = nullptr;  // choice with the same words in every language ("90°")
  uint16_t option_keys = NO_TEXT;     // choice in words: the key of its first option, the others follow it
  uint8_t option_count = 0;
  Text text = nullptr;                // info
  Run run = nullptr;                  // action
  uint16_t confirm = NO_TEXT;         // action: what the row asks before it does it
  Shown shown = nullptr;              // absent rows: the quarter turns on glass that is not square
  Shown enabled = nullptr;            // greyed out while the switch it depends on is off
  uint8_t opens = 0;                  // page rows: the page they open
  Tone tone = Tone::none;             // page rows: the colour of their disc
  const Own *own = nullptr;          // a plugin's row: its own words and functions
};
// Every reader of a row asks through these, so Tessera's rows and a plugin's are drawn and tapped the same way.
inline bool readable(const Row &row) { return row.read || (row.own && row.own->read); }
inline bool writable(const Row &row) { return row.write || (row.own && row.own->write); }
inline int32_t get(const Row &row) {
  return row.read ? row.read() : row.own && row.own->read ? row.own->read(row.own->ctx) : 0;
}
inline void put(const Row &row, int32_t value) {
  if (row.write) row.write(value);
  else if (row.own && row.own->write) row.own->write(row.own->ctx, value);
}
inline void act(const Row &row) {
  if (row.run) row.run();
  else if (row.own && row.own->run) row.own->run(row.own->ctx);
}

constexpr Row page_row(uint16_t label, const char *icon, uint8_t opens, Tone tone, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::page; r.label = label; r.icon = icon; r.opens = opens; r.tone = tone; r.shown = shown; return r;
}
// The start of the next card, titled by `label` (NO_TEXT for a card without words above it).
constexpr Row group(uint16_t label = NO_TEXT, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::group; r.label = label; r.shown = shown; return r;
}
constexpr Row toggle(uint16_t label, Read read, Write write, Shown shown = nullptr, Shown enabled = nullptr) {
  Row r{}; r.kind = Kind::toggle; r.label = label; r.read = read; r.write = write; r.shown = shown; r.enabled = enabled; return r;
}
constexpr Row number(uint16_t label, Read read, Write write, int32_t low, int32_t high, int32_t step,
                     const char *unit = "", Shown enabled = nullptr, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::number; r.label = label; r.read = read; r.write = write;
  r.low = low; r.high = high; r.step = step; r.unit = unit; r.enabled = enabled; r.shown = shown; return r;
}
constexpr Row duration(uint16_t label, Read read, Write write, int32_t low, int32_t high,
                       Shown enabled = nullptr, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::duration; r.label = label; r.read = read; r.write = write;
  r.low = low; r.high = high; r.enabled = enabled; r.shown = shown; return r;
}
constexpr Row moment(uint16_t label, Read read, Write write, Shown enabled = nullptr, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::moment; r.label = label; r.read = read; r.write = write;
  r.low = 0; r.high = 1439; r.step = 15; r.enabled = enabled; r.shown = shown; return r;
}
constexpr Row choice(uint16_t label, Read read, Write write, const char *const *options, uint8_t count,
                     Shown shown = nullptr) {
  Row r{}; r.kind = Kind::choice; r.label = label; r.read = read; r.write = write;
  r.options = options; r.option_count = count; r.shown = shown; return r;
}
constexpr Row choice(uint16_t label, Read read, Write write, uint16_t option_keys, uint8_t count, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::choice; r.label = label; r.read = read; r.write = write;
  r.option_keys = option_keys; r.option_count = count; r.shown = shown; return r;
}
inline const char *label_text(const Row &row) { return row.own && row.own->words ? row.own->words : screen_text::tr(row.label); }
inline const char *confirm_text(const Row &row) {
  return row.own && row.own->confirm ? row.own->confirm : screen_text::tr(row.confirm);
}
constexpr Row info(uint16_t label, Text text) {
  Row r{}; r.kind = Kind::info; r.label = label; r.text = text; return r;
}
constexpr Row action(uint16_t label, const char *icon, Run run, uint16_t confirm, Shown shown = nullptr) {
  Row r{}; r.kind = Kind::action; r.label = label; r.icon = icon; r.run = run; r.confirm = confirm; r.shown = shown; return r;
}

// ------------------------------------------------------------------ values
// One place where a change is kept, put into effect and sent to the manager, so the add-on's page
// shows what the screen shows. The same path the Home Assistant number entities already take.
inline void (*store)() = nullptr;                          // save the preferences
inline void (*apply)() = nullptr;                          // backlight, rotation, night
inline void (*report)(const char *, int32_t) = nullptr;    // esphome.screen_setting event
inline void changed(const char *key, int32_t value) {
  if (store) store();
  if (apply) apply();
  if (report) report(key, value);
}

// The one way a setting changes, for every writer: the rows below, and the Home Assistant entities of the
// board profile (firmware 0.2.49+). The value is clamped the way the page steps it, a lower brightness pulls
// the two dim levels down with it, and a value the screen already has is not saved, applied or reported
// again: an automation may set it on every light change.
enum class SetResult : uint8_t { unknown, same, changed };
inline SetResult set(const std::string &key, int32_t value) {
  auto &s = screen_settings::current;
  const auto before = s;
  const Beside before_beside = beside;
  int32_t reported = 0;
  auto flag = [](int32_t v) -> int32_t { return v ? 1 : 0; };
  if (key == "standby_enabled") reported = s.standby_enabled = flag(value);
  else if (key == "standby_seconds") reported = s.standby_seconds = std::clamp<int32_t>(value, 60, 86400);
  else if (key == "brightness") {
    reported = s.brightness = std::clamp<int32_t>(value, 5, 100);
    s.standby_brightness = std::min(s.standby_brightness, s.brightness);
    s.night_brightness = std::min(s.night_brightness, s.brightness);
  } else if (key == "standby_brightness") reported = s.standby_brightness = std::clamp<int32_t>(value, 0, s.brightness);
  else if (key == "night_enabled") reported = s.night_enabled = flag(value);
  else if (key == "night_start") reported = s.night_start = std::clamp<int32_t>(value, 0, 1439);
  else if (key == "night_end") reported = s.night_end = std::clamp<int32_t>(value, 0, 1439);
  else if (key == "night_brightness") reported = s.night_brightness = std::clamp<int32_t>(value, 0, s.brightness);
  else if (key == "clock_24h") reported = s.clock_24h = flag(value);
  else if (key == "home_on_standby") reported = s.home_on_standby = flag(value);
  else if (key == "swipe_pages") reported = swipe_pages = flag(value);
  else if (key == "rotation") {
    const int32_t turn = std::clamp<int32_t>(value, 0, 270) / 90 * 90;
    if (turn % 180 && !quarter_turns) return SetResult::unknown;  // a quarter turn only on a square screen
    reported = rotation = turn;
  }
  else if (key == "auto_home") reported = auto_home = flag(value);
  else if (key == "auto_home_seconds") reported = auto_home_seconds = std::clamp<int32_t>(value, 30, 3600);
  else if (key == "dark_mode") reported = dark_mode = flag(value);
  else if (key == "page_buttons") reported = page_buttons = flag(value);
  else if (key == "loop_pages") reported = loop_pages = flag(value);
  else if (key == "home_button") reported = home_button = flag(value);
  else return SetResult::unknown;
  if (s == before && beside == before_beside) return SetResult::same;
  changed(key.c_str(), reported);
  return SetResult::changed;
}

// Debug mode's own write, for its row and its entity: stored and applied as every setting is, and not reported, since it
// is the screen's and Home Assistant's alone and no setting of ESP Screens (whose editor has no row for it).
inline void set_debug_mode(int32_t value) {
  const int32_t on = value ? 1 : 0;
  if (on == debug_mode) return;
  debug_mode = on;
  if (store) store();
  if (apply) apply();
}

// How coarse a duration steps: seconds near the bottom, quarters of an hour at the top. Stepping down
// reads the ladder one second lower, so up and down always land on the same values again.
inline int32_t ladder_step(int32_t seconds) {
  if (seconds < 300) return 30;
  if (seconds < 900) return 60;
  if (seconds < 3600) return 300;
  if (seconds < 7200) return 900;
  return 1800;
}
// The value one press of - or + gives. Moments wrap around midnight; everything else stops at its end.
// `held` is a finger that has been on the key for a while: a time then walks whole hours instead of
// quarters, so setting night from 22:00 to 07:00 is one hold and not thirty-six taps.
inline int32_t stepped(const Row &row, int32_t value, int direction, bool held = false) {
  if (row.kind == Kind::moment) {
    int32_t step = held ? 60 : row.step;
    // From a hold, land on the whole hour first; after that every step is an hour.
    int32_t next = held && value % 60 ? (value / 60) * 60 + (direction > 0 ? 60 : 0) : value + direction * step;
    int32_t span = row.high + 1;
    next %= span;
    return next < 0 ? next + span : next;
  }
  int32_t step = row.kind == Kind::duration ? ladder_step(direction < 0 ? value - 1 : value) : row.step;
  return std::clamp<int32_t>(value + direction * step, row.low, row.high);
}
inline bool at_end(const Row &row, int32_t value, int direction) {
  if (row.kind == Kind::moment) return false;
  return stepped(row, value, direction) == value;
}
// Where the knob of a w by h switch sits: at the left when off, at the right when on, inset all round.
inline int knob_x(int w, int h, bool on) {
  int inset = std::max(2, h / 10), size = h - 2 * inset;
  return on ? w - inset - size : inset;
}

inline std::string duration_text(int32_t seconds) {
  using namespace screen_text;
  if (seconds < 60) return fill(txt::settings_seconds, "n", (int) seconds);
  if (seconds < 3600) return fill(txt::settings_minutes, "n", (int) (seconds / 60));
  int hours = seconds / 3600, minutes = (seconds % 3600) / 60;
  if (!minutes) return fill(txt::settings_hours, "n", hours);
  char two[4];
  snprintf(two, sizeof(two), "%02d", minutes);
  return fill(fill(txt::settings_hours_minutes, "h", hours), "m", two);
}
// Minutes since midnight as the clock on this screen shows them.
inline std::string moment_text(int32_t minutes, bool clock_24h) {
  char buffer[8];
  snprintf(buffer, sizeof(buffer), "%02d:%02d", (int) (minutes / 60 % 24), (int) (minutes % 60));
  return screen_text::clock_text(buffer, clock_24h);
}
// What the right-hand side of a row says. A toggle draws a switch instead, its text is for the tests.
inline std::string value_text(const Row &row) {
  switch (row.kind) {
    case Kind::toggle: return screen_text::tr(get(row) ? screen_text::txt::ha_on : screen_text::txt::ha_off);
    case Kind::number: {
      int value = (int) get(row);
      return strcmp(row.unit, "%") == 0 ? screen_text::percent(value) : std::to_string(value) + row.unit;
    }
    case Kind::duration: return duration_text(get(row));
    case Kind::moment: return moment_text(get(row), screen_settings::current.clock_24h != 0);
    case Kind::choice: {
      int32_t index = get(row);
      if (index < 0 || index >= row.option_count) return "";
      return row.option_keys != NO_TEXT ? screen_text::tr(row.option_keys + index) : row.options[index];
    }
    case Kind::info: return row.text ? row.text() : row.own && row.own->text ? row.own->text(row.own->ctx) : "";
    case Kind::action: return row.own && row.own->text ? row.own->text(row.own->ctx) : "";
    default: return "";
  }
}
inline bool visible_row(const Row &row) { return !row.shown || row.shown(); }
// A plugin's action that is running (plugin API 0.3): lit in the accent, as a row that asks is, until it stops.
inline bool busy_row(const Row &row) {
  return row.kind == Kind::action && row.own && row.own->active && row.own->active(row.own->ctx);
}
inline bool live_row(const Row &row) { return !row.enabled || row.enabled(); }

// A fact a part says of itself in the menu, under its name: "Standby after 10 min". `brief` is the same fact in a word
// or two ("10 min") for a glass whose menu rows have room for one line, where it stands at the right of the name.
struct Fact {
  std::string text, brief;
};
using Facts = std::vector<Fact>;

// A page of the settings: a part the menu opens (Display, Standby & night, ...), the menu itself, the list of plugins or
// a plugin's page. Tessera's own pages are constant tables in flash (below); a board's Extras and the plugins' pages are
// the same Page and Row, built once at the start from what each adds (board_rows, plugin_host.cpp), and drawn, paged and
// summed up by the same code: there is one kind of settings page, whoever brings its rows.
struct Page {
  uint16_t title;
  const Row *rows;
  uint8_t count;
  uint8_t parent = 0;              // where Back goes: the menu, or for a plugin's page the list of plugins
  const char *words = nullptr;     // a plugin's page: its title in its own words
  Facts (*facts)() = nullptr;      // what the part says of itself in the menu; without, the rule of summary() below
  const Own *own = nullptr;        // a plugin's page: its own summary (own->text), plugin API 0.32
};

// ------------------------------------------------------------------ cards and sheets
// What a page shows, read from its table: the rows that show on this screen, cut into cards at its group rows. A card
// is a Piece: its rows [first, first + count) of `rows`, and the group row whose words stand above it (`head`, -1 for
// none). A group with no row that shows is left out with its words, and words stand above the cards only where a page
// has more than one card: a card alone needs no name, the capsule above it has the page's.
struct Piece {
  uint8_t first = 0, count = 0;
  int16_t head = -1;
};
using Sheet = std::vector<Piece>;
struct Visible {
  std::vector<uint8_t> rows;    // index in the page's table of each row that shows, in order
  std::vector<Piece> cards;
};
// Whether the group row at `at` has words to stand above its card.
inline bool row_has_words(const Row *rows, int16_t at) {
  return at >= 0 && (rows[at].own ? rows[at].own->words && *rows[at].own->words : rows[at].label != NO_TEXT);
}
inline Visible visible(const Page &page) {
  Visible v;
  int16_t head = -1;
  bool opened = false;          // a group row was met since the last card
  for (uint8_t i = 0; i < page.count; ++i) {
    const Row &row = page.rows[i];
    if (row.kind == Kind::group) {
      head = visible_row(row) ? (int16_t) i : (int16_t) -2;   // -2: a group that does not show, rows and all
      opened = true;
      continue;
    }
    if (head == -2 || !visible_row(row)) continue;
    if (opened || v.cards.empty()) {
      v.cards.push_back(Piece{(uint8_t) v.rows.size(), 0, row_has_words(page.rows, head) ? head : (int16_t) -1});
      opened = false;
    }
    v.rows.push_back(i);
    ++v.cards.back().count;
  }
  if (v.cards.size() == 1) v.cards[0].head = -1;
  return v;
}

// The room a page has and what its parts take, in pixels: a row, the words above a card, the gap between two cards, a
// card's hairline top and bottom, and the room for cards without and with the pager under them.
struct Room {
  int row = 0, title = 0, gap = 0, line = 1, whole = 0, paged = 0;
};
inline int card_height(const Piece &piece, const Room &room) {
  return (piece.head >= 0 ? room.title : 0) + piece.count * room.row + 2 * room.line;
}
// The rows of a card that fit in `space`, its words included: at least one.
inline int rows_in(int space, bool titled, const Room &room) {
  return std::max(1, (space - (titled ? room.title : 0) - 2 * room.line) / std::max(1, room.row));
}

// The cards of a page on as many sheets as the glass needs, each sheet a page of the pager under it. Every row keeps its
// height on every sheet, so a row stands where it stood and a sheet ends with room to spare rather than with a smaller
// row. A card that fits on a sheet stays whole: it goes to the next sheet rather than being cut. A card taller than a
// sheet is spread evenly over as few sheets as hold it (seven rows on three sheets are 3, 2, 2, never 3, 3, 1), its
// words again above it on each. Without the pager everything fits in `whole`; with it, in `paged`.
inline std::vector<Sheet> paginate(const std::vector<Piece> &cards, const Room &room) {
  int total = 0;
  for (size_t i = 0; i < cards.size(); ++i) total += (i ? room.gap : 0) + card_height(cards[i], room);
  if (total <= room.whole) return {cards};
  std::vector<Sheet> sheets;
  Sheet sheet;
  int used = 0;
  auto place = [&](const Piece &piece) {
    const int need = (sheet.empty() ? 0 : room.gap) + card_height(piece, room);
    if (!sheet.empty() && used + need > room.paged) { sheets.push_back(sheet); sheet.clear(); used = 0; }
    used += (sheet.empty() ? 0 : room.gap) + card_height(piece, room);
    sheet.push_back(piece);
  };
  for (const Piece &card : cards) {
    if (card_height(card, room) <= room.paged) { place(card); continue; }
    if (!sheet.empty()) { sheets.push_back(sheet); sheet.clear(); used = 0; }
    const int per = rows_in(room.paged, card.head >= 0, room);
    const int count = (card.count + per - 1) / per, base = card.count / count, extra = card.count % count;
    int at = card.first;
    for (int i = 0; i < count; ++i) {
      const Piece part{(uint8_t) at, (uint8_t) (base + (i < extra ? 1 : 0)), card.head};
      at += part.count;
      if (i < count - 1) sheets.push_back(Sheet{part}); else place(part);
    }
  }
  if (!sheet.empty()) sheets.push_back(sheet);
  return sheets;
}

// ------------------------------------------------------------------ what a part says of itself
// A summary is a few facts joined by " · ", as the app's Screen settings writes them. The line takes the facts that
// fit whole, from the first, and leaves out the rest: a fact is never cut in a word. `width` measures a text in the
// font the line is drawn in.
template <typename Measure> inline std::string summary_line(const Facts &facts, int room, Measure width) {
  std::string line;
  for (const Fact &fact : facts) {
    if (fact.text.empty()) continue;
    const std::string next = line.empty() ? fact.text : line + " · " + fact.text;
    if (width(next) > room) break;
    line = next;
  }
  return line;
}
// The rule every page without words of its own follows, a board's Extras and a plugin's page alike: what is set, in
// the order of its rows. A number, a time and a duration with their names ("Volume 60 %"), a choice by its word, a
// switch by its name while it is on, a fact by what it says. A switch that is off and an action say nothing. A page
// row says its name: the list of plugins is the plugins' names.
inline Facts said_by_rows(const Page &page) {
  Facts facts;
  for (uint8_t i = 0; i < page.count && facts.size() < 4; ++i) {
    const Row &row = page.rows[i];
    if (!visible_row(row)) continue;
    switch (row.kind) {
      case Kind::number: case Kind::duration: case Kind::moment: {
        const std::string value = value_text(row);
        facts.push_back({std::string(label_text(row)) + " " + value, value});
        break;
      }
      case Kind::choice: case Kind::info: {
        const std::string value = value_text(row);
        if (!value.empty()) facts.push_back({value, value});
        break;
      }
      case Kind::toggle:
        if (readable(row) && get(row)) facts.push_back({label_text(row), ""});
        break;
      case Kind::page: facts.push_back({label_text(row), ""}); break;
      default: break;
    }
  }
  return facts;
}

// ------------------------------------------------------------------ the pages
inline constexpr const char *rotation_options[] = {"0°", "90°", "180°", "270°"};
inline constexpr const char *half_turn_options[] = {"0°", "180°"};
// Whether this screen has a night: night is standby with a clock, and a glass without a light has none.
inline bool has_night() { return can_standby && lit; }

// The parts are the app's (Screen settings in ESP Screens, docs/PAGES.md "Settings"): Display, Standby & night,
// Navigation, then This screen, Extras and Plugins. A part is one page; its rows say what it holds.
//
// Every reader says `-> int32_t` out loud: on the ESP32 that is `long`, and a lambda that returns a plain `int` (a
// ternary, say) then does not convert to Read at all. The Mac's host build accepts it, the board does not.
//
// Display: how the glass looks. Brightness on a backlight that takes levels, the dark look, and turning the screen:
// every board the half turn, a square one the quarter turns as well; one of the two rows shows.
inline constexpr Row display_rows[] = {
  // Brightness only where the glass has a light to set: a glass of ink has none (docs/PAPER.md).
  number(screen_text::txt::settings_brightness, []() -> int32_t { return screen_settings::current.brightness; },
         [](int32_t value) { set("brightness", value); }, 5, 100, 5, "%", nullptr,
         [] { return dimmable && lit; }),
  toggle(screen_text::txt::settings_dark_mode, []() -> int32_t { return dark_mode; },
         [](int32_t value) { set("dark_mode", value); }),
  choice(screen_text::txt::settings_rotation, []() -> int32_t { return rotation >= 180 ? 1 : 0; },
         [](int32_t value) { set("rotation", value ? 180 : 0); },
         half_turn_options, 2, [] { return !quarter_turns; }),
  choice(screen_text::txt::settings_rotation, []() -> int32_t { return rotation / 90; },
         [](int32_t value) { set("rotation", std::clamp<int32_t>(value, 0, 3) * 90); },
         rotation_options, 4, [] { return quarter_turns; }),
};

// Standby & night: when the screen dims by itself, and darker between two times so a panel in a hallway does not light
// up the bedroom. Only on a board whose screen can go dark (can_standby); the night only where the glass is lit.
inline constexpr Row standby_rows[] = {
  group(screen_text::txt::settings_standby),
  toggle(screen_text::txt::settings_auto_standby, []() -> int32_t { return screen_settings::current.standby_enabled; },
         [](int32_t value) { set("standby_enabled", value); },
         [] { return can_standby; }),
  // "After", as under Back to Home: the row stands right under Auto standby, and the longer "Standby after" was cut to
  // "Stan..." beside its keys on every narrow glass.
  duration(screen_text::txt::settings_after, []() -> int32_t { return screen_settings::current.standby_seconds; },
           [](int32_t value) { set("standby_seconds", value); }, 60, 86400,
           [] { return screen_settings::current.standby_enabled != 0; },
           [] { return can_standby; }),
  number(screen_text::txt::settings_standby_brightness, []() -> int32_t { return screen_settings::current.standby_brightness; },
         [](int32_t value) { set("standby_brightness", value); }, 0, 100, 5, "%",
         [] { return screen_settings::current.standby_enabled != 0; },
         [] { return dimmable && can_standby; }),
  // The same setting on a backlight without levels: lit or dark. It writes the same key, so Home Assistant, the
  // app and the screen keep one number between them and a board that can dim shows it as the percentage it is.
  toggle(screen_text::txt::settings_standby_lit, []() -> int32_t { return screen_settings::current.standby_brightness > 0; },
         [](int32_t value) { set("standby_brightness", value ? 100 : 0); },
         [] { return !dimmable && can_standby && lit; },
         [] { return screen_settings::current.standby_enabled != 0; }),
  group(screen_text::txt::settings_night),
  toggle(screen_text::txt::settings_night_mode, []() -> int32_t { return screen_settings::current.night_enabled; },
         [](int32_t value) { set("night_enabled", value); }, has_night),
  moment(screen_text::txt::settings_starts, []() -> int32_t { return screen_settings::current.night_start; },
         [](int32_t value) { set("night_start", value); },
         [] { return screen_settings::current.night_enabled != 0; }, has_night),
  moment(screen_text::txt::settings_ends, []() -> int32_t { return screen_settings::current.night_end; },
         [](int32_t value) { set("night_end", value); },
         [] { return screen_settings::current.night_enabled != 0; }, has_night),
  number(screen_text::txt::settings_night_brightness, []() -> int32_t { return screen_settings::current.night_brightness; },
         [](int32_t value) { set("night_brightness", value); }, 0, 100, 5, "%",
         [] { return screen_settings::current.night_enabled != 0; },
         [] { return dimmable && has_night(); }),
  toggle(screen_text::txt::settings_night_lit, []() -> int32_t { return screen_settings::current.night_brightness > 0; },
         [](int32_t value) { set("night_brightness", value ? 100 : 0); },
         [] { return !dimmable && has_night(); },
         [] { return screen_settings::current.night_enabled != 0; }),
};

// Navigation: how the screen behaves under your finger. Going back to the first page, swiping, the page buttons. The
// clock's 12 or 24 hours is no setting of a screen (app 0.2.90): ESP Screens sends it with the number format, from
// Settings -> Language & region, the one place for every screen.
inline constexpr Row navigation_rows[] = {
  toggle(screen_text::txt::settings_back_to_page_1, []() -> int32_t { return auto_home; },
         [](int32_t value) { set("auto_home", value); }),
  duration(screen_text::txt::settings_after, []() -> int32_t { return auto_home_seconds; },
           [](int32_t value) { set("auto_home_seconds", value); }, 30, 3600,
           [] { return auto_home != 0; }),
  toggle(screen_text::txt::settings_also_on_standby, []() -> int32_t { return screen_settings::current.home_on_standby; },
         [](int32_t value) { set("home_on_standby", value); },
         [] { return can_standby; }),
  toggle(screen_text::txt::settings_swipe_between_pages, []() -> int32_t { return swipe_pages; },
         [](int32_t value) { set("swipe_pages", value); }),
  toggle(screen_text::txt::settings_page_buttons, []() -> int32_t { return page_buttons; },
         [](int32_t value) { set("page_buttons", value); }),
  toggle(screen_text::txt::settings_loop_pages, []() -> int32_t { return loop_pages; },
         [](int32_t value) { set("loop_pages", value); }),
  toggle(screen_text::txt::settings_home_button, []() -> int32_t { return home_button; },
         [](int32_t value) { set("home_button", value); }),
};

// This screen: read-only facts, then the screen's own switches and actions, what you want when something is stuck.
// Both actions take the glass away for a while, so both ask once, in place, before they run.
inline std::string (*name_text)() = nullptr;
inline std::string (*address_text)() = nullptr;
inline std::string (*firmware_text)() = nullptr;
inline std::string (*link_text)() = nullptr;
// The network it holds with its signal, and whether Tessera is there (firmware 0.38.0, GitHub #130): what to look at
// when a screen in a far room keeps waiting. The page tells them again every two seconds while it is open.
inline std::string (*wifi_text)() = nullptr;
inline std::string (*tessera_text)() = nullptr;
inline void (*restart_device)() = nullptr;
// Start the calibration wizard again (firmware 0.2.96+). A resistive panel reads a voltage off the film and has to
// be told what that voltage means in pixels, so it has a wizard; a capacitive one reports the point it was touched
// on and has nothing to fit. ESPHome names no such difference, and this page needs no name for it: the board that
// builds a wizard binds this, every other board leaves it null, and the row shows exactly where there is something
// to run. It closes this page first: the wizard loads a screen of its own and leaves the home page behind it.
inline void (*calibrate_touch)() = nullptr;
inline constexpr Row about_rows[] = {
  info(screen_text::txt::settings_screen, [] { return name_text ? name_text() : std::string(); }),
  info(screen_text::txt::settings_address, [] { return address_text ? address_text() : std::string(); }),
  info(screen_text::txt::settings_wifi, [] { return wifi_text ? wifi_text() : std::string(); }),
  info(screen_text::txt::settings_firmware, [] { return firmware_text ? firmware_text() : std::string(); }),
  info(screen_text::txt::settings_home_assistant, [] { return link_text ? link_text() : std::string(); }),
  info(screen_text::txt::settings_tessera, [] { return tessera_text ? tessera_text() : std::string(); }),
  group(),
  toggle(screen_text::txt::settings_debug_mode, []() -> int32_t { return debug_mode; },
         [](int32_t value) { set_debug_mode(value); }),
  action(screen_text::txt::settings_calibrate_touch, "\U000F01A3", [] { if (calibrate_touch) calibrate_touch(); },
         screen_text::txt::settings_tap_again_to_calibrate, [] { return calibrate_touch != nullptr; }),
  action(screen_text::txt::settings_restart, "\U000F0709", [] { if (restart_device) restart_device(); },
         screen_text::txt::settings_tap_again_to_restart, [] { return restart_device != nullptr; }),
};

// The plugins' pages (docs/PLUGINS.md): built once at the start from what each plugin adds (plugin_host.cpp), after the
// table's own pages. The first is the list of plugins, each opening its own page.
inline std::vector<Page> plugin_pages;
inline bool has_plugin_pages() { return !plugin_pages.empty(); }
constexpr uint8_t PLUGINS_PAGE = 5;  // the first page after the table's own (PAGE_COUNT, checked below)

// A board's extras (docs/SETTINGS.md, "A board's own settings"): rows a feature or a board file adds at boot through its
// hook (BOOT_AUDIO, BOOT_BOARD_SETTINGS in packages/core.yaml), each bound to an ESPHome entity of the screen
// so Home Assistant and the app show and change the same value. The page and its row in the menu are there only when a
// board has some: a screen without stays as it was.
inline std::vector<Row> board_rows;
inline bool has_board_rows() { return !board_rows.empty(); }
constexpr uint8_t BOARD_PAGE = 250;  // beside the numbered pages: the plugins' pages count up from PLUGINS_PAGE

// The menu: the parts in the app's order, in two cards as the app has them, what is the screen's look and behaviour
// above, the screen itself and what was added to it below. The glyphs are the app's (PART_LOOK); a part a screen has
// nothing on leaves the menu.
inline constexpr Row menu_rows[] = {
  page_row(screen_text::txt::settings_display, "\U000F05A8", 1, Tone::display),
  page_row(screen_text::txt::settings_standby_night, "\U000F0594", 2, Tone::standby, [] { return can_standby; }),
  page_row(screen_text::txt::settings_navigation, "\U000F0D76", 3, Tone::navigation),
  group(),
  page_row(screen_text::txt::settings_this_screen, "\U000F061A", 4, Tone::screen),
  page_row(screen_text::txt::settings_extras, "\U000F1542", BOARD_PAGE, Tone::extras, has_board_rows),
  page_row(screen_text::txt::settings_plugins, "\U000F0A66", PLUGINS_PAGE, Tone::plugins, has_plugin_pages),
};

// What Tessera's own parts say of themselves in the menu, in the app's words (editor.screen_settings.parts): the facts
// a person looks for first. A part without its own (Extras, a plugin's page) says what is set (said_by_rows).
inline Facts display_facts() {
  Facts facts;
  if (dimmable && lit) {
    const std::string level = screen_text::percent((int) screen_settings::current.brightness);
    facts.push_back({std::string(screen_text::tr(screen_text::txt::settings_brightness)) + " " + level, level});
  }
  if (dark_mode) facts.push_back({screen_text::tr(screen_text::txt::settings_dark_mode), ""});
  if (rotation) facts.push_back({std::string(screen_text::tr(screen_text::txt::settings_rotation)) + " " +
                                 std::to_string((int) rotation) + "°", ""});
  return facts;
}
inline Facts standby_facts() {
  using namespace screen_text;
  const auto &s = screen_settings::current;
  Facts facts;
  if (!s.standby_enabled) facts.push_back({tr(txt::settings_no_standby), tr(txt::ha_off)});
  else {
    const std::string time = duration_text(s.standby_seconds);
    facts.push_back({fill(txt::settings_standby_after_time, "time", time), time});
  }
  if (has_night() && s.night_enabled) {
    const bool h24 = s.clock_24h != 0;
    facts.push_back({fill(fill(txt::settings_night_from_to, "start", moment_text(s.night_start, h24)), "end",
                          moment_text(s.night_end, h24)), ""});
  }
  return facts;
}
inline Facts navigation_facts() {
  using namespace screen_text;
  Facts facts;
  if (auto_home) {
    const std::string time = duration_text(auto_home_seconds);
    facts.push_back({fill(txt::settings_home_after_time, "time", time), time});
  }
  if (swipe_pages) facts.push_back({tr(txt::settings_swipe_between_pages), ""});
  return facts;
}
inline Facts screen_facts() {
  Facts facts;
  if (name_text) facts.push_back({name_text(), ""});
  if (firmware_text) facts.push_back({std::string(screen_text::tr(screen_text::txt::settings_firmware)) + " " + firmware_text(), ""});
  return facts;
}

inline constexpr Page pages[] = {
  {screen_text::txt::settings_title, menu_rows, (uint8_t) std::size(menu_rows)},
  {screen_text::txt::settings_display, display_rows, (uint8_t) std::size(display_rows), 0, nullptr, display_facts},
  {screen_text::txt::settings_standby_night, standby_rows, (uint8_t) std::size(standby_rows), 0, nullptr, standby_facts},
  {screen_text::txt::settings_navigation, navigation_rows, (uint8_t) std::size(navigation_rows), 0, nullptr, navigation_facts},
  {screen_text::txt::settings_this_screen, about_rows, (uint8_t) std::size(about_rows), 0, nullptr, screen_facts},
};
constexpr uint8_t PAGE_COUNT = (uint8_t) std::size(pages);
static_assert(PLUGINS_PAGE == PAGE_COUNT, "the plugins' pages follow the table's own");
inline uint8_t page_total() { return (uint8_t) (PAGE_COUNT + plugin_pages.size()); }
inline const Page &page_at(uint8_t index) {
  if (index == BOARD_PAGE) {
    static Page board{screen_text::txt::settings_extras, nullptr, 0};
    board.rows = board_rows.data();
    board.count = (uint8_t) std::min<size_t>(board_rows.size(), 255);
    return board;
  }
  return index < PAGE_COUNT || index - PAGE_COUNT >= plugin_pages.size() ? pages[index < PAGE_COUNT ? index : 0]
                                                                        : plugin_pages[index - PAGE_COUNT];
}
inline const char *page_title(const Page &page) {
  // Standby & night on a glass without a night is its standby alone, and says so.
  if (&page == &pages[2] && !has_night()) return screen_text::tr(screen_text::txt::settings_standby);
  return page.words ? page.words : screen_text::tr(page.title);
}
// A page this screen has something on: the menu, and a page with a row that shows. Standby & night on a board that
// cannot go dark has none, and neither has a number past the last page: open() shows the menu for those.
inline bool offered(uint8_t page) {
  if (page == 0) return true;
  if (page != BOARD_PAGE && page >= page_total()) return false;
  return !visible(page_at(page)).rows.empty();
}
// What a page says of itself in the menu: its own facts, a plugin's own summary, or what its rows have set.
inline Facts summary(uint8_t index) {
  const Page &page = page_at(index);
  if (page.facts) return page.facts();
  if (page.own && page.own->text) {
    const std::string said = page.own->text(page.own->ctx);
    return said.empty() ? Facts{} : Facts{{said, ""}};
  }
  return said_by_rows(page);
}

}  // namespace settings_screen

#ifndef SETTINGS_SCREEN_TEST
#include "lvgl.h"
#include "detail_bar.h"
#include "page_bar.h"
#include "theme.h"
#include <functional>

namespace settings_screen {

// Bound by the board profile on boot: the fonts of the board and what the page may do to it. A row's name is in
// row_font, a part's summary and the words above a card in sub_font (both of the screen's fixed set).
inline const lv_font_t *title_font = nullptr, *row_font = nullptr, *icon_font = nullptr, *sub_font = nullptr;
inline std::function<bool()> may_open;   // awake, no calibration, runtime tiles alive
inline std::function<int()> drift;       // how far the finger travelled during this touch
inline std::function<void()> before_open;  // close whatever card is open first
// Holding the top bar opens the page; a finger that travels further than this is swiping, not holding.
inline uint32_t hold_ms = 1500;
inline int hold_limit = 20;
// How far a tap on a row may drift, the same figure the board's own touch guard uses for tiles
// (a centimetre on the resistive CYD, no limit on the capacitive Guition). 0 is no limit.
inline int tap_limit = 0;

// The page while it is on screen; nothing of it exists when it is closed, which is how a 320x240
// board with 60 KB of free heap can afford a settings page at all.
inline lv_obj_t *root = nullptr, *hold_area = nullptr, *hold_bar = nullptr;
inline uint8_t current_page = 0;
// The sheet of the page on the glass, and how many it has.
inline uint8_t sheet = 0, sheet_count = 1;
// A choice whose options are on the glass in place of its page (too many words for its row): the row, and the sheet
// of the page to go back to.
inline int choosing = -1;
inline uint8_t back_sheet = 0;
inline int confirm_row = -1;             // the action row that asked "tap again"
inline lv_timer_t *confirm_timer = nullptr;

// What refresh() keeps up to date on a drawn row.
struct Drawn {
  lv_obj_t *box = nullptr, *value = nullptr, *knob = nullptr, *minus = nullptr, *plus = nullptr, *label = nullptr,
           *sub = nullptr;
  std::array<lv_obj_t *, 4> segs{};
  uint8_t page = 0, row = 0;   // the page and the row of its table
  int room = 0;                // the summary line's width
  bool lit = false;            // drawn in the accent: a row that asks, or an action that runs
};
inline std::array<Drawn, 24> drawn{};
inline uint8_t drawn_count = 0;

inline bool visible() { return root != nullptr; }

// Every size of the page, from the look and the glass (docs/SETTINGS.md, "What the user sees"):
//  * the cards start a look's gap under the capsule (detail_bar::bottom), as a plugin's card does, and keep the capsule's
//    sides; the gap between two cards is the same;
//  * a row is the look's (52 px at 170 dpi, 40 on the compact look at 143), never less than a finger (ui::touch_min),
//    and 11 mm on a glass of 8" and up, as the capsule's keys there; a part in the menu takes a second line for its summary, its two lines with room
//    around them, except on the compact look, where it has one line and a word or two at its right;
//  * a glass of 12 cm and wider shows the parts' list and the part beside each other (split): the list three eighths
//    of the glass, the part as wide as a card's controls may be (ui::control_max_width), the two centred.
struct Metrics {
  bool large, one_line, split;
  int width, height, side, top, gap, row_h, part_h, radius, pad, disc, title_h, switch_w, switch_h, step_h, step_v, seg_w,
      list_x, list_w, pane_x, pane_w;
};
inline Metrics metrics() {
  Metrics m{};
  m.width = lv_display_get_horizontal_resolution(lv_display_get_default());
  m.height = lv_display_get_vertical_resolution(lv_display_get_default());
  // The look decides the class (ui::large), never the width: a 480 px compact panel keeps the small rows.
  m.large = ui::large();
  m.one_line = !m.large;
  m.side = detail_bar::metrics().bar_x;
  m.gap = ui::px(m.large ? 12 : 6);
  m.top = detail_bar::bottom() + m.gap;
  m.row_h = ui::large_glass() ? ui::mm(11) : std::max(ui::px(m.large ? 52 : 40), ui::touch_min());
  // A part's two lines, its name and its summary, with room above and below them; never lower than a row.
  const lv_font_t *said = sub_font ? sub_font : row_font;
  const int lines = (row_font ? lv_font_get_line_height(row_font) : 0) + (said ? lv_font_get_line_height(said) : 0);
  m.part_h = m.one_line ? m.row_h : std::max(m.row_h, lines + 2 * ui::px(m.large ? 7 : 5));
  m.radius = ui::px(m.large ? 22 : 18);
  m.pad = ui::px(m.large ? 16 : 10);
  m.disc = std::max(ui::px(m.large ? 40 : 26), ui::large_glass() ? ui::mm(7) : 0);
  m.switch_w = ui::px(m.large ? 62 : 40);
  m.switch_h = ui::px(m.large ? 34 : 22);
  m.step_h = std::max(ui::px(m.large ? 42 : 30), m.row_h - 2 * ui::px(m.large ? 7 : 5));
  m.step_v = ui::px(m.large ? 84 : 58);
  m.seg_w = ui::px(m.large ? 58 : 44);
  const lv_font_t *words = m.one_line || !sub_font ? row_font : sub_font;
  m.title_h = (words ? lv_font_get_line_height(words) : ui::px(16)) + ui::px(m.large ? 10 : 6);
  m.split = m.width >= ui::mm(120);
  if (m.split) {
    m.list_w = m.width * 3 / 8;
    m.pane_w = std::min(ui::control_max_width(), m.width - 2 * m.side - m.list_w - 2 * m.gap);
    m.list_x = (m.width - (m.list_w + 2 * m.gap + m.pane_w)) / 2;
    m.pane_x = m.list_x + m.list_w + 2 * m.gap;
  } else {
    m.pane_w = std::min(ui::control_max_width(), m.width - 2 * m.side);
    m.pane_x = (m.width - m.pane_w) / 2;
  }
  return m;
}
// The room of a pane under the capsule, with and without the pager at the foot of the glass, in rows of `row`.
inline Room room_of(const Metrics &m, int row) {
  Room r;
  r.row = row;
  r.title = m.title_h;
  r.gap = m.gap;
  r.line = theme::hairline();
  r.whole = m.height - m.top - m.side;
  r.paged = m.height - m.top - page_bar::height() - m.gap / 2;
  return r;
}

inline lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h) {
  auto *obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_remove_flag(obj, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, w, h);
  return obj;
}
inline lv_obj_t *text(lv_obj_t *parent, const std::string &value, const lv_font_t *font, theme::Role color,
                      lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  auto *label = lv_label_create(parent);
  lv_label_set_text(label, value.c_str());
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, theme::color(color), 0);
  lv_obj_set_style_text_align(label, align, 0);
  lv_obj_set_height(label, lv_font_get_line_height(font));
  return label;
}
inline int text_width(const std::string &value, const lv_font_t *font) {
  if (!font || value.empty()) return 0;
  lv_point_t size;
  lv_text_get_size(&size, value.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
  return size.x;
}
inline const lv_font_t *glyphs() { return icon_font ? icon_font : row_font; }
inline const lv_font_t *small_font() { return sub_font ? sub_font : row_font; }
// A glyph of the icon font, its label as wide as the glyph.
inline lv_obj_t *glyph(lv_obj_t *parent, const char *codepoint, theme::Role color, int x, int h) {
  auto *g = text(parent, codepoint, glyphs(), color);
  lv_obj_set_width(g, LV_SIZE_CONTENT);
  lv_obj_set_pos(g, x, (h - lv_font_get_line_height(glyphs())) / 2);
  return g;
}
inline int glyph_w() { return lv_font_get_line_height(glyphs()); }
inline void draw();

// ---- the controls on a row ----
// A round key in the grey stepper, as the - and + of a number's card: the finger sees the press in the same frame,
// and it takes touches over the whole height of its row.
inline lv_obj_t *key(lv_obj_t *parent, const char *codepoint, int x, int y, int size, int reach, lv_event_cb_t handler,
                     void *data) {
  auto *button = plain(parent, x, y, size, size);
  lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(button, theme::color(theme::STEPPER_KEY), 0);
  lv_obj_set_style_bg_color(button, theme::color(theme::STEPPER_KEY_PRESSED), LV_STATE_PRESSED);
  // As a tile's stepper (tile_controls_lvgl.h, style_panel): on paper the pill has the rim and its keys are its own
  // parts, so no line of a key runs into the pill's.
  theme::rim(button, false);
  lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_ext_click_area(button, reach);
  // A key that does nothing now is faint where the glass shows that (theme::gone).
  lv_obj_set_style_opa(button, theme::gone(LV_OPA_40), LV_STATE_DISABLED);
  auto *label = text(button, codepoint, glyphs(), theme::INK);
  lv_obj_set_width(label, LV_SIZE_CONTENT);
  lv_obj_center(label);
  lv_obj_add_event_cb(button, handler, LV_EVENT_SHORT_CLICKED, data);
  lv_obj_add_event_cb(button, handler, LV_EVENT_LONG_PRESSED_REPEAT, data);
  return button;
}
// Not an lv_switch: the row itself is the target, so the pill only has to show the state and can
// never swallow half the taps that land next to it.
inline lv_obj_t *pill(lv_obj_t *parent, int x, int y, int w, int h, bool on) {
  auto *track = plain(parent, x, y, w, h);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);
  int inset = std::max(2, h / 10), size = h - 2 * inset;
  auto *knob = plain(track, knob_x(w, h, on), inset, size, size);
  lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
  theme::toggle(track, knob, on, theme::hex(theme::ACCENT));
  return knob;
}
inline void move_knob(Drawn &d, const Row &row) {
  if (!d.knob) return;
  auto *track = lv_obj_get_parent(d.knob);
  bool on = get(row) != 0;
  // Setting a style always repaints, so only a real change sets it; lv_obj_set_x checks by itself.
  const lv_color_t color = theme::color(on ? theme::ACCENT : theme::TOGGLE_OFF);
  if (!lv_color_eq(lv_obj_get_style_bg_color(track, LV_PART_MAIN), color)) theme::toggle(track, d.knob, on, theme::hex(theme::ACCENT));
  // The size pill() gave the track, not its coordinates: draw() ends in refresh() before LVGL has laid the
  // new page out, when every width still reads 0 and a switch that is on would show its knob at the left.
  lv_obj_set_x(d.knob, knob_x(lv_obj_get_style_width(track, LV_PART_MAIN), lv_obj_get_style_height(track, LV_PART_MAIN), on));
}
// A segment of a choice: the one chosen in the accent with its word on it, the others on the grey track.
inline void paint_segment(lv_obj_t *seg, bool chosen) {
  const lv_opa_t opa = chosen ? LV_OPA_COVER : LV_OPA_TRANSP;
  if (lv_obj_get_style_bg_opa(seg, LV_PART_MAIN) != opa) lv_obj_set_style_bg_opa(seg, opa, 0);
  if (chosen) theme::ground(seg, theme::ACCENT);
  if (auto *word = lv_obj_get_child(seg, 0)) {
    const lv_color_t ink = theme::color(chosen ? theme::ON_ACCENT : theme::INK);
    if (!lv_color_eq(lv_obj_get_style_text_color(word, LV_PART_MAIN), ink)) lv_obj_set_style_text_color(word, ink, 0);
  }
}
// The colour of a part's disc.
inline theme::Role disc_role(Tone tone) {
  switch (tone) {
    case Tone::display: return theme::PART_DISPLAY;
    case Tone::standby: return theme::PART_STANDBY;
    case Tone::navigation: return theme::PART_NAVIGATION;
    case Tone::screen: return theme::PART_SCREEN;
    case Tone::extras: return theme::PART_EXTRAS;
    default: return theme::PART_PLUGINS;
  }
}
// The words of a choice's option.
inline std::string option_text(const Row &row, int index) {
  if (index < 0 || index >= row.option_count) return "";
  return row.option_keys != NO_TEXT ? screen_text::tr(row.option_keys + index) : row.options[index];
}
// The width of each segment of a choice in its row, or 0 for all when its words do not fit beside the row's name: the
// choice then shows its word and opens its options on a sheet of their own.
inline int segment_width(const Metrics &m, const Row &row, int room) {
  if (row.option_count < 2 || row.option_count > 4) return 0;
  int widest = 0;
  for (int i = 0; i < row.option_count; ++i) widest = std::max(widest, text_width(option_text(row, i), row_font));
  const int seg = std::max(m.seg_w, widest + 2 * ui::px(m.large ? 12 : 8));
  const int need = seg * row.option_count + 2 * (ui::px(3) + theme::shape_rim()) + m.pad * 3 / 4 + text_width(label_text(row), row_font);
  return need <= room ? seg : 0;
}
// The widest value a stepper shows, so its middle keeps one width whatever it says.
inline int widest_value(const Row &row) {
  std::string samples[3];
  if (row.kind == Kind::moment) {
    const bool h24 = screen_settings::current.clock_24h != 0;
    samples[0] = moment_text(1305, h24); samples[1] = moment_text(1425, h24); samples[2] = moment_text(705, h24);
  } else if (row.kind == Kind::duration) {
    samples[0] = duration_text(row.high); samples[1] = duration_text(std::min<int32_t>(row.high, 85500));
    samples[2] = duration_text(std::min<int32_t>(row.high, 3000));
  } else {
    samples[0] = value_text(row);
    const bool percent = row.unit && strcmp(row.unit, "%") == 0;
    samples[1] = percent ? screen_text::percent((int) row.high) : std::to_string((int) row.high) + row.unit;
    samples[2] = percent ? screen_text::percent((int) row.low) : std::to_string((int) row.low) + row.unit;
  }
  int widest = 0;
  for (const auto &s : samples) widest = std::max(widest, text_width(s, row_font));
  return widest;
}

// After any change: every drawn row tells its own value again, and a part in the list its summary. Cheap (a few dozen
// labels) and it keeps rows that lean on each other honest: lowering Brightness also lowers the two dim levels, and the
// list beside a part says what changed in it at once. The board runs it after a change from Home Assistant too, so a
// text is only set when it differs.
inline void refresh() {
  if (!root) return;
  auto measure = [](const std::string &s) { return text_width(s, small_font()); };
  for (uint8_t i = 0; i < drawn_count; ++i) {
    Drawn &d = drawn[i];
    const Page &page = page_at(d.page);
    if (d.row >= page.count) continue;
    const Row &row = page.rows[d.row];
    // An action that started or stopped running draws the page again, lit or not (a handful of rows).
    if (row.kind == Kind::action && row.own && row.own->active && d.lit != (busy_row(row) || confirm_row == d.row)) {
      draw();
      return;
    }
    if (row.kind == Kind::page) {
      const Facts facts = summary(row.opens);
      if (d.sub) {
        const std::string line = summary_line(facts, d.room, measure);
        if (line != lv_label_get_text(d.sub)) lv_label_set_text(d.sub, line.c_str());
      } else if (d.value) {
        const std::string brief = facts.empty() ? std::string() : facts.front().brief;
        if (brief != lv_label_get_text(d.value)) lv_label_set_text(d.value, brief.c_str());
      }
      continue;
    }
    if (d.value) {
      const std::string text = value_text(row);
      if (text != lv_label_get_text(d.value)) lv_label_set_text(d.value, text.c_str());
    }
    if (d.knob) move_knob(d, row);
    if (d.segs[0] && readable(row))
      for (int s = 0; s < (int) d.segs.size() && d.segs[s]; ++s) paint_segment(d.segs[s], get(row) == s);
    // A row whose switch is off (night times, the standby levels) is there but does nothing, and says so.
    const bool live = live_row(row);
    // A row that waits is dimmed where the glass shows that (theme::whole): its words must still be read.
    const lv_opa_t opa = live ? LV_OPA_COVER : theme::whole(LV_OPA_50);
    if (d.box && lv_obj_get_style_opa(d.box, LV_PART_MAIN) != opa) lv_obj_set_style_opa(d.box, opa, 0);
    for (auto *k : {d.minus, d.plus}) {
      if (!k || !readable(row)) continue;
      const bool off = !live || at_end(row, get(row), k == d.minus ? -1 : 1);
      if (off) lv_obj_add_state(k, LV_STATE_DISABLED); else lv_obj_remove_state(k, LV_STATE_DISABLED);
    }
  }
}

inline void forget_confirm() {
  if (confirm_timer) { lv_timer_delete(confirm_timer); confirm_timer = nullptr; }
  confirm_row = -1;
}

// ---- events ----
inline bool steady(int limit) { return !drift || limit <= 0 || drift() <= limit; }
// Holding - or + repeats, but at the pace of the climate card (five a second) instead of LVGL's ten.
// After a second of holding the steps grow; a single tap is always the small step.
inline uint32_t last_repeat = 0;
inline uint8_t repeats = 0;
constexpr uint8_t REPEATS_BEFORE_FAST = 5;
inline void step_event(lv_event_t *event) {
  if (!steady(tap_limit)) return;
  bool held = false;
  if (lv_event_get_code(event) == LV_EVENT_LONG_PRESSED_REPEAT) {
    uint32_t now = lv_tick_get();
    if (now - last_repeat < 200) return;
    last_repeat = now;
    if (repeats < 255) ++repeats;
    held = repeats > REPEATS_BEFORE_FAST;
  } else {
    repeats = 0;
  }
  int data = (int) (intptr_t) lv_event_get_user_data(event);
  const Page &page = page_at(current_page);
  uint8_t index = (uint8_t) (data >> 1);
  if (index >= page.count) return;
  const Row &row = page.rows[index];
  if (!readable(row) || !writable(row) || !live_row(row)) return;
  int32_t value = get(row);
  int32_t next = stepped(row, value, data & 1 ? 1 : -1, held);
  if (next == value) return;
  put(row, next);
  refresh();
}
// The part a wide glass shows beside its list: the page open, or for the menu its first part.
inline uint8_t shown_part() {
  if (current_page != 0) return current_page;
  for (const Row &row : menu_rows)
    if (row.kind == Kind::page && visible_row(row)) return row.opens;
  return 1;
}
inline void go(uint8_t page) {
  current_page = page;
  sheet = 0;
  choosing = -1;
  forget_confirm();
  draw();
}
inline void row_event(lv_event_t *event) {
  if (!steady(tap_limit)) return;
  int index = (int) (intptr_t) lv_event_get_user_data(event);
  const Page &page = page_at(current_page);
  if (index < 0 || index >= page.count) return;
  const Row &row = page.rows[index];
  if (!live_row(row)) return;
  if (row.kind == Kind::page) { go(row.opens); return; }
  if (row.kind == Kind::toggle && readable(row) && writable(row)) { put(row, get(row) ? 0 : 1); refresh(); return; }
  if (row.kind == Kind::choice && readable(row) && writable(row) && row.option_count) {
    // A choice in a row of its own words: its options on a sheet, the one it has marked.
    back_sheet = sheet;
    choosing = index;
    sheet = (uint8_t) 0;
    forget_confirm();
    draw();
    return;
  }
  if (row.kind == Kind::action) {
    // Nothing on this page is worth a dialog, except the rows that take the screen away for a while: they ask once,
    // in place, and forget the question after five seconds. A plugin's action without a question runs at once.
    if (row.confirm == NO_TEXT && !(row.own && row.own->confirm)) { act(row); refresh(); return; }
    if (confirm_row == index) { forget_confirm(); act(row); return; }
    forget_confirm();
    confirm_row = index;
    confirm_timer = lv_timer_create([](lv_timer_t *) { forget_confirm(); draw(); }, 5000, nullptr);
    lv_timer_set_repeat_count(confirm_timer, 1);
    draw();
  }
}
// A segment of a choice: the row in the high bits, the option in the low three.
inline void segment_event(lv_event_t *event) {
  if (!steady(tap_limit)) return;
  const int data = (int) (intptr_t) lv_event_get_user_data(event);
  const Page &page = page_at(current_page);
  const int index = data >> 3, option = data & 7;
  if (index >= page.count) return;
  const Row &row = page.rows[index];
  if (!live_row(row) || !writable(row)) return;
  put(row, option);
  refresh();
}
// An option on the sheet of a choice: chosen, and back to the page.
inline void option_event(lv_event_t *event) {
  if (!steady(tap_limit)) return;
  const int option = (int) (intptr_t) lv_event_get_user_data(event);
  const Page &page = page_at(current_page);
  if (choosing >= 0 && choosing < page.count) put(page.rows[choosing], option);
  choosing = -1;
  sheet = back_sheet;
  draw();
}
// A part in the list beside the part on a wide glass.
inline void list_event(lv_event_t *event) {
  if (!steady(tap_limit)) return;
  const int index = (int) (intptr_t) lv_event_get_user_data(event);
  if (index < 0 || index >= (int) std::size(menu_rows)) return;
  go(menu_rows[index].opens);
}
inline void close();
inline void back_event(lv_event_t *) {
  forget_confirm();
  if (choosing >= 0) { choosing = -1; sheet = back_sheet; draw(); return; }
  const uint8_t parent = page_at(current_page).parent;
  // On a wide glass the list is beside every part: Back from a part closes the page, from a plugin's page it goes to
  // the list of plugins.
  if (current_page == 0 || (metrics().split && parent == 0)) { close(); return; }
  go(parent);
}
inline void pager_step(int step) {
  const int next = std::clamp<int>((int) sheet + step, 0, std::max(0, (int) sheet_count - 1));
  if (next == sheet) return;
  sheet = (uint8_t) next;
  forget_confirm();
  draw();
}

// ---- drawing ----
// A row in its card: `index` its row in `page`'s table (an option's number on a choice's sheet), `place` how it is
// drawn: a row of the page, a part in the list beside it, or an option.
enum class Place : uint8_t { page, list, option };
inline void draw_row(lv_obj_t *card, const Metrics &m, const Page &page, uint8_t page_index, uint8_t index, int y,
                     int w, int h, bool round, Place place, bool chosen, bool brief) {
  const Row *rowp = place == Place::option ? nullptr : &page.rows[index];
  const bool asking = rowp && rowp->kind == Kind::action && confirm_row == index && place == Place::page;
  const bool lit = asking || (rowp && busy_row(*rowp));
  // A row past what refresh() keeps (24 rows on the glass at once) is drawn all the same and not kept up to date.
  Drawn spare, *d = nullptr;
  if (place != Place::option) {
    d = drawn_count < drawn.size() ? &drawn[drawn_count++] : &spare;
    *d = Drawn{};
    d->page = page_index;
    d->row = index;
    d->lit = lit;
  }
  auto *box = plain(card, 0, y, w, h);
  if (d) d->box = box;
  if (round) lv_obj_set_style_radius(box, std::max(0, m.radius - theme::hairline()), 0);
  const Kind kind = rowp ? rowp->kind : Kind::choice;
  const bool tappable = place != Place::page || kind == Kind::page || kind == Kind::toggle || kind == Kind::action ||
                        (kind == Kind::choice && !segment_width(m, *rowp, w - 2 * m.pad));
  if (lit) {
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    theme::ground(box, theme::ACCENT);
  } else if (chosen && place == Place::list) {
    // The part on the glass beside the list: a rounded mark inside its row, as Home Assistant's sidebar marks the page
    // it shows; in the pale accent, or on paper a rim of ink (theme::ground).
    const int inset = ui::px(m.large ? 4 : 3);
    auto *mark = plain(box, inset, inset, w - 2 * inset, h - 2 * inset);
    lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(mark, std::max(0, m.radius - inset), 0);
    theme::ground(mark, theme::ACCENT_TINT);
  }
  if (tappable) {
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(box, theme::color(lit ? theme::ACCENT_PRESSED : theme::CARD_PRESSED), LV_STATE_PRESSED);
    lv_event_cb_t handler = place == Place::list ? list_event : place == Place::option ? option_event : row_event;
    lv_obj_add_event_cb(box, handler, LV_EVENT_SHORT_CLICKED, (void *) (intptr_t) index);
  }
  const theme::Role ink = lit ? theme::ON_ACCENT : theme::INK;
  const int between = m.pad * 3 / 4, label_h = lv_font_get_line_height(row_font);
  int left = m.pad, right = w - m.pad;

  // The start: a part's disc in its colour, or a page row's glyph.
  if (rowp && kind == Kind::page && *rowp->icon) {
    if (rowp->tone != Tone::none) {
      auto *disc = plain(box, left, (h - m.disc) / 2, m.disc, m.disc);
      lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
      lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
      theme::ground(disc, disc_role(rowp->tone));
      auto *g = text(disc, rowp->icon, glyphs(), theme::ON_ACCENT);
      lv_obj_set_width(g, LV_SIZE_CONTENT);
      lv_obj_center(g);
      left += m.disc + between;
    } else {
      glyph(box, rowp->icon, lit ? theme::ON_ACCENT : theme::ROW_ICON, left, h);
      left += glyph_w() + between;
    }
  }

  // The end: what the row does, from the right.
  if (place == Place::option) {
    if (chosen) { glyph(box, "\U000F012C", theme::ACCENT, right - glyph_w(), h); }
    right -= glyph_w() + between;
  } else if (kind == Kind::page) {
    if (place != Place::list) {
      glyph(box, "\U000F0142", theme::CHEVRON, right - glyph_w(), h);
      right -= glyph_w() + between;
    }
  } else if (kind == Kind::toggle) {
    d->knob = pill(box, right - m.switch_w, (h - m.switch_h) / 2, m.switch_w, m.switch_h, readable(*rowp) && get(*rowp));
    right -= m.switch_w + between;
  } else if (kind == Kind::number || kind == Kind::duration || kind == Kind::moment) {
    // The keys keep clear of the pill's line where the glass draws one (on paper, theme::shape_rim), so the two never meet.
    const int inset = ui::px(3) + theme::shape_rim(), size = m.step_h - 2 * inset;
    const int value_w = std::max(m.step_v, widest_value(*rowp) + ui::px(8));
    const int width = 2 * size + value_w + 2 * inset, x = right - width, y0 = (h - m.step_h) / 2;
    auto *capsule = plain(box, x, y0, width, m.step_h);
    lv_obj_set_style_bg_opa(capsule, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(capsule, LV_RADIUS_CIRCLE, 0);
    theme::ground(capsule, theme::TRACK);
    const int reach = std::max(0, (h - size) / 2 - inset);
    d->minus = key(capsule, "\U000F0374", inset, inset, size, reach, step_event, (void *) (intptr_t) (index * 2));
    d->plus = key(capsule, "\U000F0415", width - inset - size, inset, size, reach, step_event,
                  (void *) (intptr_t) (index * 2 + 1));
    d->value = text(capsule, value_text(*rowp), row_font, theme::INK, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_width(d->value, value_w);
    lv_obj_set_pos(d->value, inset + size, (m.step_h - label_h) / 2);
    right -= width + between;
  } else if (kind == Kind::choice) {
    const int seg = segment_width(m, *rowp, w - 2 * m.pad);
    if (seg) {
      const int inset = ui::px(3) + theme::shape_rim(), width = seg * rowp->option_count + 2 * inset, y0 = (h - m.step_h) / 2;
      auto *track = plain(box, right - width, y0, width, m.step_h);
      lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
      lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);
      theme::ground(track, theme::TRACK);
      for (int i = 0; i < rowp->option_count && i < (int) d->segs.size(); ++i) {
        auto *s = plain(track, inset + i * seg, inset, seg, m.step_h - 2 * inset);
        lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, 0);
        lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(s, std::max(0, (h - m.step_h) / 2));
        auto *word = text(s, option_text(*rowp, i), row_font, theme::INK, LV_TEXT_ALIGN_CENTER);
        lv_obj_set_width(word, seg);
        lv_obj_set_pos(word, 0, (m.step_h - 2 * inset - label_h) / 2);
        lv_obj_add_event_cb(s, segment_event, LV_EVENT_SHORT_CLICKED, (void *) (intptr_t) (index * 8 + i));
        d->segs[i] = s;
      }
      right -= width + between;
    } else {
      glyph(box, "\U000F0142", theme::CHEVRON, right - glyph_w(), h);
      right -= glyph_w() + between;
      const std::string value = value_text(*rowp);
      const int value_w = std::min(text_width(value, row_font), (right - left) / 2);
      d->value = text(box, value, row_font, theme::MUTED, LV_TEXT_ALIGN_RIGHT);
      lv_obj_set_width(d->value, value_w);
      lv_obj_set_pos(d->value, right - value_w, (h - label_h) / 2);
      right -= value_w + between;
    }
  } else if (kind == Kind::action) {
    // An action's glyph stands at the end of its row, in the accent its name has; a plugin's action may say how it is
    // going beside it ("Playing", plugin API 0.3).
    if (*rowp->icon) {
      glyph(box, rowp->icon, lit ? theme::ON_ACCENT : theme::ACCENT, right - glyph_w(), h);
      right -= glyph_w() + between;
    }
    if (rowp->own && rowp->own->text) {
      const int value_w = (right - left) / 2;
      d->value = text(box, value_text(*rowp), row_font, lit ? theme::ON_ACCENT : theme::MUTED, LV_TEXT_ALIGN_RIGHT);
      lv_obj_set_width(d->value, value_w);
      lv_obj_set_pos(d->value, right - value_w, (h - label_h) / 2);
      right -= value_w + between;
    }
  } else if (kind == Kind::info) {
    const std::string value = value_text(*rowp);
    const int value_w = std::min(std::max(text_width(value, row_font), (right - left) / 3), (right - left) * 3 / 5);
    d->value = text(box, value, row_font, theme::MUTED, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_width(d->value, value_w);
    lv_obj_set_pos(d->value, right - value_w, (h - label_h) / 2);
    right -= value_w + between;
  }

  // The name, and under it a part's summary; on one line, a word or two of it at the right.
  const std::string name = place == Place::option ? option_text(page.rows[choosing], index)
                           : asking               ? std::string(confirm_text(*rowp))
                                                  : std::string(label_text(*rowp));
  const theme::Role name_ink = rowp && kind == Kind::action && !lit ? theme::ACCENT : ink;
  if (rowp && kind == Kind::page) {
    const Facts facts = summary(rowp->opens);
    if (brief) {
      const std::string brief = facts.empty() ? std::string() : facts.front().brief;
      const int brief_w = std::min(text_width(brief, row_font), (right - left) / 2);
      d->value = text(box, brief, row_font, theme::MUTED, LV_TEXT_ALIGN_RIGHT);
      lv_obj_set_width(d->value, brief_w);
      lv_obj_set_pos(d->value, right - brief_w, (h - label_h) / 2);
      if (brief_w) right -= brief_w + between;
    } else {
      const int sub_h = lv_font_get_line_height(small_font()), top = (h - label_h - sub_h) / 2;
      d->room = right - left;
      auto measure = [](const std::string &s) { return text_width(s, small_font()); };
      d->sub = text(box, summary_line(facts, d->room, measure), small_font(), theme::MUTED);
      lv_obj_set_width(d->sub, d->room);
      lv_obj_set_pos(d->sub, left, top + label_h);
      d->label = text(box, name, row_font, name_ink);
      lv_obj_set_width(d->label, right - left);
      lv_obj_set_pos(d->label, left, top);
      if (lv_label_get_text(d->sub)[0]) return;
      lv_obj_set_y(d->label, (h - label_h) / 2);   // nothing to say: the name alone, in the middle
      return;
    }
  }
  auto *label = text(box, name, row_font, name_ink);
  lv_obj_set_width(label, std::max(0, right - left));
  lv_obj_set_pos(label, left, (h - label_h) / 2);
  if (d) d->label = label;
}

// The cards of one sheet of a page in a pane `x` to `x + w`: each card's words above it, its rows, the gap between.
inline void draw_sheet(const Metrics &m, const Page &page, uint8_t page_index, const Visible &v, const Sheet &cards,
                       int x, int w, int row_h, Place place, int chosen, bool brief) {
  int y = m.top;
  const lv_font_t *words = m.one_line ? row_font : small_font();
  for (const Piece &piece : cards) {
    if (piece.head >= 0) {
      auto *title = text(root, label_text(page.rows[piece.head]), words, theme::MUTED);
      lv_obj_set_width(title, w - 2 * m.pad);
      lv_obj_set_pos(title, x + m.pad, y + m.title_h - lv_font_get_line_height(words) - ui::px(m.large ? 4 : 2));
      y += m.title_h;
    }
    // The card's hairline is the glass's (theme::hairline: one pixel lit, a line of ink on paper), and its rows lie
    // inside it.
    const int line = theme::hairline(), h = piece.count * row_h + 2 * line;
    auto *card = plain(root, x, y, w, h);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(card, theme::color(theme::CARD), 0);
    lv_obj_set_style_radius(card, m.radius, 0);
    lv_obj_set_style_border_width(card, line, 0);
    lv_obj_set_style_border_color(card, theme::color(theme::LINE), 0);
    for (uint8_t i = 0; i < piece.count; ++i) {
      const uint8_t at = place == Place::option ? (uint8_t) (piece.first + i) : v.rows[piece.first + i];
      const bool round = i == 0 || i + 1 == piece.count;
      draw_row(card, m, page, page_index, at, i * row_h, w - 2 * line, row_h, round, place, chosen == at, brief);
    }
    y += h + m.gap;
  }
}

inline void draw() {
  if (!root) return;
  const Metrics m = metrics();
  lv_obj_clean(root);
  drawn_count = 0;

  // On a wide glass the menu is the list beside its first part, and that part is the page open.
  if (m.split && current_page == 0) current_page = shown_part();
  const uint8_t part = current_page;
  const Page &page = page_at(part);
  if (choosing >= page.count) choosing = -1;
  const bool options = choosing >= 0;
  // The top bar of every page a tap opens (detail_bar): the back key and the page's name, or the choice's.
  detail_bar::make(root, options ? label_text(page.rows[choosing]) : page_title(page), {detail_bar::BACK, back_event});
  // The list of parts beside the part, on a wide glass: at most six parts in two cards, which a glass of 12 cm and
  // wider holds at once.
  if (m.split) {
    const Page &menu = pages[0];
    const Visible v = visible(menu);
    const uint8_t selected = page.parent ? page.parent : part;
    int chosen = -1;
    for (uint8_t i = 0; i < menu.count; ++i)
      if (menu.rows[i].kind == Kind::page && menu.rows[i].opens == selected) chosen = i;
    draw_sheet(m, menu, 0, v, v.cards, m.list_x, m.list_w, m.part_h, Place::list, chosen, m.one_line);
  }

  // The page, or the options of a choice.
  Visible v;
  int row_h = m.row_h;
  bool brief = m.one_line;
  if (options) {
    const Row &row = page.rows[choosing];
    v.cards.push_back(Piece{0, row.option_count, -1});
  } else {
    v = visible(page);
    for (uint8_t i : v.rows)
      if (page.rows[i].kind == Kind::page) row_h = m.part_h;
  }
  auto sheets = paginate(v.cards, room_of(m, row_h));
  // Parts take a second line for their summary only where that keeps them on one sheet, or where they need more
  // sheets either way: on a low glass a word or two at their right rather than a part alone on a second sheet.
  if (row_h == m.part_h && !brief && sheets.size() > 1) {
    auto single = paginate(v.cards, room_of(m, m.row_h));
    if (single.size() == 1) {
      sheets = std::move(single);
      row_h = m.row_h;
      brief = true;
    }
  }
  sheet_count = (uint8_t) std::max<size_t>(1, sheets.size());
  sheet = std::min<uint8_t>(sheet, sheet_count - 1);
  if (!sheets.empty() && !sheets[sheet].empty())
    draw_sheet(m, page, part, v, sheets[sheet], m.pane_x, m.pane_w, row_h, options ? Place::option : Place::page,
               options ? (int) get(page.rows[choosing]) : -1, brief);
  refresh();
  // The pager every page shares (page_bar.h), the tile pages' own in the same place across the foot of the glass, so
  // it is the one already learned; on a wide glass it turns the part's sheets.
  if (sheet_count > 1) page_bar::show(page_bar::make(root, pager_step), sheet, sheet_count);
}

inline void hide_hold_bar() {
  if (!hold_bar) return;
  lv_anim_delete(hold_bar, nullptr);
  lv_obj_add_flag(hold_bar, LV_OBJ_FLAG_HIDDEN);
}

inline void open(uint8_t page = 0) {
  hide_hold_bar();
  current_page = offered(page) ? page : 0;
  sheet = 0;
  choosing = -1;
  forget_confirm();
  if (before_open) before_open();
  if (!root) {
    root = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);  // nothing leaks through to the tiles below
    lv_obj_set_style_bg_color(root, theme::color(theme::PAGE), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  }
  lv_obj_move_foreground(root);
  draw();
}

inline void close() {
  forget_confirm();
  choosing = -1;
  drawn_count = 0;
  if (root) { lv_obj_delete(root); root = nullptr; }
}

// A change of look while the page is open (Dark mode is one of its rows): the page is drawn again in place.
inline void restyle() {
  if (!root) return;
  lv_obj_set_style_bg_color(root, theme::color(theme::PAGE), 0);
  draw();
}

// ---- holding the top bar opens the page ----
// Not a tile, not a button in view: a press of `hold_ms` on the strip with the screen name. A line
// grows along the top edge while you hold, so the gesture explains itself the first time it happens.
inline void hold_step(void *object, int32_t value) {
  auto *bar = static_cast<lv_obj_t *>(object);
  int width = lv_display_get_horizontal_resolution(lv_display_get_default());
  if (drift && drift() > hold_limit) { hide_hold_bar(); return; }
  // The first quarter second stays invisible: a tap must not flash a line across the screen.
  if (value < 250) return;
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_width(bar, std::max<int32_t>(1, (int32_t) width * (value - 250) / (int32_t) (hold_ms - 250)));
}

inline void hold_event(lv_event_t *event) {
  auto code = lv_event_get_code(event);
  if (!hold_bar) return;
  if (code == LV_EVENT_PRESSED) {
    if (visible() || (may_open && !may_open())) return;
    // The line takes the look's blue when it starts; it is hidden the rest of the time.
    const lv_color_t blue = theme::color(theme::ACCENT);
    if (!lv_color_eq(lv_obj_get_style_bg_color(hold_bar, LV_PART_MAIN), blue)) lv_obj_set_style_bg_color(hold_bar, blue, 0);
    lv_obj_set_width(hold_bar, 1);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, hold_bar);
    lv_anim_set_values(&anim, 0, (int32_t) hold_ms);
    lv_anim_set_duration(&anim, (uint32_t) hold_ms);
    lv_anim_set_exec_cb(&anim, hold_step);
    lv_anim_set_completed_cb(&anim, [](lv_anim_t *) {
      hide_hold_bar();
      if (drift && drift() > hold_limit) return;
      if (may_open && !may_open()) return;
      open();
    });
    lv_anim_start(&anim);
    return;
  }
  hide_hold_bar();
}

// A transparent strip over the top bar plus the line that fills while it is held. Both belong to the
// page below, so they survive every redraw of the tiles. `below` is the first card that opens over the
// page: the strip goes under it, so a card's back button and its action at the top right get their taps
// (firmware 0.2.44-0.2.47 created the strip last, on top of every card).
inline void attach_hold(lv_obj_t *page, int x, int y, int width, int height, lv_obj_t *below = nullptr) {
  const bool large = ui::large();
  hold_area = plain(page, x, y, width, height);
  lv_obj_add_flag(hold_area, LV_OBJ_FLAG_CLICKABLE);
  // No pressed style at all: a repaint of a strip this wide costs a frame that the touch polling on a
  // resistive panel needs (the lesson of firmware 0.2.35).
  lv_obj_add_event_cb(hold_area, hold_event, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(hold_area, hold_event, LV_EVENT_RELEASED, nullptr);
  lv_obj_add_event_cb(hold_area, hold_event, LV_EVENT_PRESS_LOST, nullptr);
  hold_bar = plain(page, 0, 0, 1, ui::px(large ? 5 : 3));
  lv_obj_set_style_bg_opa(hold_bar, LV_OPA_COVER, 0);
  lv_obj_add_flag(hold_bar, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(hold_bar);
  if (below && lv_obj_get_parent(below) == page) {
    lv_obj_move_to_index(hold_area, lv_obj_get_index(below));
    lv_obj_move_to_index(hold_bar, lv_obj_get_index(below));
  }
}

}  // namespace settings_screen
#endif
