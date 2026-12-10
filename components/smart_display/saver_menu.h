#pragma once
// The screensaver on the screen's own settings page (module saver_menu, tier full; docs/SCREENSAVER.md, "On the screen
// itself"): a card under Standby & night with Show in standby, which step it shows first and the face of each step that
// has more than one.
//
// What it knows: the menu as the app sends it (op "saver_menu"), which option of each row is chosen, and what a tap
// tells the app. The app keeps the screensaver's choice (screen_manager/app/screen_saver.py): it sends the rows in the
// screen's language with every option this screen can show, the plugins' faces among them, and the screen sends back the
// one a finger chose (`esphome.screen_saver_choice`). The row shows it at once and the app's next menu squares it.
// What it does not know: LVGL, the settings page, the app's rules of the order or of a face. module_saver_menu.cpp makes
// the rows of the page from it and sends the change.
//
// Pure: tests/test_saver_menu.cpp checks it on a PC; tests/test_saver_menu.py checks what the app sends it and takes back.
#include <cstddef>
#include <string>
#include <vector>

namespace saver_menu {

// The most the screen keeps of a menu: rows of choices, options in a row, and the bytes of a word, an option's id
// (`plugin:<plugin>.<saver>`) and a row's key. A menu past them is refused whole (page_receiver, op "saver_menu").
// MAX_OPTIONS: 20 since the clock library (firmware 0.60.0+, saver_menu.LIBRARY_MAX_OPTIONS in the app): its faces.
constexpr size_t MAX_CHOICES = 4, MAX_OPTIONS = 20, WORDS_BYTES = 48, ID_BYTES = 72, KEY_BYTES = 16;
// The key of Show in standby, the one row that is a switch: the others are choices of the app's own keys.
constexpr const char *SHOW = "show";

struct Option {
  std::string id, words;
  bool operator==(const Option &other) const { return id == other.id && words == other.words; }
};
struct Choice {
  std::string key, words;      // the app's key of the row ("first", "face") and its name in the screen's language
  std::vector<Option> options;
  int chosen = -1;             // the option shown as chosen, -1 for none of them
};
struct Menu {
  std::string title, show_words;  // the words above the card, the switch's name
  bool show = false;
  std::vector<Choice> choices;
  bool received() const { return !title.empty(); }
};

// A row's key as the app writes it: lower case letters and underscores. The screen sends it back as it came.
inline bool valid_key(const std::string &key) {
  if (key.empty() || key.size() > KEY_BYTES) return false;
  for (char c : key)
    if (!((c >= 'a' && c <= 'z') || c == '_')) return false;
  return true;
}

// An option's id as the app writes it: a step or a face ("media", "bauhaus") or a plugin's saver
// ("plugin:flip_clock.flip"), "" for a step's own face. The screen sends it back as it came.
inline bool valid_id(const std::string &id) {
  if (id.size() > ID_BYTES) return false;
  for (char c : id)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == ':')) return false;
  return true;
}

// Whether two menus have the same rows with the same words: then only a value changed, and the page paints its rows in
// place. Any other change (an option a plugin brought, the screen's language) draws the page again.
inline bool same_shape(const Menu &a, const Menu &b) {
  if (a.title != b.title || a.show_words != b.show_words || a.choices.size() != b.choices.size()) return false;
  for (size_t i = 0; i < a.choices.size(); ++i) {
    const Choice &x = a.choices[i], &y = b.choices[i];
    if (x.key != y.key || x.words != y.words || x.options != y.options) return false;
  }
  return true;
}

// What a tap tells the app: a row's key and its new value (an option's id, or "1" and "0" for the switch).
struct Change {
  std::string key, value;
};
// Show in standby turned on or off: the switch stands that way at once.
inline Change toggle(Menu &menu, bool on) {
  menu.show = on;
  return {SHOW, on ? "1" : "0"};
}
// An option of a row chosen: it is marked at once, and the change says which. False for a row or an option that is not
// there, or the one already chosen: nothing to tell.
inline bool choose(Menu &menu, size_t row, int option, Change &out) {
  if (row >= menu.choices.size()) return false;
  Choice &choice = menu.choices[row];
  if (option < 0 || static_cast<size_t>(option) >= choice.options.size() || option == choice.chosen) return false;
  choice.chosen = option;
  out = {choice.key, choice.options[option].id};
  return true;
}

// The screensaver takes the place of the dimmed tiles, so it needs Auto standby: without it Show in standby waits, as
// every row that leans on a switch above it does (docs/SETTINGS.md, "The rules the page follows"). Its choices wait for
// Show in standby as well.
inline bool show_live(bool standby_enabled) { return standby_enabled; }
inline bool choices_live(const Menu &menu, bool standby_enabled) { return standby_enabled && menu.show; }

}  // namespace saver_menu
