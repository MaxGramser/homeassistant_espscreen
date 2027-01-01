#pragma once
// The screensaver on the screen's own settings page (module saver_menu, tier full; docs/SCREENSAVER.md, "On the screen
// itself", docs/MODULES.md): what the page receiver reaches of it. ESP Screens sends the op "saver_menu" to a screen
// whose hello says `saver_menu`, and the module puts its rows under Standby & night: Show in standby, which step shows
// first, and the face of each step that has more than one. A tap is sent back as `esphome.screen_saver_choice`, and the
// app, which keeps the screensaver's choice, answers with the next menu. The rows are module_saver_menu.cpp, a
// compilation unit of its own; the model is saver_menu.h. A lite screen has none of it, and its settings page stays as
// it was.
#ifdef SD_MOD_SAVER_MENU
#include "saver_menu.h"

namespace saver_menu_rows {
// The event a tap is sent as, with the screen's inbox, its session and its layout, and `k` (the row's key) and `v` (an
// option's id, or "1" and "0" for Show in standby): screen_saver.MENU_EVENT in the app.
constexpr const char *EVENT = "esphome.screen_saver_choice";
// A menu from the app: kept, its rows put under Standby & night, and the page painted in place when only a value
// changed, drawn again when its rows did.
void receive(saver_menu::Menu menu);
}  // namespace saver_menu_rows
#endif
