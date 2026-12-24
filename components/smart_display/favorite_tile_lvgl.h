// A favourite: one playlist, album or artist on a tile of its own, which plays at a tap.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how the picture reaches the screen (docs/PICTURES.md).
// What proves it: tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- A favourite (firmware 0.24.0+, app 0.4.42+) ----
// One playlist, album or artist of a player's library on a tile of its own: a tap plays it on the speaker chosen for
// it (or where the player plays), and a tap while it plays pauses it. Holding opens the player's card. Where the board
// draws pictures, what it plays fills the card, dimmed as an album cover over a card is, with its name and line at the
// bottom and a round
// key at the bottom right; elsewhere it is an ordinary tile whose whole card is the key. What plays now has a ring of
// the accent. The app knows what each favourite plays; the screen only asks to play its tile.
inline uint32_t
    favorite_started_at[TILES_MAX]{};  // by the tile's index: a tap that is starting it, until the player plays
constexpr uint32_t FAVORITE_STARTING_MS = 12000;
inline bool favorite_starting(size_t index, const Tile &t) {
  if (index >= TILES_MAX || !favorite_started_at[index]) return false;
  if (t.extra().fav_playing || esphome::millis() - favorite_started_at[index] >= FAVORITE_STARTING_MS) {
    favorite_started_at[index] = 0;
    return false;
  }
  return true;
}

inline size_t tile_index(const Tile &t) { return model.count ? static_cast<size_t>(&t - &model.tiles[0]) : SIZE_MAX; }
// The line under its name: "Playlist", "Playlist · Kitchen"; "Starting on Kitchen" while a tap starts it, "Playing" or
// "Playing · Kitchen" while it plays.
inline std::string favorite_line(const Tile &t) {
  const auto &x = t.extra();
  const std::string speaker = !x.fav_source.empty() ? x.fav_source : x.media_source;
  if (favorite_starting(tile_index(t), t))
    return speaker.empty() ? std::string(tr(txt::media_loading)) : fill(txt::media_starting_on, "speaker", speaker);
  if (x.fav_playing)
    return x.media_source.empty() ? std::string(tr(txt::ha_media_playing))
                                  : std::string(tr(txt::ha_media_playing)) + " · " + x.media_source;
  if (x.fav_kind.empty()) return x.fav_source;
  return x.fav_source.empty() ? x.fav_kind : x.fav_kind + " · " + x.fav_source;
}

// A tap: pause what it plays, or play it.
inline void favorite_tap(size_t index) {
  if (index >= model.count) return;
  auto &t = model.tiles[index];
  if (t.extra().fav_playing && t.state == "playing") {
    wish(t, optimistic::Field::PLAYING, "0", "media_player.media_pause", "", "", media_entity(t));
    return;
  }
  // No speaker of its own and the player plays nowhere: which speaker first, as a cover in the library asks.
  const auto &x = t.extra();
  if (x.fav_source.empty() && x.media_source.empty() && !(t.supported & tile_controls::feature::MEDIA_PLAY_MEDIA) &&
      !x.media_sources.empty()) {
    media_library::speakers(t.entity, 0, static_cast<int>(index));
    return;
  }
  if (index < TILES_MAX) favorite_started_at[index] = std::max<uint32_t>(1, esphome::millis());
  library_event("esphome.screen_play", {{"entity", t.entity}, {"tile", std::to_string(index)}});
  ESP_LOGI("library", "Play favourite %u of %s", (unsigned) index, t.entity.c_str());
  refresh_tile(index, redraw_log::TileWhy::finger);
}

inline void favorite_key_event(lv_event_t *e) {
  const unsigned slot = (uintptr_t) lv_event_get_user_data(e);
  if (slot >= widgets.size() || !enabled || !fresh()) return;
  auto &w = widgets[slot];
  if (w.index >= model.count || w.drawn != Drawn::FAVORITE || !model.tiles[w.index].available()) return;
  if (!allowed(esphome::millis(), TILE_TOUCH + static_cast<int>(w.index), model.tiles[w.index].entity)) return;
  favorite_tap(w.index);
}

// The card with its picture, or while its picture is on its way the same card with the spinner every picture card
// has; false on a board without pictures and when the app has none, and the tile is drawn as an ordinary one.
inline bool render_favorite_card(Widgets &w, const Tile &t, int width, int height) {
  // Where the glass shades nothing a picture is no ground for words (tile_picture_place), and this card without its
  // picture is two lines in a corner of an empty card: the tile is an ordinary one there, its glyph in its disc, and a
  // tap plays it.
  if (!theme::shades()) {
    set_loading(w, false, width, height);
    return false;
  }
  tile_picture_place(w, t, 0, 0, 0);
  const bool photo = w.picture && !lv_obj_has_flag(w.picture, LV_OBJ_FLAG_HIDDEN),
             waiting = !photo && t.pictured() && tile_picture_waiting(w, t);
  set_loading(w, waiting, width, height);
  if (!photo && !waiting) return false;
  hide_panel(w);
  begin_extra(w, Drawn::FAVORITE, width, height);
  for (auto *part : w.parts)
    if (part) lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(w.circle, LV_OBJ_FLAG_HIDDEN);
  const bool large = ui::large();
  // The key: the size of a playback key, round and white, at the bottom right.
  const int key = std::min({kit::chip(), width / 2, height});
  const media_card::Rect r{width - key, height - key, key, key};
  const bool starting = favorite_starting(w.index, t), playing = t.extra().fav_playing && t.state == "playing";
  w.parts[0] = media_key(w.extra, w.parts[0],
                         {.at = r,
                          .icon = playing ? tile_controls::glyph::PAUSE : tile_controls::glyph::PLAY,
                          .font = mini_icon_font ? mini_icon_font : w.icon_font,
                          .tone = kit::RIMLESS,
                          .enabled = t.available(),
                          .on_tap = favorite_key_event,
                          .user = (void *) (uintptr_t) (&w - widgets.data())});
  set_number(w.parts[0], LV_STYLE_BG_OPA, starting ? LV_OPA_60 : LV_OPA_COVER);
  lv_obj_remove_flag(w.parts[0], LV_OBJ_FLAG_HIDDEN);
  // While a tap starts it, a ring turns round the key.
  if (starting) {
    if (!w.parts[1]) w.parts[1] = spinner_create(w.extra, key, ui::px(large ? 4 : 3));
    if (w.parts[1]) {
      kit::place(w.parts[1], {r.x, r.y, key, key});
      lv_obj_remove_flag(w.parts[1], LV_OBJ_FLAG_HIDDEN);
    }
  }
  // The name and its line at the bottom left, on the shade the app put in the picture.
  const int name_h = lv_font_get_line_height(w.title_font), line_h = lv_font_get_line_height(w.value_font),
            text_w = std::max(1, width - key - ui::px(large ? 8 : 4));
  set_hidden(w.title, false);
  set_hidden(w.value, false);
  set_font(w.title, w.title_font);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  kit::place(w.title, {0, height - name_h - line_h, text_w, name_h});
  kit::place(w.value, {0, height - line_h, text_w, line_h});
  return true;
}

// A favourite that plays now has a ring of the accent (firmware 0.24.0+), drawn over its picture along the card's own
// corners. An outline outside the card left the picture's corners, which the app fills with the page's colour, as a
// light wedge between the ring and the picture. The ring is drawn after the card's parts (ring_draw) and is no border:
// a wider border moved the card's inside, so the picture under it slid out past the ring by the difference and the
// card looked to grow. Every other card keeps its hairline under its parts.
inline void ring_favorite(Widgets &w, const Tile &t) {
  const bool ringed = t.favorite() && t.extra().fav_playing;
  if (lv_obj_has_flag(w.tile, LV_OBJ_FLAG_USER_1) == ringed) return;
  if (ringed) lv_obj_add_flag(w.tile, LV_OBJ_FLAG_USER_1);
  else lv_obj_remove_flag(w.tile, LV_OBJ_FLAG_USER_1);
  lv_obj_invalidate(w.tile);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
