// A player that takes the whole page: the part of the tile renderer that draws media_show.h with LVGL.
//
// The cover lies on the takeover's backdrop (the module takeover), behind everything of the page: one picture the app
// painted for exactly this glass, so a page turn and a second that passes cost no more than on any page. Its words and
// keys lie on the card, whose tap and hold go on as on every card.
//
// It belongs to runtime_tiles.h's translation unit: it is included there in its place and uses what stands before it
// there (the model, the widgets, the media card's keys and bar). ESPHome also includes every header of a component on
// its own (esphome.h): there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: where the parts go (media_show.h), how the cover is painted (the app) and how the bars stand
// on it (the module takeover). Its cover comes in media_show_picture_lvgl.h, which stands behind the picture store.
// What proves it: tests/test_media_show.cpp, web/wasm/test_media_show.mjs.
#ifdef RUNTIME_TILES_PARTS
#ifdef SD_MOD_TAKEOVER
namespace runtime_tiles {
namespace media_show_view {
using media_show::Shape;
constexpr int DUSK_PARTS = 4;

// What the face keeps with its card: the backdrop, what lies on it, and the finger's keys.
struct Show : FaceState {
  lv_obj_t *room = nullptr, *image = nullptr, *seam = nullptr, *line = nullptr, *played = nullptr;
  std::array<lv_obj_t *, DUSK_PARTS> dusk{};
  std::array<lv_obj_t *, media_show::RINGS> rings{};
  media_show::Layout l;
  uint32_t ground = 0;              // what the cover went over into, or the player's own dark
  uint32_t touched = 0;             // when a finger last asked for the keys; 0: they are away
  float volume = NAN;               // what it was at the last drawing, and when that changed
  uint32_t volume_at = 0;
  bool pictured = false;            // a cover is on it: this track's, or the one before until its own comes
  std::string cover;                // the cover that was asked for, and how many seconds on the glass it stayed away
  int waited = 0;
  ~Show() override { ::takeover::drop(room); }
};

// Now as a mark of when, where 0 is never.
inline uint32_t mark(uint32_t now) { return now ? now : 1; }

inline Show *show_of(const Widgets &w) { return state_of<Show>(w, Drawn::MEDIA_SHOW); }
inline lv_obj_t *backdrop(const Widgets &w) { return show_of(w) ? show_of(w)->room : nullptr; }
inline uint32_t ground(const Widgets &w) { return show_of(w) ? show_of(w)->ground : theme::hex(theme::MEDIA_GROUND); }
inline lv_obj_t *picture(const Widgets &w) { return show_of(w) ? show_of(w)->image : nullptr; }

// ---- What lies on the backdrop beside it ----
// A box that goes from clear to `colour`, from `from` to `to` strength.
inline void fade_box(lv_obj_t *box, const ui::Rect &at, uint32_t colour, lv_grad_dir_t way, lv_opa_t from, lv_opa_t to) {
  kit::place(box, at);
  set_color(box, LV_STYLE_BG_COLOR, theme::rgb(colour));
  set_color(box, LV_STYLE_BG_GRAD_COLOR, theme::rgb(colour));
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_grad_dir(box, way, 0);
  lv_obj_set_style_bg_main_opa(box, from, 0);
  lv_obj_set_style_bg_grad_opa(box, to, 0);
}

inline Show &stage(Widgets &w) {
  Show &s = state_on<Show>(w);
  if (s.room) return s;
  s.room = ::takeover::make();
#if LV_USE_IMAGE
  s.image = lv_image_create(s.room);
  lv_obj_add_flag(s.image, LV_OBJ_FLAG_HIDDEN);
#endif
  for (auto *&ring : s.rings) ring = kit::room(s.room);
  s.seam = kit::room(s.room);
  for (auto *&band : s.dusk) band = kit::room(s.room);
  s.line = kit::room(s.room);
  s.played = kit::room(s.room);
  return s;
}

// The seam between a cover and its ground, and the dark behind keys that lie over one: an ease in straight pieces, as
// the dusk under a bar is (module_takeover.h).
inline void lay_shades(Show &s, int height) {
  const auto &l = s.l;
  const int soft = ui::mm(3);
  const bool beside = s.pictured && l.shape == Shape::SIDE, under = s.pictured && l.shape == Shape::FOOT;
  if (beside)
    fade_box(s.seam, {l.picture.w - soft, 0, soft, l.picture.h}, s.ground, LV_GRAD_DIR_HOR, LV_OPA_TRANSP, LV_OPA_COVER);
  if (under)
    fade_box(s.seam, {0, l.picture.h - soft, l.picture.w, soft}, s.ground, LV_GRAD_DIR_VER, LV_OPA_TRANSP, LV_OPA_COVER);
  set_hidden(s.seam, !beside && !under);
  constexpr lv_opa_t EASE[DUSK_PARTS + 1] = {0, 46, 138, 222, 230};
  const bool dusk = s.pictured && l.dusk > 0;
  const int step = std::max(1, (l.title.y + ui::mm(2) - l.dusk) / (DUSK_PARTS - 1));
  for (int n = 0; n < DUSK_PARTS; ++n) {
    const int y = l.dusk + n * step;
    if (dusk)
      fade_box(s.dusk[n], {0, y, l.picture.w, n + 1 < DUSK_PARTS ? step : std::max(1, height - y)}, s.ground,
               LV_GRAD_DIR_VER, EASE[n], EASE[n + 1]);
    set_hidden(s.dusk[n], !dusk);
  }
}

// ---- One drawing of it ----
struct Stage {
  Widgets &w;
  const Tile &t;
  Show &s;
  int x, y;  // the card's content on the glass: what is placed on the glass's own pixels lies this much further there
  bool usable, track, playing, live, keys;
  uint32_t ink, soft, tint;
  MediaLargeFaces faces;

  ui::Rect on_card(ui::Rect r) const {
    r.x -= x;
    r.y -= y;
    return r;
  }
  bool can(uint32_t bit) const { return usable && (!t.supported || (t.supported & bit)); }
  bool off() const { return usable && media_off(t); }
};

inline bool takes_volume(const Tile &t) {
  using namespace tile_controls;
  return std::isfinite(t.volume) && !media_off(t) &&
         (t.supported & (feature::MEDIA_VOLUME_SET | feature::MEDIA_VOLUME_STEP));
}

// What stands under the title: the volume a moment after it changed, else who made the track, or the player's state.
inline std::string second_line(const Stage &p) {
  const auto &x = p.t.extra();
  if (p.s.volume_at)
    return p.t.muted ? std::string(tr(txt::media_muted)) : screen_text::percent((int) std::lround(p.t.volume * 100));
  if (p.track && !x.media_title.empty()) return media_card::subtitle(x.media_artist, x.media_album);
  const std::string says = media_card::idle_text(p.usable ? p.t.state : "unavailable");
  return p.track && !x.media_source.empty() ? says + " · " + x.media_source : says;
}

// The title in the board's large face where it fits in its lines (one over a cover, two beside or under it) and leaves the
// rest its room, else in the headline's in two, which ends in dots. `m` takes its height.
inline MediaLargeTitle title_face(const std::string &title, const lv_font_t *headline, media_show::Metrics &m) {
  const int width = media_show::words_w(m), lines = media_show::shape(m.width, m.height) == Shape::GLASS ? 1 : 2;
  for (const auto *f : {static_cast<const lv_font_t *>(large_title_font), headline}) {
    if (!f || !face_covers(f, title)) continue;
    lv_point_t need;
    lv_text_get_size(&need, title.c_str(), f, 0, 0, width, LV_TEXT_FLAG_NONE);
    const int high = lv_font_get_line_height(f), took = std::max(1, ((int) need.y + high / 2) / high);
    m.title_h = std::min(2, took) * high;
    if (f == headline || (took <= lines && media_show::title_fits(m))) return {f, std::min(2, took)};
  }
  m.title_h = lv_font_get_line_height(headline);
  return {headline, 1};
}

inline lv_obj_t *words(const Stage &p, unsigned part, const lv_font_t *font, const ui::Rect &at, uint32_t colour,
                       const std::string &text, lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  const ui::Rect r = p.on_card(at);
  auto *made = part_label(p.w, part, font, r.x, r.y, r.w, align, text);
  // The dots are worked out for the label's size at the moment the mode is set, so the height comes first.
  lv_obj_set_height(made, r.h);
  lv_obj_update_layout(made);
  lv_label_set_long_mode(made, LV_LABEL_LONG_DOT);
  set_color(made, LV_STYLE_TEXT_COLOR, theme::rgb(colour));
  set_hidden(made, text.empty());
  return made;
}

// One of the three playback keys: the main one a light disc with a dark glyph, the others their glyph alone.
inline void key(const Stage &p, unsigned n, const ui::Rect &at, const char *icon, bool enabled) {
  auto *&made = p.w.parts[media_part::PREVIOUS + n];
  const bool primary = n == 1;
  const lv_font_t *font = primary ? key_icon_face(at.w, at.h, icon) : p.w.icon_font;
  made = media_key(p.w.extra, made,
                   {.at = p.on_card(at),
                    .icon = icon,
                    .font = font,
                    .tone = primary ? kit::ACCENT : kit::RIMLESS,
                    .enabled = enabled,
                    .on_tap = media_tile_key_event,
                    .user = (void *) (uintptr_t) ((&p.w - widgets.data()) * 16 + n)});
  media_dark_key(made, primary, !primary, p.s.ground, primary ? theme::mix(p.s.ground, 0, 178) : p.ink);
  if (primary) {
    set_color(made, LV_STYLE_BG_COLOR, theme::rgb(p.tint));
    set_color(made, LV_STYLE_BG_COLOR, theme::rgb(theme::mix(p.tint, p.s.ground, 200)), LV_STATE_PRESSED);
  }
  set_hidden(made, false);
}

inline void draw_keys(const Stage &p) {
  using namespace tile_controls;
  const auto &l = p.s.l;
  if (p.off()) {
    if (p.can(feature::MEDIA_TURN_ON)) key(p, 1, l.play, glyph::STANDBY, true);
    return;
  }
  key(p, 1, l.play, p.playing ? glyph::PAUSE : glyph::PLAY, p.can(feature::MEDIA_PLAY | feature::MEDIA_PAUSE));
  if (!p.keys) return;
  // A key the player does not have is not there: a radio has no next track.
  if (p.can(feature::MEDIA_PREVIOUS)) key(p, 0, l.previous, glyph::PREVIOUS, true);
  if (p.can(feature::MEDIA_NEXT)) key(p, 2, l.next, glyph::NEXT, true);
  if (l.minus.w <= 0) return;
  auto *&down = p.w.parts[media_part::DOWN], *&up = p.w.parts[media_part::UP];
  media_volume_keys(p.w.extra, down, up, p.on_card(l.minus), p.on_card(l.plus), p.t, p.usable, false, p.faces.icon);
  for (auto *each : {down, up}) {
    media_dark_key(each, false, true, p.s.ground, p.soft);
    set_hidden(each, false);
  }
}

// How far the track is: the bar with its times between the words and the keys, or at rest one line along the foot of
// the glass. A stream has neither and says that it is live.
inline void draw_progress(const Stage &p) {
  Widgets &w = p.w;
  const auto &x = p.t.extra();
  const auto &l = p.s.l;
  const bool timed = p.track && x.media_duration, line = timed && !p.keys;
  const int part = timed ? std::max(0, media_card::progress(x.media_position, x.media_position_at, now_epoch(),
                                                            p.playing, x.media_duration))
                         : 0;
  const auto fill = [&](const ui::Rect &r) { return ui::Rect{r.x, r.y, std::max(r.h, r.w * part / 1000), r.h}; };
  w.media_bar_w = line ? l.line.w : l.bar.w;
  if (line) {
    media_box(p.s.room, p.s.line, l.line, p.ink, 0);
    set_number(p.s.line, LV_STYLE_BG_OPA, LV_OPA_20);
    media_box(p.s.room, p.s.played, fill(l.line), p.tint, 0);
    set_number(p.s.played, LV_STYLE_BG_OPA, LV_OPA_COVER);
  }
  set_hidden(p.s.line, !line);
  set_hidden(p.s.played, !line);
  if (!p.keys) return;
  if (timed) {
    auto *&bar = w.parts[media_part::BAR], *&played = w.parts[media_part::FILL];
    bar = media_box(w.extra, bar, p.on_card(l.bar), p.ink, LV_RADIUS_CIRCLE);
    set_number(bar, LV_STYLE_BG_OPA, LV_OPA_30);
    played = media_box(w.extra, played, p.on_card(fill(l.bar)), p.tint, LV_RADIUS_CIRCLE);
    set_hidden(bar, false);
    set_hidden(played, false);
    const lv_font_t *small = small_font ? small_font : w.title_font;
    words(p, media_part::ELAPSED, small, l.elapsed, p.soft,
          media_card::clock_text(media_card::elapsed_seconds(x.media_position, x.media_position_at, now_epoch(),
                                                             p.playing, x.media_duration)));
    words(p, media_part::TOTAL, small, l.total, p.soft, media_card::clock_text(x.media_duration), LV_TEXT_ALIGN_RIGHT);
  } else if (p.live) {
    // A red point and the word.
    const int dot = std::max(6, ui::mm(1) + 1);
    auto *&mark = w.parts[media_part::ART];
    mark = media_box(w.extra, mark, p.on_card({l.elapsed.x, l.elapsed.y + (l.elapsed.h - dot) / 2, dot, dot}),
                     theme::ha::RED, LV_RADIUS_CIRCLE);
    set_hidden(mark, false);
    words(p, media_part::ELAPSED, small_font ? small_font : w.title_font,
          {l.elapsed.x + 2 * dot, l.elapsed.y, l.bar.right() - l.elapsed.x, l.elapsed.h}, p.ink, tr(txt::camera_live));
  }
}

// Where no cover is: the player's icon in its discs, in a colour of what plays, or grey while nothing does.
inline void draw_bare(const Stage &p, media_show::Scene scene, int glass_w, int glass_h) {
  using media_show::Scene;
  const bool shown = scene == Scene::BARE || scene == Scene::IDLE;
  for (int n = 0; n < media_show::RINGS; ++n) {
    if (shown)
      media_box(p.s.room, p.s.rings[n], media_show::ring(glass_w, glass_h, n), media_show::ring_colour(p.s.ground, n),
                LV_RADIUS_CIRCLE);
    if (shown) set_number(p.s.rings[n], LV_STYLE_BG_OPA, LV_OPA_COVER);
    set_hidden(p.s.rings[n], !shown);
  }
  if (!shown) return;
  auto *&icon = p.w.parts[media_part::GLYPH];
  const std::string glyph = icon_for(p.t);
  const lv_font_t *large = large_icon_face(glyph), *font = large ? large : p.w.icon_font;
  const auto ring = media_show::ring(glass_w, glass_h, media_show::RINGS - 1);
  const int high = lv_font_get_line_height(font);
  const ui::Rect at = p.on_card({ring.x, ring.y + (ring.h - high) / 2, ring.w, high});
  icon = part_label(p.w, media_part::GLYPH, font, at.x, at.y, at.w, LV_TEXT_ALIGN_CENTER, glyph);
  set_color(icon, LV_STYLE_TEXT_COLOR, theme::rgb(scene == Scene::BARE ? p.tint : p.soft));
  set_hidden(icon, false);
}

inline media_show::Metrics metrics(const Stage &p, int glass_w, int glass_h, int width, int height) {
  media_show::Metrics m;
  m.width = glass_w;
  m.height = glass_h;
  m.left = p.x;
  m.right = p.x + width;
  m.top = p.y;
  m.foot = p.y + height;
  m.gap = ui::mm(2);
  m.key = ui::mm(8);
  m.play = ui::mm(ui::large_glass() ? 14 : 12);
  m.disc = ui::mm(10);
  m.bar = std::max(4, ui::mm(1) * 4 / 5);
  m.artist_h = second_line(p).empty() ? 0 : lv_font_get_line_height(p.faces.name);
  const lv_font_t *small = small_font ? small_font : p.w.title_font;
  m.time_h = p.track && (p.live || p.t.extra().media_duration) ? lv_font_get_line_height(small) : 0;
  lv_point_t need;
  const std::string longest = media_card::clock_text(std::max<int>(600, p.t.extra().media_duration));
  lv_text_get_size(&need, longest.c_str(), small, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  m.time_w = need.x + 2;
  m.keys = p.keys;
  m.volume = takes_volume(p.t);
  return m;
}

// The keys stay a while after a finger, and the line says a volume that changed for a moment.
inline void follow_finger(Show &s, const Tile &t, uint32_t now) {
  if (std::isfinite(t.volume) && std::isfinite(s.volume) && s.volume != t.volume) {
    s.volume_at = mark(now);
    if (s.touched) s.touched = mark(now);
  }
  s.volume = t.volume;
  if (s.volume_at && now - s.volume_at >= media_show::VOLUME_MS) s.volume_at = 0;
  if (s.touched && now - s.touched >= media_show::KEYS_MS) s.touched = 0;
}

inline bool shows(const Tile &t) { return t.takeover && t.domain() == Domain::MEDIA_PLAYER; }

inline void render(Widgets &w, const Tile &t, int width, int height) {
  begin_extra(w, Drawn::MEDIA_SHOW, width, height);
  for (auto *part : w.parts)
    if (part) lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
  Show &s = stage(w);
  lv_area_t glass, own;
  lv_obj_update_layout(s.room);
  lv_obj_get_coords(s.room, &glass);
  lv_obj_get_content_coords(w.tile, &own);
  const int glass_w = lv_area_get_width(&glass), glass_h = lv_area_get_height(&glass);
  follow_finger(s, t, esphome::millis());
  const bool usable = fresh() && t.available(), track = usable && media_card::has_track(t.state);
  w.media_live = media_live(t);
  Stage p{.w = w,
          .t = t,
          .s = s,
          .x = own.x1 - glass.x1,
          .y = own.y1 - glass.y1,
          .usable = usable,
          .track = track,
          .playing = media_card::playing(t.state),
          .live = w.media_live,
          .keys = track && (s.touched || media_show::shape(glass_w, glass_h) != Shape::GLASS),
          .ink = media_ink(),
          .soft = 0,
          .tint = 0,
          .faces = MediaLargeFaces(w)};
  auto m = metrics(p, glass_w, glass_h, width, height);
  const std::string title = track && !t.extra().media_title.empty() ? t.extra().media_title
                            : t.name.empty()                       ? t.entity
                                                                   : t.name;
  const auto face = title_face(title, p.faces.headline, m);
  s.l = media_show::layout(m);
  if (s.cover != t.extra().media_picture) {
    s.cover = t.extra().media_picture;
    s.waited = 0;
  }
  picture_place(w, t);
  const auto scene = media_show::scene(s.pictured, track, t.media_show(), s.waited);
  if (scene == media_show::Scene::BARE) {
    const auto &x = t.extra();
    s.ground = media_show::bare_ground(!x.media_artist.empty() ? x.media_artist : title);
  } else if (scene == media_show::Scene::IDLE) {
    s.ground = theme::hex(theme::MEDIA_GROUND);
  }
  p.soft = media_soft(s.ground);
  p.tint = media_show::tint(s.ground);
  set_color(s.room, LV_STYLE_BG_COLOR, theme::rgb(s.ground));
  lay_shades(s, glass_h);
  draw_bare(p, scene, glass_w, glass_h);
  media_fades(words(p, media_part::TITLE, face.face, s.l.title, p.ink, title), t);
  media_fades(words(p, media_part::ARTIST, p.faces.name, s.l.artist, p.soft, second_line(p)), t);
  draw_progress(p);
  draw_keys(p);
  // On the glass, and the bars over it in the ink that reads there.
  ::takeover::look();
}

// ---- A finger, and a second that passes ----
// Over a cover that is the whole glass the first tap brings the keys; the next one beside them opens the player's card,
// as a tap does at once where the keys always stand.
inline bool tap(Widgets &w, const Tile &t) {
  Show *s = show_of(w);
  if (!s || s->touched || s->l.shape != Shape::GLASS || !fresh() || !media_card::has_track(t.state)) return false;
  s->touched = mark(esphome::millis());
  refresh_tile(w.index, redraw_log::TileWhy::finger);
  return true;
}

inline void key_tapped(Widgets &w) {
  if (Show *s = show_of(w); s && s->touched) s->touched = mark(esphome::millis());
}

inline void tick(Widgets &w, const Tile &t, bool second) {
  Show *s = show_of(w);
  if (!s || !w.extra || lv_obj_has_flag(w.extra, LV_OBJ_FLAG_HIDDEN)) return;
  if (second && media_card::has_track(t.state)) {
    const bool line = !lv_obj_has_flag(s->played, LV_OBJ_FLAG_HIDDEN);
    auto *fill = line ? s->played : w.parts[media_part::FILL];
    if (fill && !lv_obj_has_flag(fill, LV_OBJ_FLAG_HIDDEN))
      media_progress(t, fill, line ? nullptr : w.parts[media_part::ELAPSED], w.media_bar_w);
  }
  // A cover that stays away: counted while its page is on the glass, for only then is it asked for.
  const bool away = second && t.media_show() && s->waited < media_show::COVER_WAIT_S && !picture_of(w.art_key) &&
                    ++s->waited == media_show::COVER_WAIT_S;
  const uint32_t now = esphome::millis();
  if (away || (s->touched && now - s->touched >= media_show::KEYS_MS) ||
      (s->volume_at && now - s->volume_at >= media_show::VOLUME_MS) || media_live(t) != w.media_live)
    refresh_tile(w.index, redraw_log::TileWhy::picture);
}
}  // namespace media_show_view
}  // namespace runtime_tiles
#endif  // SD_MOD_TAKEOVER
#endif  // RUNTIME_TILES_PARTS
