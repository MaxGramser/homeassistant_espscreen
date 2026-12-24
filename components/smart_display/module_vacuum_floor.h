#pragma once
// The moving part of a robot's larger tile (module vacuum_card, docs/VACUUM.md): the floor it drives on and a finger
// can take it from, and the robot on its own map. Both are painted by one canvas of the tile (module_vacuum_tile.cpp),
// under its words and keys. robot_floor.h and map_robot.h have the sums.
#include <cstdint>
#include <string>
#include "lvgl.h"

namespace vacuum_floor {
struct Scene;
struct Robot {
  std::string entity, state;
  int progress = -1;      // how far the run is, -1 unknown
  bool starting = false;  // asked to start, and it has not said so yet
  bool own = false;       // the map is a floor plan of someone's own, whose floor shows through the lane
};

// The floor on `canvas` (its place is set by the tile). `wood`: planks, else an even ground. `round`: the card's
// corners.
void floor(Scene *&s, lv_obj_t *canvas, const Robot &robot, bool wood, int round);
// The robot on its map on `canvas`; false where this robot's place is not known, and the map is the picture's alone.
// `on_card`: the canvas stands on an open card, not on a tile of the page.
bool map(Scene *&s, lv_obj_t *canvas, const Robot &robot, bool on_card = false);
void paint(Scene *s, lv_event_t *e);
// A finger on the canvas's card: what it did with the robot. TAKEN: it has it, so the tile and the page keep off it.
enum class Took : uint8_t { NOTHING, TAKEN, START, HOME };
Took finger(Scene *s, lv_event_code_t code, const std::string &state);
void release(Scene *&s);
}  // namespace vacuum_floor
