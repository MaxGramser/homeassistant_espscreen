// The register of faces: every tile that draws its whole card itself, one row each. A new one is a row here.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how a face draws (its own file) and how a card with a name and a state is laid out
// (tile_layout_lvgl.h).
// What proves it: tests/test_tile_faces.py, tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A face whose file draws a tile into a width and a height, as a row of the register wants it.
template <void (*DRAW)(Widgets &, const Tile &, int, int)>
inline void drawn_by(Widgets &w, const Tile &t, const FaceRoom &room) {
  DRAW(w, t, room.width, room.height);
}

// A face that may also stand in a page's widget column (spot_view::widget says which of them do): there it has no card,
// so it takes the column's own room, on the edge its words and numbers start at.
template <void (*DRAW)(Widgets &, const Tile &, int, int)>
inline void in_column(Widgets &w, const Tile &t, const FaceRoom &room) {
#ifdef SD_MOD_SECTIONS
  if (w.spot == spot_view::WIDGET) {
    const auto own = spot_view::column_room(w, t, room.width, room.height);
    DRAW(w, t, own.w, own.h);
    lv_obj_set_pos(w.extra, own.x - own.left, own.y - own.top);
    return;
  }
#endif
  DRAW(w, t, room.width, room.height);
}

inline bool answers(const Tile &t) { return fresh() && t.available(); }

// The order counts only where two could stand: a robot's own tile before a plugin's, the night's clock before the
// clock.
inline constexpr TileFace FACES[] = {
#ifdef SD_MOD_SECTIONS
    // A tile on the console is an instrument (a plugin's draws its own), and in the widget column words on the page
    // (spot_view.h).
    {.shows =
         [](const Widgets &w, const Tile &t) {
           return (w.spot == spot_view::CONSOLE && !t.is_plugin()) ||
                  (w.spot == spot_view::WIDGET && spot_view::widget(t));
         },
     .render = drawn_by<spot_view::render>,
     .tap = spot_view::tap,
     .tap_wishes = spot_view::tap_wishes},
#endif
    // The energy card (firmware 0.47.0+): the house's flow, or its rows.
    {.shows = [](const Widgets &, const Tile &t) { return t.is_energy(); },
     .render = drawn_by<energy_view::render>,
     .part_at = energy_view::part_at},
    // The calendar (firmware 0.56.0+). A room's card books on its keys; the rest of it opens its full screen.
    {.shows = [](const Widgets &, const Tile &t) { return t.domain() == Domain::CALENDAR; },
     .render = drawn_by<calendar_view::render>,
     .part_at = calendar_view::part_at,
     .tap = calendar_view::card_tap},
#ifdef SD_MOD_ENERGY_HISTORY
    // Used today and Solar today: today's hours beside or under their number.
    {.shows = [](const Widgets &, const Tile &t) { return t.is_energy_today(); },
     .render = drawn_by<energy_history_view::render_tile>},
#endif
#ifdef SD_MOD_TEXT_CARD
    // The template tile (firmware 0.58.0+): the rows Home Assistant rendered.
    {.shows = [](const Widgets &, const Tile &t) { return t.is_text(); }, .render = drawn_by<text_card_view::render>},
#endif
#ifdef SD_MOD_TODO
    // The to-do list (firmware 0.61.0+). Without the module it is a tile with the number of open items as its state.
    {.shows = [](const Widgets &, const Tile &t) { return t.domain() == Domain::TODO; },
     .render = drawn_by<todo_view::render>,
     .part_at = todo_view::part_at,
     // The rest of the card opens its full screen (tile_controls::tap_route).
     .tap = todo_view::card_tap},
#endif
    // A sensor's meter (firmware 0.56.0+): a ring, a tape or a bar of cells.
    {.shows = [](const Widgets &, const Tile &t) { return t.is_meter(); }, .render = drawn_by<meter_view::render>},
#ifdef SD_MOD_SCENE_TILES
    // A light as its glow, a weather tile as its sky (docs/SCENES.md), with the tile's line on it.
    {.shows = [](const Widgets &, const Tile &t) { return scene_tiles::shows(t); },
     .render = [](Widgets &w, const Tile &t,
                  const FaceRoom &room) { scene_tiles::render(w, t, room.line, room.width, room.height); },
     .waits = [](const Widgets &w) { return w.parts[scene_tiles::SIGN]; }},
#endif
#ifdef SD_MOD_VACUUM_CARD
    // A robot's larger tile (docs/VACUUM.md, "A larger tile"): a map, rooms or routines with its keys, on a tall card.
    {.shows = [](const Widgets &, const Tile &t) { return t.domain() == Domain::VACUUM && vacuum_face::shows(t); },
     .render = drawn_by<vacuum_face::render>,
     .tap = vacuum_face::card_tap},
#endif
    // A plugin's tile (docs/PLUGINS.md), when this screen has its plugin; else it is a plain card that says so.
    {.shows = [](const Widgets &, const Tile &t) { return t.is_plugin() && plugin_host::known(t); },
     .render = drawn_by<plugin_host::render>},
#ifdef SD_MOD_TAKEOVER
    // A player that takes the page over (docs/MEDIA_SHOW.md).
    {.shows = [](const Widgets &, const Tile &t) { return media_show_view::shows(t); },
     .render = drawn_by<media_show_view::render>,
     .tap = media_show_view::tap,
     .waits = [](const Widgets &w) { return w.parts[media_part::PLAY]; }},
#endif
    // The night's clock over the whole page, with its keys.
    {.shows = [](const Widgets &w, const Tile &t) { return t.is_bedside() && w.full; },
     .render = drawn_by<render_bedside>},
    {.shows = [](const Widgets &, const Tile &t) { return t.is_clock(); }, .render = in_column<render_clock>},
    {.shows =
         [](const Widgets &w, const Tile &t) {
           return t.domain() == Domain::SUN && t.display == "sunpath" && w.wide && !t.extra().sunrise.empty() &&
                  !t.extra().sunset.empty() && answers(t);
         },
     .render = drawn_by<render_sunpath>},
    // The days ahead (forecast), or the next hours (hourly), which keep the days where a forecast has no hours.
    {.shows =
         [](const Widgets &w, const Tile &t) {
           const bool days = (t.display == "forecast" || t.display == "hourly") && !t.extra().forecast.empty();
           const bool hours = t.display == "hourly" && t.extra().hours.size() >= 2;
           return t.domain() == Domain::WEATHER && w.wide && (days || hours) && answers(t);
         },
     .render = in_column<render_forecast>},
};

// The face this tile wears on this card, or null: a card with a name and a state, and every key of a bedside clock.
inline const TileFace *face_for(const Widgets &w, const Tile &t) {
  if (w.key) return nullptr;
  for (const TileFace &face : FACES)
    if (face.shows(w, t)) return &face;
  return nullptr;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
