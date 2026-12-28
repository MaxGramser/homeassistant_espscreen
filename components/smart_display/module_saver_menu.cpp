// The screensaver's card on the settings page (module saver_menu, tier full; docs/SCREENSAVER.md, "On the screen
// itself"): the menu the app sent, as rows under Standby & night. A group row with the card's words, Show in standby as
// a switch, and a choice for each row the app sent, its options in the app's words. The rows are settings_screen's own
// kinds, so they are drawn, paged and greyed by the same code as every other row: a choice whose words fit beside its
// name shows them side by side, one with more opens them on a sheet.
//
// What it does: it keeps the menu, hands the page its rows (settings_screen::add_rows) whenever a menu comes, and sends
// a tap to the app at once while the row already shows it (choose and toggle in saver_menu.h). The app's next menu says
// what the screensaver really is. What it does not know: which step or face may be chosen, which is the app's.
//
// Compiled on its own, as module_energy_history.cpp is: every header of this component lands in main.cpp, and on Xtensa
// the literal pool of one object file must stay within reach of all of its code (page_receiver.cpp says how that
// broke).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#ifndef ESP_SCREEN_HOST
#include "esphome/core/defines.h"
#include "esphome/core/log.h"
#endif
#ifdef SD_MOD_SAVER_MENU
#include "runtime_tiles.h"
#include "module_saver_menu.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace saver_menu_rows {
namespace ss = settings_screen;
namespace {

// The menu on the page, and what its rows read through: one Own for the card's words, one for the switch and one for
// each choice, and each choice's option words as Row::options wants them. They point into the menu, so they are made
// again with every menu that comes.
saver_menu::Menu menu;
std::array<ss::Own, 2 + saver_menu::MAX_CHOICES> owns;
std::array<std::vector<const char *>, saver_menu::MAX_CHOICES> words;

bool standby_on() { return screen_settings::current.standby_enabled != 0; }
bool show_live() { return saver_menu::show_live(standby_on()); }
bool choices_live() { return saver_menu::choices_live(menu, standby_on()); }

void send(const saver_menu::Change &change) {
  runtime_tiles::library_event(EVENT, {{"k", change.key}, {"v", change.value}});
  ESP_LOGI("saver_menu", "%s: %s", change.key.c_str(), change.value.c_str());
}

std::vector<ss::Row> rows_of_menu() {
  std::vector<ss::Row> rows;
  ss::Own &card = owns[0];
  card = {};
  card.words = menu.title.c_str();
  ss::Row group{};
  group.kind = ss::Kind::group;
  group.own = &card;
  rows.push_back(group);

  ss::Own &show = owns[1];
  show = {};
  show.words = menu.show_words.c_str();
  show.read = [](void *) -> int32_t { return menu.show ? 1 : 0; };
  show.write = [](void *, int32_t on) { send(saver_menu::toggle(menu, on != 0)); };
  ss::Row toggle{};
  toggle.kind = ss::Kind::toggle;
  toggle.own = &show;
  toggle.enabled = show_live;
  rows.push_back(toggle);

  for (size_t i = 0; i < menu.choices.size() && i < saver_menu::MAX_CHOICES; ++i) {
    const saver_menu::Choice &choice = menu.choices[i];
    words[i].clear();
    for (const saver_menu::Option &option : choice.options) words[i].push_back(option.words.c_str());
    ss::Own &own = owns[2 + i];
    own = {};
    own.words = choice.words.c_str();
    own.ctx = reinterpret_cast<void *>(i);
    own.read = [](void *ctx) -> int32_t { return menu.choices[reinterpret_cast<size_t>(ctx)].chosen; };
    own.write = [](void *ctx, int32_t option) {
      saver_menu::Change change;
      if (saver_menu::choose(menu, reinterpret_cast<size_t>(ctx), option, change)) send(change);
    };
    ss::Row row{};
    row.kind = ss::Kind::choice;
    row.own = &own;
    row.options = words[i].data();
    row.option_count = static_cast<uint8_t>(words[i].size());
    row.enabled = choices_live;
    rows.push_back(row);
  }
  return rows;
}

}  // namespace

void receive(saver_menu::Menu next) {
  const bool same = menu.received() && saver_menu::same_shape(menu, next);
  menu = std::move(next);
  ss::add_rows(ss::STANDBY_PAGE, menu.received() ? rows_of_menu() : std::vector<ss::Row>{});
  if (same) ss::refresh();
  else ss::restyle();
}

}  // namespace saver_menu_rows
#endif
