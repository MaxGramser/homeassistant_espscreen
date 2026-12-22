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
  return panel_available(t) && (media_volume_selected(t) || panel_kind(t) == "volume") && !media_off(t) &&
         (t.supported & (feature::MEDIA_VOLUME_SET | feature::MEDIA_VOLUME_STEP));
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
  // Play or pause is a wish; the track keys are not (control_event).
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

// Parts: 0 title, 1 artist, 4 the bar's track, 5 its fill, 8-10 the playback keys, 11 volume down, 13 volume up (the
// places the media card over a page has them, so media_volume_event finds its tile).
inline void render_media_large(Widgets &w, const Tile &t, int width, int height) {
  using namespace tile_controls;
  hide_panel(w);
  begin_extra(w, Drawn::MEDIA_LARGE, width, height);
  for (auto *part : w.parts)
    if (part) lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
  for (auto *o : {w.slider, w.unit}) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  const auto &x = t.extra();
  const bool usable = fresh() && t.available(), track = usable && media_card::has_track(t.state);
  // What the card says: the track, else the player's state or second line, which then stands once.
  std::string line = lv_label_get_text(w.value), title = track ? x.media_title : std::string();
  if (title.empty()) {
    title = line;
    line.clear();
  } else if (line == title || line.rfind(title + " ", 0) == 0 || line == media_state_text(t.state)) line.clear();
  const std::string artist =
      track && !x.media_title.empty() ? media_card::subtitle(x.media_artist, x.media_album) : std::string();
  const lv_font_t *headline = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
  const lv_font_t *name_font = control_font ? control_font : w.title_font, *key_font = w.icon_font,
                  *icon_font = mini_icon_font ? mini_icon_font : w.icon_font;
  std::array<Key, 3> keys;
  media_large::Metrics m;
  m.width = width;
  m.height = height;
  m.margin = std::max(0, ui::mm(4) - (int) lv_obj_get_style_space_left(w.tile, LV_PART_MAIN));
  m.gap = ui::px(14);
  m.space = ui::mm(3);
  m.key = ui::px(66);
  m.play = ui::px(84);
  m.bar = ui::px(6);
  m.icon = lv_font_get_line_height(icon_font);
  m.name_h = lv_font_get_line_height(name_font);
  m.line_h = line.empty() ? 0 : lv_font_get_line_height(w.value_font);
  m.artist_h = lv_font_get_line_height(headline);
  m.keys = media_large_keys(t, keys);
  for (int n = 0; n < m.keys; ++n)
    if (keys[n].command == MEDIA_PLAY_PAUSE || m.keys == 1) m.primary = n;
  m.volume = media_large_volume(t);
  w.hand_r = m.primary;
  // The title in the board's largest text face that holds it in two lines, else the next one; one too long for the
  // smallest ends in dots.
  const lv_font_t *faces[] = {large_title_font, watch_value_font, headline};
  const int words_w = media_large::layout(m, 1, true).words_w;
  const lv_font_t *face = headline;
  int lines = 1;
  for (const auto *f : faces) {
    if (!f || !face_covers(f, title)) continue;
    lv_point_t need;
    lv_text_get_size(&need, title.c_str(), f, 0, 0, words_w, LV_TEXT_FLAG_NONE);
    const int line_h = lv_font_get_line_height(f);
    lines = std::max(1, std::min(2, ((int) need.y + line_h / 2) / line_h));
    face = f;
    if (need.y <= 2 * line_h + line_h / 2) break;
  }
  m.title_h = lv_font_get_line_height(face);
  const auto l = media_large::layout(m, lines, !artist.empty());
  kit::place(w.circle, l.icon);
  set_font(w.icon, icon_font);
  center_icon(w.icon);
  set_font(w.title, name_font);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  kit::place(w.title, l.name);
  set_font(w.value, w.value_font);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  set_hidden(w.value, line.empty());
  kit::place(w.value, {l.line.x, l.line.y, l.line.w, std::max(1, l.line.h)});
  auto *words = part_label(w, media_part::TITLE, face, l.title.x, l.title.y, l.title.w, LV_TEXT_ALIGN_LEFT, title);
  // The dots are worked out for the label's size at the moment the mode is set, so the height comes first.
  lv_obj_remove_flag(words, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_height(words, l.title.h);
  lv_obj_update_layout(words);
  lv_label_set_long_mode(words, LV_LABEL_LONG_DOT);
  set_hidden(words, title.empty());
  auto *by =
      part_label(w, media_part::ARTIST, headline, l.artist.x, l.artist.y, l.artist.w, LV_TEXT_ALIGN_LEFT, artist);
  marquee(by, true, tile_picture_marquee_ready(w, t));
  lv_obj_set_height(by, std::max(1, l.artist.h));
  set_hidden(by, artist.empty());
  // The bar keeps its room whatever the player does, so nothing moves between two tracks; its fill runs on once a
  // second (media_progress) while a track with a length plays.
  if (!(usable && media_off(t)) && t.available()) {
    w.media_bar_w = l.bar.w;
    w.parts[media_part::BAR] =
        media_box(w.extra, w.parts[media_part::BAR], l.bar, theme::hex(theme::TRACK), LV_RADIUS_CIRCLE);
    lv_obj_remove_flag(w.parts[media_part::BAR], LV_OBJ_FLAG_HIDDEN);
    const bool timed = track && x.media_duration;
    const int p = timed ? std::max(0, media_card::progress(x.media_position, x.media_position_at, now_epoch(),
                                                           media_card::playing(t.state), x.media_duration))
                        : 0;
    auto fill = l.bar;
    fill.w = std::max(l.bar.h, l.bar.w * p / 1000);
    w.parts[media_part::FILL] =
        media_box(w.extra, w.parts[media_part::FILL], fill, theme::hex(theme::ACCENT), LV_RADIUS_CIRCLE);
    set_hidden(w.parts[media_part::FILL], !timed);
  }
  const size_t slot = &w - widgets.data();
  for (int n = 0; n < m.keys; ++n) {
    w.parts[media_part::PREVIOUS + n] = media_key(w.extra, w.parts[media_part::PREVIOUS + n],
                                                  {.at = l.keys[n],
                                                   .icon = keys[n].icon,
                                                   .font = key_font,
                                                   .tone = n == m.primary ? kit::ACCENT : kit::RIMLESS,
                                                   .enabled = usable && !keys[n].disabled,
                                                   .on_tap = media_large_key_event,
                                                   .user = (void *) (uintptr_t) (slot * 16 + n)});
    lv_obj_remove_flag(w.parts[media_part::PREVIOUS + n], LV_OBJ_FLAG_HIDDEN);
  }
  if (m.volume) {
    const bool step = usable && (!t.muted || (t.supported & feature::MEDIA_VOLUME_MUTE) ||
                                 (t.supported & (feature::MEDIA_VOLUME_SET | feature::MEDIA_VOLUME_STEP)));
    media_volume_keys(w.extra, w.parts[media_part::DOWN], w.parts[media_part::UP], l.minus, l.plus, t, step, false,
                      key_font);
    lv_obj_remove_flag(w.parts[media_part::DOWN], LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(w.parts[media_part::UP], LV_OBJ_FLAG_HIDDEN);
  }
  tile_picture_place(w, t, 0, 0, 0);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
