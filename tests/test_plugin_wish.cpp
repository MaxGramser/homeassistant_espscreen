// A plugin's wish (plugin API 0.31, components/smart_display/plugin_wish.h): one spelling of a value, the action that
// makes it so, what is refused, and that a burst of steps goes out as one action.
#include "components/smart_display/plugin_wish.h"
#include <cassert>

using namespace plugin_wish;

int main() {
  assert(number(21) == "21" && number(21.5) == "21.5" && number(0.1 + 0.2) == "0.3" && number(-0.0001) == "0" && number(100) == "100");
  Call c;
  // One spelling, so Home Assistant's "21.0" is the 21 that was wished.
  assert(call(Field::TEMPERATURE, "climate", "21.0", c) && c.value == "21" && c.service == "climate.set_temperature" && c.key == "temperature" && c.data == "21");
  assert(call(Field::TEMPERATURE, "water_heater", "55", c) && c.service == "water_heater.set_temperature");
  assert(call(Field::NUMBER, "input_number", "2.50", c) && c.data == "2.5" && c.service == "input_number.set_value");
  assert(call(Field::VOLUME, "media_player", "35", c) && c.value == "35" && c.key == "volume_level" && c.data == "0.35");
  assert(call(Field::MUTED, "media_player", "1", c) && c.data == "true" && c.service == "media_player.volume_mute");
  assert(call(Field::PLAYING, "media_player", "0", c) && c.key.empty());
  assert(call(Field::SHUFFLE, "media_player", "0", c) && c.data == "false");
  assert(call(Field::OPTION, "select", "Eco mode", c) && c.service == "select.select_option" && c.data == "Eco mode");
  assert(call(Field::HVAC_MODE, "climate", "heat", c) && c.key == "hvac_mode");
  assert(call(Field::ON_OFF, "switch", "off", c) && c.service == "switch.turn_off");
  // Refused: another domain, no value of the field, no number.
  for (const char *bad : {"", "x", "21x", "nan", "inf", "1e30"}) assert(!call(Field::TEMPERATURE, "climate", bad, c));
  assert(!call(Field::VOLUME, "media_player", "101", c) && !call(Field::VOLUME, "media_player", "-1", c));
  assert(!call(Field::REPEAT, "media_player", "maybe", c) && !call(Field::PLAYING, "light", "1", c));
  assert(!call(Field::OPTION, "select", "", c) && !call(Field::HVAC_MODE, "lock", "heat", c) && !call(Field::ON_OFF, "switch", "1", c));
  // Every field a plugin may wish has a place; a step rests, a choice does not.
  for (Field f : {Field::ON_OFF, Field::PLAYING, Field::OPTION, Field::HVAC_MODE, Field::NUMBER, Field::MUTED, Field::SHUFFLE, Field::REPEAT,
                  Field::FAN_MODE, Field::SWING_MODE, Field::HUMIDIFIER_MODE, Field::TEMPERATURE, Field::VOLUME}) assert(place(f).kind != Kind::NONE);
  assert(place(Field::LAMP_ON).kind == Kind::NONE && step(Field::VOLUME) && !step(Field::MUTED));
  // Four presses of + are one action, for the last value.
  optimistic::Wish w;
  uint32_t now = 1000;
  for (const char *v : {"20.5", "21", "21.5", "22"}) {
    optimistic::want(w, "climate.a", "climate.a", Field::TEMPERATURE, "20", v, now, STEP_QUIET);
    assert(optimistic::tick(w, now) == optimistic::Outcome::KEEP);
    now += 200;
  }
  assert(optimistic::tick(w, now + STEP_QUIET) == optimistic::Outcome::SEND && w.sent == "22" && w.before == "20");
  assert(optimistic::report(w, "20", now) == optimistic::Outcome::KEEP && optimistic::report(w, "22", now) == optimistic::Outcome::DONE);
}
