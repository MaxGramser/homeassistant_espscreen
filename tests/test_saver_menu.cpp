// The screensaver's rows on the settings page (components/smart_display/saver_menu.h): which keys the screen takes, when
// a new menu draws the page again, what a tap marks and tells the app, and which rows wait for a switch.
#include "components/smart_display/saver_menu.h"
#include <cassert>
#include <cstdio>

using namespace saver_menu;

static Menu sample() {
  Menu menu;
  menu.title = "Screensaver";
  menu.show_words = "Show in standby";
  menu.show = true;
  menu.choices.push_back({"first", "Shows first", {{"media", "Music playing"}, {"clock", "Clock"}}, 0});
  menu.choices.push_back({"face", "Clock face", {{"digital", "Digital"}, {"bauhaus", "Bauhaus"}, {"plugin:flip_clock.flip", "Flip clock"}}, 2});
  return menu;
}

int main() {
  // The app's keys: lower case and underscores, never empty, never longer than the screen keeps.
  assert(valid_key("first") && valid_key("media_face"));
  assert(!valid_key("") && !valid_key("Face") && !valid_key("face1") && !valid_key("a.b"));
  assert(!valid_key(std::string(KEY_BYTES + 1, 'a')) && valid_key(std::string(KEY_BYTES, 'a')));

  // An option's id: a step, a face, a plugin's saver, or "" for a step's own face; nothing the app would not write.
  assert(valid_id("media") && valid_id("plugin:flip_clock.flip") && valid_id(""));
  assert(!valid_id("Media") && !valid_id("a b") && !valid_id("x\"") && !valid_id(std::string(ID_BYTES + 1, 'a')));

  // A menu that came is one with words above its card; before that the page shows no card.
  assert(!Menu{}.received() && sample().received());

  // Another choice, or Show in standby turned, is the same shape: the rows are painted in place.
  Menu a = sample(), b = sample();
  b.show = false;
  b.choices[0].chosen = 1;
  assert(same_shape(a, b));
  // Another option, another word, another row, other words above the card: the page is drawn again.
  b = sample(); b.choices[1].options.pop_back(); assert(!same_shape(a, b));
  b = sample(); b.choices[1].options[2].words = "Klapklok"; assert(!same_shape(a, b));
  b = sample(); b.choices.pop_back(); assert(!same_shape(a, b));
  b = sample(); b.title = "Schermbeveiliging"; assert(!same_shape(a, b));
  b = sample(); b.show_words = "Tonen in stand-by"; assert(!same_shape(a, b));

  // A tap on an option marks it at once and tells the app the row's key and the option's id.
  Menu menu = sample();
  Change change;
  assert(choose(menu, 1, 1, change));
  assert(menu.choices[1].chosen == 1 && change.key == "face" && change.value == "bauhaus");
  // The one already chosen, an option or a row that is not there: nothing to tell, nothing marked.
  change = {};
  assert(!choose(menu, 1, 1, change) && change.key.empty());
  assert(!choose(menu, 1, 3, change) && !choose(menu, 1, -1, change) && !choose(menu, 2, 0, change));
  assert(menu.choices[1].chosen == 1);
  // A row whose chosen option the app could not name (-1) takes any of them.
  menu.choices[0].chosen = -1;
  assert(choose(menu, 0, 0, change) && change.key == "first" && change.value == "media");

  // The switch stands at once and says 1 or 0.
  change = toggle(menu, false);
  assert(!menu.show && change.key == SHOW && change.value == "0");
  change = toggle(menu, true);
  assert(menu.show && change.value == "1");

  // Show in standby waits for Auto standby, its choices for both.
  assert(show_live(true) && !show_live(false));
  assert(choices_live(menu, true) && !choices_live(menu, false));
  toggle(menu, false);
  assert(!choices_live(menu, true));

  std::puts("saver menu ok");
  return 0;
}
