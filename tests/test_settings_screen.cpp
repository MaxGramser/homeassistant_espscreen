#define SETTINGS_SCREEN_TEST
#include "screen_text_en.h"
#include "../components/smart_display/settings_screen.h"
#include <cassert>
#include <string>

using namespace settings_screen;

// The row of a page by its label, so a test says what it means.
static const Row &row_named(const Page &page, const std::string &label) {
  for (uint8_t i = 0; i < page.count; ++i)
    if (label == label_text(page.rows[i])) return page.rows[i];
  assert(false);
  return page.rows[0];
}

int main() {
  // ---- where a setting is seen: with a code, what decides when the screen locks is Tessera's alone ----
  {
    const auto shown = [](const std::string &label) {
      int count = 0;
      for (const auto &page : pages)
        for (uint8_t i = 0; i < page.count; ++i)
          if (label == label_text(page.rows[i]) && page.rows[i].place == setting_places::Place::HOME_WITH_CODE)
            count += visible_row(page.rows[i]);
      return count;
    };
    const int before = shown("Auto standby");
    assert(before == 1);
    has_code = []() { return true; };
    assert(shown("Auto standby") == 0);
    has_code = []() { return false; };
  }
  // ---- the duration ladder: seconds low down, quarters of an hour up top, and symmetric ----
  assert(ladder_step(60) == 30 && ladder_step(600) == 60 && ladder_step(1800) == 300);
  assert(ladder_step(3600) == 900 && ladder_step(36000) == 1800);
  // The same edges web/tests/settings.spec.ts steps the editor's ladderStep over: the two ladders are one.
  {
    const int32_t edges[] = {299, 300, 899, 900, 3599, 3600, 7199, 7200}, steps[] = {30, 60, 60, 300, 300, 900, 900, 1800};
    for (int i = 0; i < 8; i++) assert(ladder_step(edges[i]) == steps[i]);
  }
  Row timeout = duration(screen_text::txt::settings_after, nullptr, nullptr, 30, 3600);
  assert(stepped(timeout, 120, 1) == 150 && stepped(timeout, 120, -1) == 90);
  assert(stepped(timeout, 300, 1) == 360 && stepped(timeout, 360, -1) == 300);
  assert(stepped(timeout, 300, -1) == 270 && stepped(timeout, 270, 1) == 300);
  assert(stepped(timeout, 30, -1) == 30 && stepped(timeout, 3600, 1) == 3600);
  assert(at_end(timeout, 30, -1) && at_end(timeout, 3600, 1) && !at_end(timeout, 120, -1));

  // ---- a number stops at its ends, a moment walks around midnight ----
  Row percent = number(screen_text::txt::settings_brightness, nullptr, nullptr, 5, 100, 5, "%");
  assert(stepped(percent, 100, 1) == 100 && stepped(percent, 5, -1) == 5 && stepped(percent, 95, 1) == 100);
  Row start = moment(screen_text::txt::settings_starts, nullptr, nullptr);
  assert(stepped(start, 1320, 1) == 1335 && stepped(start, 1425, 1) == 0 && stepped(start, 0, -1) == 1425);
  assert(!at_end(start, 0, -1));
  // Holding the key walks whole hours, and first lands on the hour it is in.
  assert(stepped(start, 1320, 1, true) == 1380 && stepped(start, 1320, -1, true) == 1260);
  assert(stepped(start, 1327, 1, true) == 1380 && stepped(start, 1327, -1, true) == 1320);
  assert(stepped(start, 1380, 1, true) == 1440 % 1440);   // 23:00 + 1 h wraps to 00:00
  assert(stepped(start, 0, -1, true) == 1380);            // 00:00 - 1 h is 23:00

  // ---- texts ----
  assert(duration_text(45) == "45 sec" && duration_text(60) == "1 min" && duration_text(120) == "2 min");
  assert(duration_text(3600) == "1 h" && duration_text(5400) == "1 h 30" && duration_text(86400) == "24 h");
  assert(moment_text(1320, true) == "22:00" && moment_text(0, true) == "00:00");
  assert(moment_text(1320, false) == "10:00 PM" && moment_text(0, false) == "12:00 AM");
  assert(moment_text(750, false) == "12:30 PM" && moment_text(60, false) == "1:00 AM");

  // ---- a switch's knob: inset at the left when off, flush with the same inset at the right when on ----
  // The Guition switch is 62 by 34 (a 28 px knob), the CYD one 40 by 22 (an 18 px knob).
  assert(knob_x(62, 34, false) == 3 && knob_x(62, 34, true) == 31 && 31 + 28 + 3 == 62);
  assert(knob_x(40, 22, false) == 2 && knob_x(40, 22, true) == 20 && 20 + 18 + 2 == 40);

  // ---- rows read and write the real settings ----
  screen_settings::current = screen_settings::Settings{};
  const Page &light = pages[1];
  const Row &brightness = row_named(light, "Brightness");
  assert(value_text(brightness) == "100%");
  brightness.write(40);
  assert(screen_settings::current.brightness == 40 && value_text(brightness) == "40%");
  // Lowering the normal brightness pulls the two dim levels down with it, exactly like the add-on.
  screen_settings::current.standby_brightness = 60;
  brightness.write(30);
  assert(screen_settings::current.standby_brightness == 30);
  const Row &standby = row_named(pages[2], "Standby brightness");
  standby.write(90);
  assert(screen_settings::current.standby_brightness == 30);  // never above the normal brightness
  assert(screen_settings::current.valid());
  // Dark mode (firmware 0.2.54+) sits right under Brightness, a switch of its own outside the frozen block; Display holds
  // the two and the turn of the screen, as the app's Display does.
  assert(light.count == 4 && light.rows[1].kind == Kind::toggle && std::string(label_text(light.rows[1])) == "Dark mode");
  // A backlight without levels (firmware 0.2.90+): the normal brightness goes, and standby is the switch it really
  // is. Both write the same key, so the app and Home Assistant keep reading one number.
  {
    const Row &standby_switch = row_named(pages[2], "Screen on in standby");
    assert(dimmable && visible_row(brightness) && visible_row(standby) && !visible_row(standby_switch));
    dimmable = false;
    assert(!visible_row(brightness) && !visible_row(standby) && visible_row(standby_switch));
    screen_settings::current.brightness = 100;
    standby_switch.write(0);
    assert(screen_settings::current.standby_brightness == 0 && value_text(standby_switch) == "Off");
    standby_switch.write(1);
    assert(screen_settings::current.standby_brightness == 100 && value_text(standby_switch) == "On");
    // Greyed out with auto standby off, exactly as the percentage row is.
    screen_settings::current.standby_enabled = 0;
    assert(!live_row(standby_switch));
    screen_settings::current.standby_enabled = 1;
    assert(live_row(standby_switch));
    const Row &night_switch = row_named(pages[2], "Screen on at night");
    assert(visible_row(night_switch) && !visible_row(row_named(pages[2], "Night brightness")));
    dimmable = true;
    screen_settings::current.standby_brightness = 30;
  }
  // A screen that cannot go dark (firmware 0.2.91+): no standby, and no night, which is standby with a clock. The
  // rows go, the Night page goes from the menu, and the switch that ties page 1 to standby goes with them.
  {
    const Row &auto_standby = row_named(pages[2], "Auto standby");
    const Row &standby_after = row_named(pages[2], "After");  // as under Back to Home: "Standby after" was cut on a narrow glass
    const Row &standby_switch = row_named(pages[2], "Screen on in standby");
    const Row &night_page = row_named(pages[0], "Standby & night");
    const Row &night_mode = row_named(pages[2], "Night mode");
    const Row &night_brightness = row_named(pages[2], "Night brightness");
    const Row &also_on_standby = row_named(pages[3], "Also on standby");
    assert(can_standby && visible_row(auto_standby) && visible_row(standby_after) && visible_row(standby) &&
           visible_row(night_page) && visible_row(night_mode) && visible_row(night_brightness) && visible_row(also_on_standby));
    can_standby = false;
    assert(!visible_row(auto_standby) && !visible_row(standby_after) && !visible_row(standby) && !visible_row(standby_switch));
    assert(!visible_row(night_page) && !visible_row(night_mode) && !visible_row(night_brightness) && !visible_row(also_on_standby));
    assert(visible(pages[2]).rows.empty() && !offered(2));
    // What it can still do stays: the brightness, the dark look, and every row of Navigation but that one.
    assert(visible_row(brightness) && visible_row(row_named(light, "Dark mode")) && visible_row(row_named(pages[3], "Back to Home automatically")));
    // A board that can neither dim nor go dark shows neither the percentage nor the switch.
    dimmable = false;
    assert(!visible_row(standby) && !visible_row(standby_switch));
    dimmable = true;
    can_standby = true;
    assert(visible_row(auto_standby) && visible_row(night_page));
  }
  const Row &dark = row_named(light, "Dark mode");
  assert(value_text(dark) == "Off");
  dark.write(1);
  assert(dark_mode == 1 && value_text(dark) == "On");
  dark.write(0);
  assert(dark_mode == 0 && value_text(dark) == "Off");

  const Page &screen = pages[3];
  // Page buttons (firmware 0.2.69+) follows Swipe between pages: on by default, off takes the bar away.
  {
    const Row &buttons = row_named(screen, "Page buttons");
    assert(buttons.kind == Kind::toggle && &buttons == &row_named(screen, "Dock always visible") + 1);
    assert(page_buttons == 1 && value_text(buttons) == "On");
    buttons.write(0);
    assert(page_buttons == 0 && value_text(buttons) == "Off");
    assert(set("page_buttons", 0) == SetResult::same);
    buttons.write(1);
    assert(page_buttons == 1);
  }
  // Dock always visible: off by default, only where the glass can have it, and in the place of the page buttons.
  {
    const Row &dock = row_named(screen, "Dock always visible"), &buttons = row_named(screen, "Page buttons");
    assert(dock.kind == Kind::toggle && &dock == &row_named(screen, "Swipe between pages") + 1);
    assert(!visible_row(dock) && visible_row(buttons) && dock_standing == 0);
    dock_can_stand = true;
    assert(visible_row(dock) && visible_row(buttons));
    dock.write(1);
    assert(dock_standing == 1 && value_text(dock) == "On" && !visible_row(buttons) && page_buttons == 1);
    assert(set("dock_standing", 1) == SetResult::same);
    dock.write(0);
    assert(dock_standing == 0 && visible_row(buttons));
    dock_can_stand = false;
  }
  // Loop pages: on by default, the row right after Page buttons.
  {
    const Row &looping = row_named(screen, "Loop pages");
    assert(looping.kind == Kind::toggle && &looping == &row_named(screen, "Page buttons") + 1);
    assert(loop_pages == 1 && value_text(looping) == "On");
    looping.write(0);
    assert(loop_pages == 0 && value_text(looping) == "Off");
    assert(set("loop_pages", 0) == SetResult::same);
    looping.write(1);
    assert(loop_pages == 1);
  }
  // The home key in the top bar (firmware 0.2.100+): on by default, the row after Loop pages.
  {
    const Row &key = row_named(screen, "Show home button");
    assert(key.kind == Kind::toggle && &key == &row_named(screen, "Loop pages") + 1);
    assert(home_button == 1 && value_text(key) == "On");
    key.write(0);
    assert(home_button == 0 && value_text(key) == "Off");
    assert(set("home_button", 0) == SetResult::same);
    key.write(1);
    assert(home_button == 1);
  }
  // 12 or 24 hours is chosen for every screen at once in ESP Screens (app 0.2.90): the page has no row for it, and
  // the value still arrives through set() and the layout message.
  for (uint8_t i = 0; i < screen.count; ++i) assert(std::string(label_text(screen.rows[i])) != "Clock");
  set("clock_24h", 0);
  assert(screen_settings::current.clock_24h == 0);
  const Row &home = row_named(screen, "Back to Home automatically");
  home.write(0);
  assert(auto_home == 0 && value_text(home) == "Off");
  // Two rows say Rotation: the half turn of every board, and the quarter turns a square screen adds; one shows.
  const Row &half = row_named(light, "Rotation");
  const Row *quarter = nullptr;
  for (uint8_t i = 0; i < light.count; ++i)
    if (&light.rows[i] != &half && label_text(light.rows[i]) == std::string("Rotation")) quarter = &light.rows[i];
  assert(quarter);
  quarter_turns = false;
  assert(visible_row(half) && !visible_row(*quarter));
  half.write(1);
  assert(rotation == 180 && value_text(half) == "180°");
  half.write(0);
  assert(rotation == 0);
  quarter_turns = true;
  assert(!visible_row(half) && visible_row(*quarter));
  quarter->write(2);
  assert(rotation == 180 && value_text(*quarter) == "180°");
  quarter->write(3);
  assert(rotation == 270);
  quarter->write(0);
  assert(rotation == 0);

  // ---- every page hangs together: menu rows open a real page, controls can be worked ----
  assert(PAGE_COUNT == 5);
  for (uint8_t p = 0; p < PAGE_COUNT; ++p) {
    const Page &page = pages[p];
    // The pager takes any count the glass cannot show at once (paginate); a group row starts a card, with words or not.
    assert(page.title != NO_TEXT && *screen_text::tr(page.title) && page.count);
    for (uint8_t i = 0; i < page.count; ++i) {
      const Row &row = page.rows[i];
      if (row.kind == Kind::group) continue;
      assert(row.label != NO_TEXT && *label_text(row));
      // A part in the menu has its disc in the app's colour for it.
      if (row.kind == Kind::page) assert(row.tone != Tone::none);
      // The Plugins row opens the plugins' pages after the table's own, and only shows while a plugin added one.
      if (row.kind == Kind::page && row.opens == PLUGINS_PAGE) assert(row.shown == has_plugin_pages && *row.icon);
      // The Extras row opens the board's own rows, and only shows while a feature or the board file added one.
      else if (row.kind == Kind::page && row.opens == BOARD_PAGE) assert(row.shown == has_board_rows && *row.icon);
      else if (row.kind == Kind::page) assert(row.opens > 0 && row.opens < PAGE_COUNT && *row.icon);
      if (row.kind == Kind::toggle || row.kind == Kind::choice || row.kind == Kind::number ||
          row.kind == Kind::duration || row.kind == Kind::moment)
        assert(row.read && row.write);
      if (row.kind == Kind::number) assert(row.step > 0 && row.high > row.low);
      if (row.kind == Kind::duration) assert(row.high > row.low);
      if (row.kind == Kind::choice) assert((row.options || row.option_keys != NO_TEXT) && row.option_count);
      if (row.kind == Kind::info) assert(row.text);
      // An action takes the glass away for a while, so every one of them has the words it asks first.
      if (row.kind == Kind::action) assert(row.run && *row.icon && row.confirm != NO_TEXT && *screen_text::tr(row.confirm));
    }
  }

  // ---- Calibrate touch: the row is there exactly where a wizard is ----
  // Nothing says "this glass is resistive" twice: the board that builds a wizard binds the hook, every other
  // board leaves it null, so the row cannot show where there is nothing to run.
  const Row *calibrate = nullptr;
  for (uint8_t i = 0; i < pages[4].count; ++i)
    if (pages[4].rows[i].label == screen_text::txt::settings_calibrate_touch) calibrate = &pages[4].rows[i];
  assert(calibrate && calibrate->kind == Kind::action);
  calibrate_touch = nullptr;
  assert(!visible_row(*calibrate));
  static int calibrations = 0;
  calibrate_touch = [] { ++calibrations; };
  assert(visible_row(*calibrate));
  calibrate->run();
  assert(calibrations == 1);
  calibrate_touch = nullptr;
  // Every page is reachable from the menu.
  bool reached[PAGE_COUNT] = {true};
  for (uint8_t i = 0; i < pages[0].count; ++i) reached[pages[0].rows[i].opens] = true;
  for (bool page : reached) assert(page);

  // ---- cards and sheets: what fits on the glass, and how a page is paged ----
  {
    // The CYD: rows of 40, the words above a card 22, a gap of 6, 177 px under the capsule and 145 above the pager.
    Room cyd;
    cyd.row = 40; cyd.title = 22; cyd.gap = 6; cyd.whole = 177; cyd.paged = 145;
    // Navigation, seven rows in one card: three sheets of 3, 2 and 2, never 3, 3, 1.
    auto sheets = paginate({Piece{0, 7, -1}}, cyd);
    assert(sheets.size() == 3 && sheets[0][0].count == 3 && sheets[1][0].count == 2 && sheets[2][0].count == 2);
    assert(sheets[1][0].first == 3 && sheets[2][0].first == 5);
    // Four rows fit without the pager, five do not (4 x 40 + 2 = 162 <= 177; 202 > 177).
    assert(paginate({Piece{0, 4, -1}}, cyd).size() == 1 && paginate({Piece{0, 5, -1}}, cyd).size() == 2);
    // The menu with Extras and Plugins: two cards of three, each a sheet of its own (a card that fits is never cut).
    sheets = paginate({Piece{0, 3, -1}, Piece{3, 3, -1}}, cyd);
    assert(sheets.size() == 2 && sheets[0].size() == 1 && sheets[1].size() == 1 && sheets[1][0].count == 3);
    // Without them, both cards on one sheet: 122 + 6 + 42 = 170.
    assert(paginate({Piece{0, 3, -1}, Piece{3, 1, -1}}, cyd).size() == 1);
    // Standby & night on the CYD: Standby (3 rows) and Night (4 rows), each with its words: Standby on the first sheet,
    // Night too tall for one sheet with its words (22 + 162 > 145), so spread over two, its words above each.
    sheets = paginate({Piece{0, 3, 1}, Piece{3, 4, 5}}, cyd);
    assert(sheets.size() == 3 && sheets[0][0].count == 3 && sheets[1][0].count == 2 && sheets[2][0].count == 2);
    assert(sheets[1][0].head == 5 && sheets[2][0].head == 5);
    // A glass of 480 by 480: rows of 54, everything at once.
    Room g4;
    g4.row = 54; g4.title = 29; g4.gap = 12; g4.whole = 380; g4.paged = 315;
    assert(paginate({Piece{0, 7, -1}}, g4).size() == 1);   // 7 x 54 + 2 = 380, exactly the room
    {
      const auto eight = paginate({Piece{0, 8, -1}}, g4);    // five a sheet with the pager: 4 and 4
      assert(eight.size() == 2 && eight[0][0].count == 4 && eight[1][0].count == 4);
    }
    // A row taller than the room still makes a sheet of one row each, never of none.
    Room tiny = cyd;
    tiny.paged = 10; tiny.whole = 10;
    for (const auto &sheet : paginate({Piece{0, 3, -1}}, tiny)) assert(sheet.size() == 1 && sheet[0].count == 1);
  }
  // A page's cards: a group of rows that do not show goes with its words, and words stand above cards only where a page
  // has more than one (This screen: its facts, then Debug mode and the actions apart, neither with words).
  {
    const Visible about = visible(pages[4]);
    assert(about.cards.size() == 2 && about.cards[0].head == -1 && about.cards[1].head == -1);
    assert(about.cards[0].count == 6);
    const Visible menu = visible(pages[0]);
    // Display, Standby & night, Navigation; This screen alone below them without Extras and Plugins.
    assert(menu.cards.size() == 2 && menu.cards[0].count == 3 && menu.cards[1].count == 1);
  }
  // ---- what a part says of itself in the menu ----
  {
    auto chars = [](const std::string &s) { return (int) s.size(); };
    const Facts facts{{"Standby after 10 min", "10 min"}, {"Night 22:00 to 07:00", ""}};
    assert(summary_line(facts, 100, chars) == "Standby after 10 min · Night 22:00 to 07:00");
    // A fact that does not fit is left out whole, never cut in a word.
    assert(summary_line(facts, 30, chars) == "Standby after 10 min");
    assert(summary_line(facts, 5, chars).empty());
    screen_settings::current.standby_enabled = 1;
    screen_settings::current.standby_seconds = 600;
    screen_settings::current.night_enabled = 1;
    screen_settings::current.night_start = 1320;
    screen_settings::current.night_end = 420;
    screen_settings::current.clock_24h = 1;
    const Facts standby_said = summary(2);
    assert(standby_said.size() == 2 && standby_said[0].text == "Standby after 10 min" && standby_said[0].brief == "10 min");
    assert(standby_said[1].text == "Night 22:00 to 07:00");
    screen_settings::current.standby_enabled = 0;
    assert(summary(2)[0].text == "No standby");
    screen_settings::current.standby_enabled = 1;
    screen_settings::current.night_enabled = 0;
    assert(summary(2).size() == 1);
    auto_home = 1; auto_home_seconds = 120; swipe_pages = 0;
    assert(summary(3).size() == 1 && summary(3)[0].text == "Back to Home after 2 min" && summary(3)[0].brief == "2 min");
    auto_home = 0;
    assert(summary(3).empty());
    auto_home = 1;
    screen_settings::current.brightness = 80; dark_mode = 0; rotation = 0;
    assert(summary(1).size() == 1 && summary(1)[0].text == "Brightness 80%" && summary(1)[0].brief == "80%");
    dark_mode = 1;
    assert(summary(1).size() == 2 && summary(1)[1].text == "Dark mode");
    dark_mode = 0;
  }

  // ---- a change is stored, applied and reported once ----
  static int stored = 0, applied = 0;
  static std::string last_key;
  static int32_t last_value = 0;
  store = [] { ++stored; };
  apply = [] { ++applied; };
  report = [](const char *key, int32_t value) { last_key = key; last_value = value; };
  row_named(pages[2], "Auto standby").write(0);
  assert(stored == 1 && applied == 1 && last_key == "standby_enabled" && last_value == 0);
  row_named(screen, "After").write(600);
  assert(stored == 2 && last_key == "auto_home_seconds" && last_value == 600 && auto_home_seconds == 600);
  // Debug mode: off on a screen that never chose, a toggle under This screen in the card after its facts (a group row
  // after Tessera), the one value of the row and the entity (set_debug_mode); stored and applied, and never reported,
  // as no key of ESP Screens.
  {
    const Row &debug = row_named(pages[4], "Debug mode");
    assert(debug.kind == Kind::toggle && &debug == &row_named(pages[4], "Tessera") + 2 && (&debug - 1)->kind == Kind::group);
    assert(debug_mode == 0 && value_text(debug) == "Off");
    const int stored_before = stored, applied_before = applied;
    const std::string key_before = last_key;
    debug.write(1);
    assert(debug_mode == 1 && value_text(debug) == "On");
    assert(stored == stored_before + 1 && applied == applied_before + 1 && last_key == key_before);
    set_debug_mode(1);
    assert(stored == stored_before + 1);
    set_debug_mode(0);
    assert(debug_mode == 0 && set("debug_mode", 1) == SetResult::unknown);
    stored = 2;
    applied = 2;
  }

  // ---- set(): the one path for the rows and for Home Assistant's entities (firmware 0.2.49+) ----
  // A value the screen already has is not stored, applied or reported: an automation may set it on every change.
  SetResult result = set("standby_enabled", 0);
  assert(result == SetResult::same && stored == 2 && applied == 2);
  result = set("auto_home_seconds", 600);
  assert(result == SetResult::same && stored == 2);
  // Every key ESP Screens knows lands on the screen, clamped the way the page steps it.
  screen_settings::current = screen_settings::Settings{};
  quarter_turns = true;
  const struct { const char *key; int32_t value, expected; } cases[] = {
      {"standby_enabled", 5, 1}, {"standby_seconds", 10, 60}, {"standby_seconds", 999999, 86400},
      {"brightness", 1, 5}, {"brightness", 250, 100}, {"standby_brightness", 101, 100}, {"night_enabled", 0, 0},
      {"night_start", -5, 0}, {"night_end", 2000, 1439}, {"night_brightness", 7, 7}, {"clock_24h", 0, 0},
      {"home_on_standby", 1, 1}, {"swipe_pages", 2, 1}, {"rotation", 100, 90}, {"rotation", 400, 270},
      {"auto_home", 0, 0}, {"auto_home_seconds", 5, 30}, {"auto_home_seconds", 99999, 3600},
      {"dark_mode", 7, 1}, {"page_buttons", 0, 0}, {"home_button", 0, 0},
      {"dock_standing", 1, 1},
  };
  for (const auto &c : cases) {
    result = set(c.key, c.value);
    assert(result != SetResult::unknown);
    if (result == SetResult::changed) assert(last_key == c.key && last_value == c.expected);
  }
  assert(screen_settings::current.standby_seconds == 86400 && screen_settings::current.brightness == 100);
  assert(screen_settings::current.night_start == 0 && screen_settings::current.night_end == 1439);
  assert(swipe_pages == 1 && rotation == 270 && auto_home == 0 && auto_home_seconds == 3600 && dark_mode == 1 &&
         page_buttons == 0 && home_button == 0);
  assert(screen_settings::current.valid());
  // Dark mode again is the same look: nothing stored, applied or reported; off is a change.
  {
    const int stored_before = stored, applied_before = applied;
    assert(set("dark_mode", 1) == SetResult::same && stored == stored_before && applied == applied_before);
    assert(set("dark_mode", 0) == SetResult::changed && last_key == "dark_mode" && last_value == 0 && dark_mode == 0);
    set("dark_mode", 1);
  }
  // A lower brightness pulls both dim levels down, and reports the brightness itself.
  set("standby_brightness", 60);
  set("night_brightness", 50);
  result = set("brightness", 30);
  assert(result == SetResult::changed && last_key == "brightness" && last_value == 30);
  assert(screen_settings::current.standby_brightness == 30 && screen_settings::current.night_brightness == 30);
  result = set("standby_brightness", 90);
  assert(result == SetResult::same && screen_settings::current.standby_brightness == 30);
  // A half turn is every screen's; a quarter turn only a square one's.
  quarter_turns = false;
  result = set("rotation", 180);
  assert(result == SetResult::changed && rotation == 180);
  // What the screen cannot do, or does not know, is refused without a store.
  const int before = stored;
  result = set("rotation", 90);
  assert(result == SetResult::unknown && rotation == 180);
  result = set("show_clock", 0);
  assert(result == SetResult::unknown);
  result = set("beep", 1);
  assert(result == SetResult::unknown && stored == before);

  // ---- what the screen tells ESP Screens it can do (firmware 0.2.99) ----
  // One word per ability, space separated and in the order of the list, so the add-on reads the same words
  // whatever the board. A screen that can do none of them says so: "none" is an answer, silence is not.
  const bool dimmable_before = dimmable, standby_before = can_standby;
  dimmable = true;  can_standby = true;   assert(features() == "dimmable standby");
  dimmable = true;  can_standby = false;  assert(features() == "dimmable");
  dimmable = false; can_standby = true;   assert(features() == "standby");
  dimmable = false; can_standby = false;  assert(features() == "none");
  // A screen with a battery (firmware 0.41.0) says so too, so ESP Screens offers the top bar's battery item.
  battery_status::level = []() { return 50.0f; };
  dimmable = true;  can_standby = true;   assert(features() == "dimmable standby battery");
  dimmable = false; can_standby = false;  assert(features() == "battery");
  battery_status::level = nullptr;
  // A glass of ink has no light (docs/PAPER.md): it says so, and has no row for a brightness or a night. Standby
  // stays: it is the picture the glass keeps while it rests. So does the dark look: ink and paper traded.
  const bool lit_before = lit;
  lit = false; dimmable = false; can_standby = true;
  assert(features() == "standby paper");
  // A panel that prints four greys now says so (the board's setting Greys, features/paper-greys.yaml): the app
  // paints its pictures in four inks then, and in two for a paper screen without the word.
  static bool greys_now = false;
  greys = []() { return greys_now; };
  assert(features() == "standby paper");
  greys_now = true;
  assert(features() == "standby paper greys");
  greys = nullptr;
  assert(features() == "standby paper");
  // A screen whose text fonts have their icon font behind them (text_icons.h) says it draws an icon in a text.
  text_icons::bound = true;
  assert(features() == "standby paper text_icons");
  text_icons::bound = false;
  // Display keeps the dark look and the turn; Standby & night keeps its standby, under the name Standby, as one card
  // without words above it: the night is gone with its group.
  {
    const Visible v = visible(pages[1]);
    assert(v.rows.size() == 2 && pages[1].rows[v.rows[0]].label == screen_text::txt::settings_dark_mode);
    assert(pages[1].rows[v.rows[1]].label == screen_text::txt::settings_rotation);
  }
  {
    const Visible v = visible(pages[2]);
    assert(v.cards.size() == 1 && v.cards[0].head == -1 && v.rows.size() == 2);
    assert(pages[2].rows[v.rows[0]].label == screen_text::txt::settings_auto_standby);
    assert(pages[2].rows[v.rows[1]].label == screen_text::txt::settings_after);
  }
  assert(std::string(page_title(pages[2])) == "Standby" && std::string(page_title(pages[1])) == "Display");
  // A number past the last page is none on any screen: asked for by its number it is the menu.
  assert(offered(0) && offered(1) && offered(2) && offered(3) && offered(4) && !offered(99));
  lit = true;
  assert(std::string(page_title(pages[2])) == "Standby & night" && visible(pages[2]).cards.size() == 2);
  for (const auto &row : standby_rows)
    if (row.label == screen_text::txt::settings_standby_lit) assert(visible_row(row));
  lit = lit_before;
  dimmable = dimmable_before; can_standby = standby_before;

  // ---- a plugin's rows (docs/PLUGINS.md): their own words, read and written through their context ----
  {
    static int32_t level = 3;
    Own own{};
    own.words = "Volume";
    own.ctx = &level;
    own.read = [](void *c) -> int32_t { return *static_cast<int32_t *>(c); };
    own.write = [](void *c, int32_t v) { *static_cast<int32_t *>(c) = v; };
    Row row{};
    row.kind = Kind::number; row.low = 0; row.high = 10; row.step = 1; row.unit = ""; row.own = &own;
    assert(std::string(label_text(row)) == "Volume" && readable(row) && writable(row));
    put(row, stepped(row, get(row), 1));
    assert(level == 4 && value_text(row) == "4");
    assert(!has_plugin_pages() && page_total() == PAGE_COUNT && &page_at(PLUGINS_PAGE) == &pages[0]);
    plugin_pages.push_back({screen_text::txt::settings_plugins, &row, 1, 0, nullptr});
    plugin_pages.push_back({0, &row, 1, PLUGINS_PAGE, "Audio"});
    assert(has_plugin_pages() && page_total() == PAGE_COUNT + 2);
    assert(std::string(page_title(page_at(PLUGINS_PAGE + 1))) == "Audio" && page_at(PLUGINS_PAGE + 1).parent == PLUGINS_PAGE);
    // A plugin's page says what the rule says, or what the plugin says itself (plugin API 0.32).
    assert(summary(PLUGINS_PAGE + 1).size() == 1 && summary(PLUGINS_PAGE + 1)[0].text == "Volume 4");
    Own says{};
    says.text = [](void *) -> std::string { return "Wake word on"; };
    plugin_pages.back().own = &says;
    assert(summary(PLUGINS_PAGE + 1).size() == 1 && summary(PLUGINS_PAGE + 1)[0].text == "Wake word on");
    // Its rows in cards: a group row of a plugin (0.32) with its words, the rows after it a card of their own.
    {
      Own wake{}, sounds{};
      wake.words = "Wake word"; sounds.words = "Sounds";
      wake.read = [](void *) -> int32_t { return 1; };
      Row rows[4]{};
      rows[0].kind = Kind::toggle; rows[0].own = &wake;
      rows[1].kind = Kind::group; rows[1].own = &sounds;
      rows[2].kind = Kind::toggle; rows[2].own = &wake;
      rows[3].kind = Kind::toggle; rows[3].own = &wake;
      Page grouped{0, rows, 4, PLUGINS_PAGE, "Voice"};
      const Visible v = visible(grouped);
      assert(v.cards.size() == 2 && v.cards[0].head == -1 && v.cards[1].head == 1 && v.cards[1].count == 2);
      // A switch that is on says its name in the summary; a group says nothing.
      assert(said_by_rows(grouped).size() == 3 && said_by_rows(grouped)[0].text == "Wake word");
    }
    plugin_pages.clear();
    // A board's extras (docs/SETTINGS.md, "A board's own settings"): no page until a feature or the board file adds a
    // row; then the page under Extras holds it, its title is the core's word and Back goes to the menu.
    assert(!has_board_rows());
    static int32_t moved = 0;
    board_rows.push_back(toggle(screen_text::txt::settings_wake_when_moved, []() -> int32_t { return moved; },
                                [](int32_t on) { moved = on; }));
    assert(has_board_rows() && page_at(BOARD_PAGE).count == 1 && page_at(BOARD_PAGE).parent == 0);
    assert(page_at(BOARD_PAGE).title == screen_text::txt::settings_extras && *page_title(page_at(BOARD_PAGE)));
    put(page_at(BOARD_PAGE).rows[0], 1);
    assert(moved == 1 && get(page_at(BOARD_PAGE).rows[0]) == 1);
    assert(page_total() == PAGE_COUNT && BOARD_PAGE > PAGE_COUNT + 32);   // beside the numbered pages, never among them
    board_rows.clear();
    // Rows a module adds to a part (the screensaver's card under Standby & night, module saver_menu): the part is its
    // table and the rows after it, one page with its own title, facts and parent, a card of its own under a group row.
    {
      const bool lit_was = lit, standby_was = can_standby;
      lit = true; can_standby = true;
      assert(&page_at(2) == &pages[2]);
      Own saver{}, show{};
      saver.words = "Screensaver"; show.words = "Show in standby";
      show.read = [](void *) -> int32_t { return 1; };
      Row group_row{}, show_row{};
      group_row.kind = Kind::group; group_row.own = &saver;
      show_row.kind = Kind::toggle; show_row.own = &show;
      add_rows(2, {group_row, show_row});
      const Page &joined = page_at(2);
      assert(&joined != &pages[2] && joined.count == pages[2].count + 2);
      assert(joined.title == pages[2].title && joined.facts == pages[2].facts && joined.parent == pages[2].parent);
      assert(std::string(page_title(joined)) == "Standby & night");
      assert(std::string(label_text(joined.rows[joined.count - 1])) == "Show in standby");
      const Visible v = visible(joined);
      assert(v.cards.size() == 3 && v.cards[2].count == 1 && v.cards[2].head == joined.count - 2);
      // On a glass without a light the part is the standby alone, and says so with the rows added as well.
      lit = false;
      assert(std::string(page_title(page_at(2))) == "Standby");
      lit = true;
      // Handed again, the rows take the place of the ones before; handed none, the part is its table again.
      add_rows(2, {show_row});
      assert(page_at(2).count == pages[2].count + 1);
      add_rows(2, {});
      assert(&page_at(2) == &pages[2]);
      // The menu stays the app's parts, and a part past the table's is no part.
      add_rows(0, {show_row});
      add_rows(PAGE_COUNT, {show_row});
      assert(&page_at(0) == &pages[0] && page_at(0).count == pages[0].count);
      lit = lit_was; can_standby = standby_was;
    }
    // An action says how it is going on its right when it has a text (plugin API 0.3), and nothing when it has none.
    static bool playing = false;
    Own test{};
    test.words = "Test the speaker";
    test.ctx = &playing;
    test.run = [](void *c) { *static_cast<bool *>(c) = true; };
    test.text = [](void *c) -> std::string { return *static_cast<bool *>(c) ? "Playing" : ""; };
    Row action{};
    action.kind = Kind::action; action.own = &test;
    assert(value_text(action).empty());
    act(action);
    assert(playing && value_text(action) == "Playing");
    // While it runs, its row is lit (plugin API 0.3).
    assert(!busy_row(action));
    test.active = [](void *c) { return *static_cast<bool *>(c); };
    assert(busy_row(action));
    playing = false;
    assert(!busy_row(action));
    Own plain{};
    plain.words = "Restart";
    action.own = &plain;
    assert(value_text(action).empty());
  }
}
