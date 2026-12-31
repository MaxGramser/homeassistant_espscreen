// The register of cards: one row for each kind of card a tile opens. The first row whose `shows` says yes is the
// tile's.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a card draws (the cards, each in its own part or module).
// What proves it: tests/test_card_kinds.py, web/wasm/test_card_parts.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
template <Domain... D>
bool of_domain(const Tile &t) {
  return ((t.domain() == D) || ...);
}

inline constexpr CardKind CARD_KINDS[] = {
    // ---- A whole page of its own ----
    {.shows = of_domain<Domain::CALENDAR>,
     .open = [](lv_obj_t *root, Tile &t, unsigned index) { calendar_view::open(root, t, index); }},
#ifdef SD_MOD_CLOCK_PAGE
    // The clock tile's own page: the time and the facts of the day.
    {.shows = [](const Tile &t) { return t.is_clock(); },
     .open = [](lv_obj_t *root, Tile &t, unsigned index) { clock_view::open(root, t, index); }},
#endif
#ifdef SD_MOD_ENERGY_HISTORY
    // The house's use, its solar and its devices, a period at a time.
    {.shows = [](const Tile &t) { return t.entity == energy_history_view::ENTITY; },
     .open = [](lv_obj_t *root, Tile &, unsigned) { energy_history_view::open(root); }},
#endif
#ifdef SD_MOD_TODO
    // The whole list and its keyboard (firmware 0.61.0+).
    {.shows = of_domain<Domain::TODO>,
     .open = [](lv_obj_t *root, Tile &t, unsigned index) { todo_view::open(root, t, index); },
     .closed = todo_view::closed},
#endif
#ifdef SD_MOD_TEXT_EDIT
    // A text's field with the keyboard (firmware 0.61.0+). Home Assistant's own field is disabled while the entity is
    // unavailable (and empty while it has no value yet), and so is this one: such a text gets the plain card that says
    // so.
    {.shows =
         [](const Tile &t) {
           return tile_controls::text_entity(t.domain()) && t.received && t.state != "unavailable" && fresh();
         },
     .open = [](lv_obj_t *root, Tile &t, unsigned index) { text_edit_view::open(root, t, index); },
     .closed = text_edit_view::closed},
#endif
    // ---- A card under the top bar ----
    // A day of a sensor is a picture as much as a cover is: it may take the whole glass, and only the row of range keys
    // under it keeps a hand's width (overlay_card::reach).
    {.shows = history_card,
     .build = render_history_detail,
     .room = overlay_card::graph,
     .own_state = true,
     .start = history_start,
     .tick = history_tick,
     .forget = history_forget},
#ifdef SD_MOD_VACUUM_CARD
    // The whole glass on landscape glass with a map, and on low glass.
    {.shows = of_domain<Domain::VACUUM>,
     .build = vacuum_card::render,
     .room_for = [](const Tile &t) { return vacuum_card::wide(t) ? overlay_card::picture : overlay_card::controls; },
     .own_state = true,
     .tick = vacuum_badge_tick,
     .back = vacuum_card::back,
     .forget =
         [] {
           vacuum_badge = nullptr;
           vacuum_notices::forget();
           vacuum_card::card_cleared();
         },
     .closed = vacuum_card::closed},
#else
    {.shows = of_domain<Domain::VACUUM>,
     .build = render_vacuum_detail,
     .own_state = true,
     .tick = vacuum_badge_tick,
     .back =
         [] {
           if (!vacuum_notices::open) return false;
           vacuum_notices::open = false;
           show_card_again();
           return true;
         },
     .forget =
         [] {
           vacuum_badge = nullptr;
           vacuum_notices::forget();
         },
     .closed = [] { vacuum_notices::open = false; }},
#endif
    // A humidifier is the thermostat's card in percent: its power key, the humidity it is set to, its modes. A water
    // heater
    // is the thermostat's card as it is, with its away mode as a row.
    {.shows = [](const Tile &t) { return tile_controls::thermostat(t); },
     .build = render_climate_detail,
     .columns = climate_columns,
     .title = climate_title,
     .own_state = true,
     .start =
         [](const Tile &) {
           climate_list = 0;
           climate_page = 0;
           select_page = -1;
         },
     .back = climate_list_close,
     .forget = [] { climate_widgets = {}; }},
    {.shows = of_domain<Domain::COVER>,
     .build = render_cover_detail,
     .room_for =
         [](const Tile &) { return cover_view::able() && ui::large() ? overlay_card::graph : overlay_card::controls; },
     .columns = cover_columns},
    {.shows = of_domain<Domain::REMOTE>,
     .build = render_remote_detail,
     .start = [](const Tile &) { select_page = -1; }},
    {.shows = of_domain<Domain::SELECT, Domain::INPUT_SELECT>,
     .build = render_select_detail,
     .own_state = true,
     .start = [](const Tile &) { select_page = -1; }},
    // "Now playing" (firmware 0.2.64+): the cover, the track, a running progress bar, round keys and the volume row, on
    // its
    // cover's colour. A card that opens shows its cover and colour as they are; one built again keeps its face.
    {.shows = of_domain<Domain::MEDIA_PLAYER>,
     .build = render_media_detail,
     .room = overlay_card::picture,
     .own_state = true,
     .start = [](const Tile &) { media_face = MediaFace{}; },
     .forget = [] { media_widgets = {}; },
     .closed = media_library::close},
    {.shows = of_domain<Domain::LIGHT, Domain::FAN>,
     .build = render_light_detail,
     .columns = light_columns,
     .own_state = true,
     .forget = [] { light_value = nullptr; }},
    // It opens on the hours where its tile shows them (render_weather_detail falls back to the days).
    {.shows = of_domain<Domain::WEATHER>,
     .build = render_weather_detail,
     .room = overlay_card::graph,
     .start = [](const Tile &t) { weather_view = t.display == "hourly" ? 1 : 0; }},
    {.shows = of_domain<Domain::ALARM_CONTROL_PANEL>,
     .build = render_alarm_detail,
     .back = alarm_pad_back,
     .forget = alarm_forget_widgets,
     .closed = alarm_close_pad},
    {.shows = of_domain<Domain::LOCK>, .build = render_lock_detail, .back = alarm_pad_back, .closed = lock_card_closed},
    {.shows = [](const Tile &t) { return tile_controls::runnable(t.domain()); }, .build = render_run_detail},
    {.shows = of_domain<Domain::TIMER>, .build = render_timer_detail},
    {.shows = of_domain<Domain::SUN>, .build = render_sun_detail},
    // Anything else says its name and its state.
    {.shows = [](const Tile &) { return true; }},
};

inline const CardKind &card_kind(const Tile &t) {
  for (const auto &kind : CARD_KINDS)
    if (kind.shows(t)) return kind;
  return CARD_KINDS[std::size(CARD_KINDS) - 1];
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
