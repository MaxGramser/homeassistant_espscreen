#pragma once
// A tile's face: what a tile that draws itself is, and the names of everything a card can draw into its layer.
//
// Most tiles are a card with a name, a state and a control, and the renderer lays those out (render_tile_lvgl.h). A
// tile with a face draws its whole card: a clock, the energy, a calendar, a robot's map, a plugin. A face is one row of
// the register (tile_faces_lvgl.h): when it stands, how it is drawn, which of its parts a finger can press and what a
// tap on one does. What a face keeps with a card (its plan, its data) is a FaceState: the card owns it and lets it go
// with what it drew, so a face has nothing to free by hand. What it knows nothing of: LVGL's objects and any one face.
// What proves it: tests/test_tile_faces.py (each face once in the register), tests/test_layout_audit.py (each drawn).
#include <cstdint>
#include <string>
#include "lvgl.h"

namespace runtime_tiles {
struct Widgets;
struct Tile;

// What a card has drawn into its layer (Widgets::extra): its parts belong to this and to nothing else.
enum class Drawn : uint8_t {
  NONE,
  // The clock's faces: a dial with its date beside or under it, digits, one calm hand, flip blocks, the night's, a
  // drawing.
  ANALOG,
  ANALOG_DATE,
  DIGITAL,
  CALM,
  FLIP,
  BEDSIDE,
  LIBRARY,
  // The weather and the sun.
  FORECAST,
  FORECAST_ROWS,
  WEEK,
  SUNPATH,
  // The faces that keep a state.
  ENERGY,
  ENERGY_TODAY,
  CALENDAR,
  TODO,
  TEXT,
  METER,
  VACUUM,
  SCENE,
  PLUGIN,
  // What a card with a name and a state draws beside them: a graph, a tall card's own control, a player, a cover's
  // slats.
  GRAPH,
  TALL,
  MEDIA,
  MEDIA_LARGE,
  MEDIA_SHOW,  // over the whole page, with its cover to the glass's edges (media_show_lvgl.h)
  FAVORITE,
  COVER_TILT,
  // A tile on the console or in the widget column (spot_view.h).
  SPOT,
};

// Its name in the log and in the editor's report of a page.
inline const char *name_of(Drawn drawn) {
  switch (drawn) {
    case Drawn::NONE: return "";
    case Drawn::ANALOG: return "analog";
    case Drawn::ANALOG_DATE: return "calendar";
    case Drawn::DIGITAL: return "digital";
    case Drawn::CALM: return "calm";
    case Drawn::FLIP: return "flip";
    case Drawn::BEDSIDE: return "bedside";
    case Drawn::LIBRARY: return "library";
    case Drawn::FORECAST: return "forecast";
    case Drawn::FORECAST_ROWS: return "forecast_rows";
    case Drawn::WEEK: return "week";
    case Drawn::SUNPATH: return "sunpath";
    case Drawn::ENERGY: return "energy";
    case Drawn::ENERGY_TODAY: return "energy_today";
    case Drawn::CALENDAR: return "calendar_card";
    case Drawn::TODO: return "todo_card";
    case Drawn::TEXT: return "text_card";
    case Drawn::METER: return "meter_card";
    case Drawn::VACUUM: return "vacuum_tile";
    case Drawn::SCENE: return "scene";
    case Drawn::PLUGIN: return "plugin";
    case Drawn::GRAPH: return "graph";
    case Drawn::TALL: return "tall";
    case Drawn::MEDIA: return "media";
    case Drawn::MEDIA_LARGE: return "media_large";
    case Drawn::MEDIA_SHOW: return "media_show";
    case Drawn::FAVORITE: return "favorite";
    case Drawn::COVER_TILT: return "cover_tilt";
    case Drawn::SPOT: return "spot";
  }
  return "";
}

// What a face keeps of its own with a card. It goes when the card draws something else (end_extra), before the parts it
// drew, and with the card.
struct FaceState {
  virtual ~FaceState() = default;
};

// The room a face draws in, and the line the renderer worked out for the tile (its state in words).
struct FaceRoom {
  int width, height;
  const std::string &line;
};

// One face. `shows` says whether this tile wears it on this card, as they are now; the first in the register that says
// yes draws the card.
struct TileFace {
  bool (*shows)(const Widgets &w, const Tile &t);
  void (*render)(Widgets &w, const Tile &t, const FaceRoom &room);
  // The part under `point` a tap would act on: where it lies on the glass and how round it is. Null where the whole
  // card is one thing to a finger.
  bool (*part_at)(const Widgets &w, const Tile &t, const lv_point_t &point, lv_area_t &area, int &radius) = nullptr;
  // A short tap: true when a part of the face took it, false for the tile's own tap. Null where no part takes one.
  bool (*tap)(Widgets &w, const Tile &t) = nullptr;
  // Whether that tap changes a value as a wish (docs/OPTIMISTIC.md), so every clean tap counts. Null: it does not.
  bool (*tap_wishes)(const Widgets &w, const Tile &t) = nullptr;
  // The part of it that breathes while the tile waits (wait_sign_lvgl.h). Null: all it draws.
  lv_obj_t *(*waits)(const Widgets &w) = nullptr;
};
}  // namespace runtime_tiles
