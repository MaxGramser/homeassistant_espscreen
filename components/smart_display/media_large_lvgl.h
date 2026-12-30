// A player's cover tile grown large: the part of the tile renderer that draws media_large.h with LVGL.
//
// It belongs to runtime_tiles.h's translation unit: it is included there in its place and uses what stands before it
// there (the model, the widgets, the media card's keys and bar). ESPHome also includes every header of a component on
// its own (esphome.h): there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: where the parts go (media_large.h) and how the cover is painted (the app).
// What proves it: tests/test_media_large.cpp and the host render's round `medialarge`.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Whether this card is drawn so: a tile that shows its player's cover, on a glass that shades a picture under words, at
// least MIN_W_MM by MIN_H_MM. The player's state does not count: between two tracks, or without a cover, the same parts
// stand at the same corners of a plain card.
inline bool media_large_card(const Widgets &w, const Tile &t) {
  if (w.full || w.key || t.domain() != Domain::MEDIA_PLAYER || t.display != "cover" || t.row_span() < 2 ||
      !theme::shades())
    return false;
  const int card_w = content_width(w) + lv_obj_get_style_space_left(w.tile, LV_PART_MAIN) +
                     lv_obj_get_style_space_right(w.tile, LV_PART_MAIN);
  const int card_h = content_height(w) + lv_obj_get_style_space_top(w.tile, LV_PART_MAIN) +
                     lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN);
  return media_large::shown(card_w, card_h, ui::mm(media_large::MIN_W_MM), ui::mm(media_large::MIN_H_MM));
}

// The playback keys the tile's chosen controls have (tile_controls::keys_for), and whether it has the volume.
inline unsigned media_large_keys(const Tile &t, std::array<tile_controls::Key, 3> &keys) {
  return tile_controls::panel_available(t) && tile_controls::panel_kind(t) == "playback"
             ? tile_controls::keys_for(t, keys, esphome::millis())
             : 0;
}

inline bool media_large_volume(const Tile &t) {
  using namespace tile_controls;
  return panel_available(t) && (media_volume_selected(t) || media_volume_steps(t) || panel_kind(t) == "volume") &&
         !media_off(t) && (t.supported & (feature::MEDIA_VOLUME_SET | feature::MEDIA_VOLUME_STEP));
}

inline void media_large_key_event(lv_event_t *e) {
  const unsigned code = (uintptr_t) lv_event_get_user_data(e), slot = code / 16, n = code % 16;
  if (slot >= widgets.size() || n > 2) return;
  auto &w = widgets[slot];
  if (!enabled || !fresh() || w.index >= model.count || w.drawn != Drawn::MEDIA_LARGE ||
      lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_DISABLED))
    return;
  auto &t = model.tiles[w.index];
  std::array<tile_controls::Key, 3> keys;
  if (n >= media_large_keys(t, keys)) return;
  const uint32_t now = esphome::millis();
  if (!(tile_controls::wanted(t, keys[n].command, keys[n].arg).valid
            ? allowed_wish(now, 400 + slot * 16 + n, "control " + std::to_string(slot))
            : allowed(now, 400 + slot * 16 + n, "control " + std::to_string(slot))))
    return;
  if (!t.available() || keys[n].disabled || t.waiting(now)) return;
  key_press(t, keys[n].command, keys[n].arg);
}

// The colours: light words and a white play key over the cover; the card's own while no cover is there.
inline void media_large_style(Widgets &w, const Tile &t) {
  const bool photo = card_art(t) && w.picture && !lv_obj_has_flag(w.picture, LV_OBJ_FLAG_HIDDEN);
  const auto ink = theme::color(photo ? theme::CAMERA_INK : theme::INK),
             muted = theme::color(photo ? theme::CAMERA_INK : theme::MUTED);
  set_color(w.title, LV_STYLE_TEXT_COLOR, ink);
  set_color(w.value, LV_STYLE_TEXT_COLOR, muted);
  set_color(w.icon, LV_STYLE_TEXT_COLOR, ink);
  set_number(w.circle, LV_STYLE_BG_OPA, LV_OPA_TRANSP);
  if (w.parts[media_part::TITLE]) set_color(w.parts[media_part::TITLE], LV_STYLE_TEXT_COLOR, ink);
  if (w.parts[media_part::ARTIST]) set_color(w.parts[media_part::ARTIST], LV_STYLE_TEXT_COLOR, muted);
  if (w.parts[media_part::BAR]) {
    set_color(w.parts[media_part::BAR], LV_STYLE_BG_COLOR, theme::color(photo ? theme::CAMERA_INK : theme::TRACK));
    set_number(w.parts[media_part::BAR], LV_STYLE_BG_OPA, photo ? LV_OPA_30 : LV_OPA_COVER);
  }
  if (w.parts[media_part::FILL])
    set_color(w.parts[media_part::FILL], LV_STYLE_BG_COLOR, theme::color(photo ? theme::CAMERA_INK : theme::ACCENT));
  auto key = [&](unsigned i, bool primary, bool disc) {
    auto *k = w.parts[i];
    if (!k) return;
    set_color(k, LV_STYLE_BG_COLOR,
              theme::color(primary ? (photo ? theme::CAMERA_INK : theme::ACCENT)
                                   : (photo ? theme::CAMERA_PAGE : theme::KEY)));
    set_color(k, LV_STYLE_BG_COLOR,
              theme::color(primary ? (photo ? theme::CAMERA_NOTE : theme::ACCENT_PRESSED)
                                   : (photo ? theme::CAMERA_TRACK : theme::KEY_PRESSED)),
              LV_STATE_PRESSED);
    set_number(k, LV_STYLE_BG_OPA, primary || !photo ? LV_OPA_COVER : disc ? LV_OPA_40 : LV_OPA_TRANSP);
    if (auto *icon = lv_obj_get_child(k, 0))
      set_color(icon, LV_STYLE_TEXT_COLOR,
                theme::color(primary ? (photo ? theme::CAMERA_PAGE : theme::ON_ACCENT)
                                     : (photo ? theme::CAMERA_INK : theme::INK)));
  };
  for (unsigned n = 0; n < 3; ++n) key(media_part::PREVIOUS + n, (int) n == w.hand_r, false);
  key(media_part::DOWN, false, true);
  key(media_part::UP, false, true);
}

// What the tile says: the track, else the player's state or second line, which then stands once.
struct MediaLargeWords {
  std::string title, line, artist;
};

inline MediaLargeWords media_large_words(const Widgets &w, const Tile &t, bool track) {
  const auto &x = t.extra();
  MediaLargeWords words;
  words.line = lv_label_get_text(w.value);
  if (track) words.title = x.media_title;
  if (words.title.empty()) {
    std::swap(words.title, words.line);
    return words;
  }
  words.artist = media_card::subtitle(x.media_artist, x.media_album);
  const auto &line = words.line;
  if (line == words.title || line.rfind(words.title + " ", 0) == 0 || line == tile_controls::media_state_text(t.state))
    words.line.clear();
  return words;
}

// The faces the tile is written in.
struct MediaLargeFaces {
  const lv_font_t *headline, *name, *icon;
  explicit MediaLargeFaces(const Widgets &w)
      : headline(room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font),
        name(control_font ? control_font : w.title_font),
        icon(mini_icon_font ? mini_icon_font : w.icon_font) {}
};

inline media_large::Metrics media_large_metrics(const Widgets &w, const MediaLargeFaces &faces, int width, int height) {
  media_large::Metrics m;
  m.width = width;
  m.height = height;
  m.margin = std::max(0, ui::mm(4) - (int) lv_obj_get_style_space_left(w.tile, LV_PART_MAIN));
  m.gap = ui::px(14);
  m.space = ui::mm(3);
  m.key = ui::px(66);
  m.play = ui::px(84);
  m.bar = ui::px(6);
  m.icon = lv_font_get_line_height(faces.icon);
  m.name_h = lv_font_get_line_height(faces.name);
  m.artist_h = lv_font_get_line_height(faces.headline);
  return m;
}

// The title in the board's largest text face that holds it in two lines, else the next one; one too long for the
// smallest ends in dots.
struct MediaLargeTitle {
  const lv_font_t *face;
  int lines = 1;
};

inline MediaLargeTitle media_large_title(const std::string &title, const lv_font_t *headline, int width) {
  MediaLargeTitle fits{headline};
  for (const auto *f :
       {static_cast<const lv_font_t *>(large_title_font), static_cast<const lv_font_t *>(watch_value_font), headline}) {
    if (!f || !face_covers(f, title)) continue;
    lv_point_t need;
    lv_text_get_size(&need, title.c_str(), f, 0, 0, width, LV_TEXT_FLAG_NONE);
    const int line_h = lv_font_get_line_height(f);
    fits = {f, std::max(1, std::min(2, ((int) need.y + line_h / 2) / line_h))};
    if (need.y <= 2 * line_h + line_h / 2) break;
  }
  return fits;
}

// The player: its icon, its name and its line, in the corner.
inline void media_large_head(Widgets &w, const MediaLargeFaces &faces, const media_large::Layout &l, bool line) {
  kit::place(w.circle, l.icon);
  set_font(w.icon, faces.icon);
  center_icon(w.icon);
  set_font(w.title, faces.name);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  kit::place(w.title, l.name);
  set_font(w.value, w.value_font);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  set_hidden(w.value, !line);
  kit::place(w.value, {l.line.x, l.line.y, l.line.w, std::max(1, l.line.h)});
}

// The track and who made it.
inline void media_large_track(Widgets &w, const Tile &t, const MediaLargeWords &words, const lv_font_t *face,
                              const lv_font_t *headline, const media_large::Layout &l) {
  auto *title =
      part_label(w, media_part::TITLE, face, l.title.x, l.title.y, l.title.w, LV_TEXT_ALIGN_LEFT, words.title);
  // The dots are worked out for the label's size at the moment the mode is set, so the height comes first.
  lv_obj_remove_flag(title, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_height(title, l.title.h);
  lv_obj_update_layout(title);
  lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
  set_hidden(title, words.title.empty());
  auto *by =
      part_label(w, media_part::ARTIST, headline, l.artist.x, l.artist.y, l.artist.w, LV_TEXT_ALIGN_LEFT, words.artist);
  marquee(by, true, tile_picture_marquee_ready(w, t));
  lv_obj_set_height(by, std::max(1, l.artist.h));
  set_hidden(by, words.artist.empty());
  media_fades(title, t);
  media_fades(by, t);
}

// The bar keeps its room whatever the player does, so nothing moves between two tracks; its fill runs on once a second
// (media_progress) while a track with a length plays.
inline void media_large_bar(Widgets &w, const Tile &t, bool track, const ui::Rect &bar) {
  if (!t.available() || (fresh() && media_off(t))) return;
  const auto &x = t.extra();
  auto part = [&](int which, const ui::Rect &at, theme::Role role) {
    w.parts[which] = media_box(w.extra, w.parts[which], at, theme::hex(role), LV_RADIUS_CIRCLE);
    return w.parts[which];
  };
  w.media_bar_w = bar.w;
  set_hidden(part(media_part::BAR, bar, theme::TRACK), false);
  const bool timed = track && x.media_duration;
  const int p = timed ? std::max(0, media_card::progress(x.media_position, x.media_position_at, now_epoch(),
                                                         media_card::playing(t.state), x.media_duration))
                      : 0;
  set_hidden(part(media_part::FILL, {bar.x, bar.y, std::max(bar.h, bar.w * p / 1000), bar.h}, theme::ACCENT), !timed);
}

// The playback keys, and the volume's where the player has one.
inline void media_large_controls(Widgets &w, const Tile &t, const std::array<tile_controls::Key, 3> &keys,
                                 const media_large::Metrics &m, const media_large::Layout &l, bool usable) {
  const size_t slot = &w - widgets.data();
  for (int n = 0; n < m.keys; ++n) {
    auto *&key = w.parts[media_part::PREVIOUS + n];
    key = media_key(w.extra, key,
                    {.at = l.keys[n],
                     .icon = keys[n].icon,
                     .font = w.icon_font,
                     .tone = n == m.primary ? kit::ACCENT : kit::RIMLESS,
                     .enabled = usable && !keys[n].disabled,
                     .on_tap = media_large_key_event,
                     .user = (void *) (uintptr_t) (slot * 16 + n)});
    lv_obj_remove_flag(key, LV_OBJ_FLAG_HIDDEN);
  }
  if (!m.volume) return;
  using namespace tile_controls;
  const bool step = usable && (!t.muted || (t.supported & feature::MEDIA_VOLUME_MUTE) ||
                               (t.supported & (feature::MEDIA_VOLUME_SET | feature::MEDIA_VOLUME_STEP)));
  auto *&down = w.parts[media_part::DOWN], *&up = w.parts[media_part::UP];
  media_volume_keys(w.extra, down, up, l.minus, l.plus, t, step, false, w.icon_font);
  lv_obj_remove_flag(down, LV_OBJ_FLAG_HIDDEN);
  lv_obj_remove_flag(up, LV_OBJ_FLAG_HIDDEN);
}

// Its parts are named in media_part, the places the media card over a page has them, so media_volume_event finds its
// tile.
inline void render_media_large(Widgets &w, const Tile &t, int width, int height) {
  hide_panel(w);
  begin_extra(w, Drawn::MEDIA_LARGE, width, height);
  for (auto *part : w.parts)
    if (part) lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
  for (auto *o : {w.slider, w.unit}) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  const bool usable = fresh() && t.available(), track = usable && media_card::has_track(t.state);
  const auto words = media_large_words(w, t, track);
  const MediaLargeFaces faces(w);
  std::array<tile_controls::Key, 3> keys;
  auto m = media_large_metrics(w, faces, width, height);
  m.line_h = words.line.empty() ? 0 : lv_font_get_line_height(w.value_font);
  m.keys = media_large_keys(t, keys);
  for (int n = 0; n < m.keys; ++n)
    if (keys[n].command == tile_controls::MEDIA_PLAY_PAUSE || m.keys == 1) m.primary = n;
  m.volume = media_large_volume(t);
  w.hand_r = m.primary;
  const auto title = media_large_title(words.title, faces.headline, media_large::layout(m, 1, true).words_w);
  m.title_h = lv_font_get_line_height(title.face);
  const auto l = media_large::layout(m, title.lines, !words.artist.empty());
  media_large_head(w, faces, l, !words.line.empty());
  media_large_track(w, t, words, title.face, faces.headline, l);
  media_large_bar(w, t, track, l.bar);
  media_large_controls(w, t, keys, m, l, usable);
  tile_picture_place(w, t, 0, 0, 0);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
