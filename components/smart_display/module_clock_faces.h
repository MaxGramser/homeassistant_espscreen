#pragma once
// The clock's faces (module clock_faces, tier full; docs/SCREENSAVER.md, docs/CLOCK_FACES.md, docs/MODULES.md): one
// library of faces that the clock tile and the screensaver share, and what runtime_tiles.h reaches of it. The faces
// themselves are module_clock_faces.cpp, a compilation unit of its own; a lite screen has neither, and keeps the
// digital clock on its screensaver and the four faces of clock_tile_lvgl.h on its tiles.
#include "esphome/core/defines.h"
#ifdef SD_MOD_CLOCK_FACES
#include <string>
#include <vector>
#include "lvgl.h"
#include "esphome/core/time.h"
#include "header_bar.h"

namespace runtime_tiles {
struct SaverFace;
namespace clock_faces {
// The faces of the library (firmware 0.60.0+), by the key a tile's display or the screensaver's face gives them. On a
// tile three take the places of the faces they replaced: `analog` is the rim, `dial` the round dial, `digital` the
// dots (the screensaver names that one `dots`, beside its own digital clock).
enum Face : uint8_t {
  RIM,
  ROUND,
  DIGITS,
  STACK,
  CORNER,
  RING,
  FAN,
  SUN,
  WORDS,
  LCD,
  WANDER,
  ONEDOT,
  PRIDE,
  FACE_COUNT,
  NONE = 255
};

Face face_of(const std::string &key);
// The room a face draws in: a clock tile's whole card (its padding, its corner) or the screensaver's whole glass.
struct Room {
  int W = 0, H = 0, pad = 0, radius = 0;
};

// The tones it draws in: the card's or the screensaver's look (theme::clock).
struct Tones {
  uint32_t ground = 0, ink = 0, soft = 0, tick = 0, minor = 0, hand = 0, edge = 0, accent = 0, track = 0, rail = 0;
  bool dark = false;
};

// What only the sun face needs: today's sunrise and sunset ("HH:MM"), from Home Assistant's sun.
struct SunTimes {
  std::string rise, set;
};

// Whether a face can show its seconds (catalogue/screen.yaml `clock: {seconds}`): the faces with hands get a seconds
// hand, Stack and LCD the seconds small beside the minutes. The others stand for the minute or longer.
bool has_seconds(Face face);
// Whether a face draws along the edges of its room (the rim's ticks, the fan's field): where no card gives it those
// edges it is a round dial.
bool to_edges(Face face);
// The face, whole, into `stage` (an object the size of the room, cleaned by the caller). With `seconds` a face that has
// them shows its seconds and moves them on every second by itself (tick_tiles, tick), only what they cover drawn again.
void draw_face(lv_obj_t *stage, Face face, const Room &room, const Tones &tones, const esphome::ESPTime &now,
               const SunTimes &day, bool seconds = false);
// The face whole into the screensaver's root, every minute: Glass, Classic (with the clock's row of entities, the
// temperature first, or `degrees` alone) or Bauhaus.
void draw(lv_obj_t *root, const SaverFace &face, const esphome::ESPTime &now, const std::vector<header_bar::Item> &row,
          const std::string &degrees);
// Every second: the screensaver's seconds one step on, only its old and its new strip drawn again.
void tick(const esphome::ESPTime &now);
// Every second while the screen is awake: the seconds of the clock tiles on the glass one step on.
void tick_tiles(const esphome::ESPTime &now);
// The face left the glass (the screensaver hid): its hands are no longer there to move.
void forget();
}  // namespace clock_faces
}  // namespace runtime_tiles
#endif
