// How bright the glass is with a part of the settings asked for the room's light (components/smart_display/room_light.h).
#include "components/smart_display/room_light.h"
#include <cassert>
#include <cstdio>

int main() {
  constexpr int DAY = 12 * 60, NIGHT = 23 * 60;
  auto &s = screen_settings::current;  // 100 lit, 20 in standby, 10 at night (22:00 to 07:00)
  // Nothing asked: the settings as they are.
  assert(room_light::awake() == 100 && room_light::standby(DAY) == 20 && room_light::standby(NIGHT) == 10);
  assert(!room_light::ask(100, 100));

  // A lit screen alone, and standby alone. Night keeps its own level.
  assert(room_light::ask(40, 100));
  assert(room_light::awake() == 40 && room_light::standby(DAY) == 20 && room_light::standby(NIGHT) == 10);
  assert(room_light::ask(100, 50) && !room_light::ask(100, 50));
  assert(room_light::awake() == 100 && room_light::standby(DAY) == 10 && room_light::standby(NIGHT) == 10);
  assert(room_light::standby(-1) == 10);

  // Never dark by the room's light, and what is off stays off.
  room_light::ask(1, 1);
  assert(room_light::awake() == 5 && room_light::standby(DAY) == 5);
  s.standby_brightness = 0;
  assert(room_light::standby(DAY) == 0);
  s.standby_brightness = 3;
  assert(room_light::standby(DAY) == 3);

  // Standby is never brighter than the lit screen, at night neither.
  s.standby_brightness = 20;
  s.night_brightness = 30;
  room_light::ask(10, 100);
  assert(room_light::awake() == 10 && room_light::standby(DAY) == 10 && room_light::standby(NIGHT) == 10);

  // Out of range is held in range, and the settings were never written.
  room_light::ask(400, -7);
  assert(room_light::part.awake == 100 && room_light::part.standby == 1);
  assert(s.brightness == 100 && s.standby_brightness == 20);
  std::puts("room_light ok");
}
