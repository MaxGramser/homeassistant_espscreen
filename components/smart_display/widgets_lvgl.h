// One card on the glass: the objects it is made of, the look it is painted in, and the sets of cards kept for other
// pages.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a tile shows on it (render_tile_lvgl.h).
// What proves it: web/wasm/test_kept_colour.mjs, web/wasm/test_look.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What a card was painted from (GitHub #349): everything the palette pass of render_slot reads, kept as one value and
// compared whole. A card skips that pass only when all of it is as it was. The pass once compared a list of fields and
// the state's colour was missing from it (a thermostat from Auto to Heat on a kept page came back in its old colour); a
// new input of the pass goes in here, and web/wasm/test_kept_colour.mjs changes one input at a time on a kept page.
struct PaintedFrom {
  int palette = -1;   // available, active, the slider's colour, a picture over the card, a lock's colour and question;
                      // -1: not painted yet, or asked to paint again (Widgets::paint_again)
  uint64_t look = 0;  // the card's face, "Background: none", its look and ground in a section
  uint32_t accent = 0;  // the state's colour, a lamp's own while it is on
  bool key = false, page = false, letterbox = false,
       bar = false;          // a bedside key, a page tile, a letterboxed picture, the slider's bar
  Drawn mode = Drawn::NONE;  // the parts the card draws (drawn), each painted its own way
  uint8_t coat = 0;          // what of it is in its scene's colours (its Coat in module_scene_colours.h), which dress() lays over this
  bool operator==(const PaintedFrom &o) const {
    return palette == o.palette && look == o.look && accent == o.accent && key == o.key && page == o.page &&
           letterbox == o.letterbox && bar == o.bar && mode == o.mode && coat == o.coat;
  }
};

struct GraphPicture;
// The parts of a player that is drawn over a whole page or as a large tile (Widgets::parts).
namespace media_part {
constexpr unsigned ART = 0, GLYPH = 1, TITLE = 2, ARTIST = 3, BAR = 4, FILL = 5, ELAPSED = 6, TOTAL = 7, PREVIOUS = 8,
                   PLAY = 9, NEXT = 10, DOWN = 11, VOLUME = 12, UP = 13, PICTURE = 14;
}  // namespace media_part
struct Widgets {
  lv_obj_t *tile{}, *title{}, *value{}, *circle{}, *icon{};
  size_t index{};
  lv_obj_t *slider{}, *unit{};
  // What the card's colours were last painted from (render_slot); paint_again() makes the next render paint them.
  PaintedFrom painted;
  void paint_again() { painted = PaintedFrom{}; }
  const lv_font_t *value_font{}, *icon_font{};
  // Wide cards span both columns; custom cards (clock, forecast, graph) draw into `extra`.
  // Full (firmware 0.2.62+) takes the whole page: the double-width card's head on top, a control at the bottom.
  bool wide = false, full = false;
  int base_width = 0, base_height = 0;
  const lv_font_t *title_font{};
  // A key of a bedside clock (firmware 0.8.0+): the card is the round key itself, `key_size` across, in the place its
  // clock gives it (place_page). The card, circle, icon and colours are a tile's; only the shape is the key's.
  bool key = false;
  int key_size = 0;
  // The heartbeat an alarm or lock circle of this card runs (an AlarmLook) and the state change it last marked
  // (alarm_tile_look). They belong to the card, not to the slot: a kept page's cards leave the glass with their
  // animation and come back with it (firmware 0.16.0+; before, a ring kept beating on a card whose lock had settled).
  uint8_t alarm_look = 0;
  uint32_t alarm_mark = 0;
  uint32_t counted = 0;  // what a still glass last showed of a time that counts down here (still_glass.h)
  // `extra_full`: the size the parts were built for; a slot that changes between full and double width rebuilds them.
  // `base_circle`: the board's icon circle (TILE_ICON_SIZE), the one size of the head a board states.
  int base_circle = 0;
  // A button's key, pushed this far into its foot by a finger (button_view::press animates it; docs/BUTTON.md).
  int16_t cap_sink = 0;
  lv_obj_t *extra{};
  Drawn drawn = Drawn::NONE;
  bool extra_full = false;
  std::array<lv_obj_t *, 36> parts{};
  lv_point_precise_t *points{};
  // Cache shared by mutually exclusive custom renderers. Clocks store their dial
  // geometry; cover tiles reuse cx/cy/width for bounds and a structure signature,
  // avoiding additional per-slot state for an optional control.
  int hand_cx = 0, hand_cy = 0, hand_r = 0, hand_width = 1;
  // A media tile over the whole page (firmware 0.2.64+): the width of its progress bar, so the fill can run once a
  // second without a card redraw.
  int media_bar_w = 0;
  // The area under a polyline (graph, sun path) in one even tone, painted by the extra container's draw event.
  const lv_point_precise_t *fill_points{};
  unsigned fill_count = 0;
  int fill_x = 0, fill_y = 0, fill_base = 0;
  lv_color_t fill_color{};
  lv_opa_t fill_opa = 0;
  // A graph's soft sides (dev, 11-29): the whole graph fades in at its left and out at its right, over fill_w from
  // fill_x (render_graph, extra_edges); 0 for none.
  int fill_w = 0;
  lv_color_t graph_line{};  // the colour of a graph that is a picture of its own (GraphPicture)
  // Direct controls on a wide card: a panel at the right with pill keys, a -/+ pill,
  // a slider or a toggle. Objects are rebuilt only when the control set changes.
  lv_obj_t *panel{};
  std::string panel_mode;
  bool panel_dirty = false, panel_full = false, panel_tall = false;
  uint8_t panel_pair = 0;
  int panel_w = 0;
  uint16_t panel_layout_w = 0, panel_layout_h = 0;
  // A row's three keys, and after them the - and + of a player's volume over that row (VOLUME_KEYS), which say nothing
  // with their command.
  static constexpr unsigned VOLUME_KEYS = 3;
  std::array<lv_obj_t *, VOLUME_KEYS + 2> keys{}, key_icons{};
  std::array<int, VOLUME_KEYS + 2> key_commands{};
  std::array<std::string, VOLUME_KEYS> key_args;
  std::array<int, VOLUME_KEYS + 2> key_checked{};
#ifdef SD_MOD_LIGHT_PRESETS
  // A light's presets on its panel (module light_presets): a round key each, the presets they were made for and their
  // size.
  std::array<lv_obj_t *, light_presets::MAX> dots{};
  const void *dots_of = nullptr;
  int dots_size = 0;
#endif
  // A thermostat's mode bar as its panel ("Mode", firmware 0.19.0): its segments, on the panel's track (pill).
  std::array<lv_obj_t *, climate_tile::SEGMENTS> segments{};
  lv_obj_t *pill{}, *pill_value{}, *knob{}, *control_slider{};
  int knob_on = -1;
  lv_color_t panel_accent{}, panel_text{};
  // The tile was drawn waiting (tile_waits), and the part of it that breathes for that (wait_sign_lvgl.h).
  bool waits = false;
  lv_obj_t *breathes{};
  // The firmware's spinner on a camera card while its picture loads (firmware 0.3.3).
  lv_obj_t *loading{};
  // A camera tile's live picture (firmware 0.2.77+) or a media tile's album cover (0.2.78+) in the icon's place.
  lv_obj_t *picture{};
  // The picture the tile's last round asked for (tile_picture::key, card_picture_wants), "" for none, and the place its
  // card gave it when it was drawn (the icon's circle of art_size at art_x, art_y; 0 for the whole card).
  std::string art_key;
  int art_size = 0, art_x = 0, art_y = 0;
  // The album cover a media card over the whole page shows (firmware 0.3.2+): the player, its picture's mark, the size
  // and colour asked for and where it goes on the card, so a kept page can have it fetched ahead and put on the card.
  std::string cover_entity, cover_mark;
  int cover_size = 0;
  uint32_t cover_ground = 0;
  media_card::Rect cover_rect{};
  // The cover the card shows (its album_key, "" for none), and until when it keeps that cover while the next one is on
  // its way (firmware 0.52.0; 0: it keeps none).
  std::string cover_shown;
  uint32_t cover_hold = 0;
  bool media_live = false;  // the media card shows "Live" for a stream (media_live), drawn again when that changes
  // The face that draws the card (tile_faces_lvgl.h), null for a card with a name and a state; and what whatever drew
  // the card's layer keeps with it (state_of, state_on), gone before its parts are (end_extra).
  const TileFace *face{};
  std::unique_ptr<FaceState> face_state;
  // The card's look and what lies behind it, both relative to the screen's look (theme::screen_dark), so a change of
  // Dark mode needs no card told: `look_other`, the card is painted in the other look (its section follows its
  // contrast); `ground_role` in the look `ground_other` gives, what lies behind it (PAGE, or its section's SECTION /
  // SECTION_CONTRAST panel). Set where the sections module places the card on its own page; a card outside a section,
  // and every card of a board without sections, keeps the screen's look on the page.
  bool look_other = false, ground_other = false;
  uint8_t ground_role = theme::PAGE;
  // The page's place it stands in (spot_view.h): the grid, the console or the widget column. The place decides the
  // form.
  uint8_t spot = 0;
  bool spot_light = false;  // its console stands on a light ground (section_layout.h)
};

// What the card keeps for what is drawn on it, or null: `drawn` says whose state it is, so no other's is ever read.
template <class State>
inline State *state_of(const Widgets &w, Drawn drawn) {
  return w.drawn == drawn ? static_cast<State *>(w.face_state.get()) : nullptr;
}

// The same for a card that is being drawn (after begin_extra, which let go of any other's), made where it has none yet.
template <class State>
inline State &state_on(Widgets &w) {
  if (!w.face_state) w.face_state.reset(new State());
  return *static_cast<State *>(w.face_state.get());
}

// The one door into a card's paint (docs/THEME.md, "A card's look"): for as long as it lasts, the roles are the card's
// look. Every path that paints into a card enters through it, with the card's Widgets or, where LVGL draws later (a
// draw callback), with one of the card's own objects; outside one the look is the screen's. Nested scopes are fine:
// each sets the card's look from the screen's, and gives back what was there.
#ifdef SD_MOD_SECTIONS
struct CardScope : theme::LookScope {
  explicit CardScope(const Widgets &w) : theme::LookScope(w.look_other) {}
  explicit CardScope(const lv_obj_t *obj) : theme::LookScope(theme::other_look(obj)) {}
};
#else
// A board without sections: every card is in the screen's look, so the door costs nothing (docs/MODULES.md).
struct CardScope {
  explicit CardScope(const Widgets &) {}
  explicit CardScope(const lv_obj_t *) {}
  void end() {}
};
#endif
// The two answers about a card's colours (docs/THEME.md "A card's look"), answerable at any moment, in a paint or away
// from one (a picture's question, a plugin's call). What lies behind the card: the page, or the panel of the section it
// stands in, in that panel's look. A picture's corners are rounded over it (an album cover, a camera), and a bare card
// shows it: a contrast section is dark where the page is light.
inline uint32_t card_ground(const Widgets &w) {
  return theme::hex_in(static_cast<theme::Role>(w.ground_role), theme::screen_dark != w.ground_other);
}

// The card's own colour as a value: what a plugin tile gave its card (plugin API 0.26), else the tile's background.
inline theme::Face card_face(const Widgets &w);
// The card's own colour as it is painted, in the card's look.
inline uint32_t card_surface(const Widgets &w) {
  CardScope scope(w);
  return theme::surface(card_face(w));
}

// What stands behind something on this card: the card's own colour, or the ground where the card draws none (a bare
// card, or one in a page's console or column).
inline uint32_t card_behind(const Widgets &w, bool transparent) {
  return transparent || w.spot ? card_ground(w) : card_surface(w);
}

// A page is being built off the glass (warm_page): its cards ask for no pictures and wake nothing.
inline bool warming = false;
constexpr unsigned POINT_BUFFER = 128;
// The points a card's lines are drawn through (a graph, a clock's hands, a history chart): a kilobyte each, PSRAM first
// (roomy.h). LVGL reads them only when it draws, and its objects live in PSRAM already; inside the chip, one for every
// card of every kept page took the memory Wi-Fi needs (2026-10-13). Aborts, as the `new[]` before it did, only when no
// memory has room.
inline lv_point_precise_t *new_points() {
  void *p = roomy::allocate(sizeof(lv_point_precise_t) * POINT_BUFFER);
  if (!p) std::abort();
  return static_cast<lv_point_precise_t *>(p);
}

inline void free_points(lv_point_precise_t *&p) {
  if (p) roomy::release(p);
  p = nullptr;
}

// One widget per cell of the grid the screen runs on: the cards make_cells makes at boot. The table is sized for the
// biggest grid the screen may be given (CELLS_MAX, about 700 bytes a cell), so a board with PSRAM keeps it there,
// beside the kept pages' sets (firmware 0.53.0+): fifteen cells inside the chip would take 10 KB the 4-inch Guition
// does not have to spare. Without PSRAM it stays inside the chip, as before.
inline std::array<Widgets, CELLS_MAX> &glass_cards() {
  using Table = std::array<Widgets, CELLS_MAX>;
#ifdef USE_ESP32
  void *memory = heap_caps_malloc(sizeof(Table), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!memory) memory = heap_caps_malloc(sizeof(Table), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else
  void *memory = std::malloc(sizeof(Table));
#endif
  return *new (memory) Table();
}

SD_GLOBAL std::array<Widgets, CELLS_MAX> &widgets SD_INIT(= glass_cards());
// ---- Pages kept whole (firmware 0.3.2+, kept_pages.h) ----
// A board with PSRAM keeps the cards of the pages it has shown. `widgets` is always the set on the glass; a page that
// leaves the glass takes its set onto the shelf, hidden, and a page that comes back brings its own set with it. A card
// keeps its index in whichever set holds it, and its callbacks name that index (or `&widgets[index]`), so a set is only
// ever exchanged whole: a callback fires on the glass, where `widgets[index]` is that very card. Cards are drawn only
// while they are on the glass. The first set is the board's own (make_cells), make_card builds the others alike.
using CardSet = std::array<Widgets, CELLS_MAX>;
inline kept_pages::Shelf shelf;
inline kept_pages::Changes changes;  // what a card could show, numbered as it is asked for (kept_pages.h)
inline uint32_t glass_synced = 0;    // the change number the cards on the glass are drawn up to
inline std::array<CardSet *, kept_pages::MAX_KEPT> kept_sets{};
// The styles of a card (packages/core.yaml hands them over at boot), for the cards make_card builds.
struct CardLook {
  lv_style_t *tile = nullptr, *circle = nullptr, *title = nullptr, *value = nullptr;
};

inline CardLook card_look;
inline uint32_t last_turn_ms =
    0;                          // the last page turn: pictures wait until the pages stand still (camera_view::settled)
inline void live_tiles_halt();  // live tiles stop at once (a page turns; live_tiles_round)
inline void live_tile_answer(size_t index, const std::string &url);
inline uint32_t touched_at =
    0;                       // the last finger on the glass: pages are prepared in the background only after a pause
inline int kept_limit = -1;  // at most this many pages kept, -1 for as many as fit (a diagnostic build's A/B)
// Every card, on the glass and kept.
template <class F>
inline void each_card(F f) {
  for (auto &w : widgets) f(w);
  for (auto *set : kept_sets)
    if (set)
      for (auto &w : *set) f(w);
}

inline void tile_picture_place(Widgets &w, const Tile &t, int size, int x, int y);
// A camera or cover that fills its card but came smaller than the card (the picture cap, GitHub #68): the card behind
// it is dark, as around a picture full screen, so the white name over it stays readable (firmware 0.9.0+).
inline bool letterboxed(const Widgets &w) {
#if LV_USE_IMAGE
  if (w.spot || !w.picture || !w.tile || lv_obj_is_hidden(w.picture) || lv_obj_get_index(w.picture) != 0) return false;
  return lv_obj_get_style_width(w.picture, LV_PART_MAIN) < lv_obj_get_width(w.tile) ||
         lv_obj_get_style_height(w.picture, LV_PART_MAIN) < lv_obj_get_height(w.tile);
#else
  (void) w;
  return false;
#endif
}

inline bool tile_picture_waiting(const Widgets &w, const Tile &t);
inline bool tile_picture_marquee_ready(const Widgets &w, const Tile &t);
// A picture over the whole card: a media player's cover on a 1x2 or 2x2 tile, dimmed under its track (firmware 0.3.1),
// and a live camera in full colour with its name at the bottom, on a shade the app puts in the picture: on a 1x2 or 2x2
// tile since 0.3.3, on every size since 0.3.7 (the small square in the icon's place said too little to be of use).
// A map (firmware 0.20.0) fills its card on every size too, with its name drawn into the picture by the app.
// A favourite (firmware 0.24.0+) fills its card with what it plays on every size, as a live camera does.
// A player's album cover over the whole card on every size (a card of one row since the picture system; taller ones
// since firmware 0.3.1, when it stood in the icon's place on one row), as a camera's and a favourite's picture are.
// A player on the console: its cover lies in the disc of its key, whatever its tile shows elsewhere (spot_view.cpp).
inline bool spot_cover(const Widgets &w, const Tile &t) {
  return w.spot == spot_view::CONSOLE && w.drawn == Drawn::SPOT && t.domain() == Domain::MEDIA_PLAYER &&
         !t.extra().media_picture.empty();
}

inline bool card_art(const Tile &t) {
  return (!t.full && t.cover_tile()) || t.live() || t.is_map() || (t.favorite() && t.pictured()) || t.photo_button();
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
