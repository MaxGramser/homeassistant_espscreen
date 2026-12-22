// What the screensaver shows: the app's latest choice, the one on the glass, and the objects it stands in.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how it is drawn (saver_lvgl.h).
// What proves it: tests/test_saver_view.cpp, tests/test_screen_saver.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What ESP Screen Manager says the screensaver shows (op "saver", screen_saver.py): "media", "photos" (app 0.4.89, a
// folder of Home Assistant's media; `entity` is screen_saver.PHOTOS_ENTITY, `picture` the photo's mark), "camera",
// "clock", "plugin" (a plugin's step of its own, plugin API 0.14) or "" for none, with the player's or camera's name
// and, for a player, its title, artist and album, its picture's mark and the cover's colour (the picture is made again
// when either changes). Where the track is, is no part of it. The clock's face (module clock_faces, app `cf`): the
// digital clock every screen has, or Glass, Classic or Bauhaus on a screen with the module. Its numerals (Glass: 0, 4
// or 12), its seconds hand, and its look: dark, light or the screen's. Its minute hand (app `m`): without it a face
// with hands shows its hour hand alone and stands for a step of ten minutes (still_glass.h, clock_minute), so it has no
// seconds hand either. The clock in numbers keeps its minutes.
struct SaverFace {
  // LIBRARY (firmware 0.60.0+): a face of the library the clock tile shares (`library`, the module's Face).
  // SKY (module scene_tiles): the digital clock on the weather outside, as a weather tile's sky.
  enum Kind : uint8_t { DIGITAL, GLASS, CLASSIC, BAUHAUS, LIBRARY, SKY };
  enum Look : uint8_t { DARK, LIGHT, FOLLOW };
  uint8_t kind = DIGITAL, numerals = 4, look = DARK, library = 255;
  bool seconds = true, minute_hand = true;
  // Today's sunrise and sunset ("HH:MM"), for the sun face of the library and for a sky.
  std::string rise, set;
  bool alone = false;  // a sky without its clock: nothing stands on it
  std::string sky;     // Home Assistant's word for the weather, and what is measured beside it
#ifdef SD_MOD_SCENE_TILES
  weather_mood::Air air;
#endif
  // Whether this face is drawn for the step of ten minutes instead of the minute: a face with hands and without its
  // minute hand. The library's faces show the minute.
  bool hour_alone() const { return (kind == GLASS || kind == CLASSIC || kind == BAUHAUS) && !minute_hand; }
  // The minute of the day the face is drawn for, and so when it is drawn again.
  int drawn_for(int minute_of_day) const { return still_glass::clock_drawn_for(minute_of_day, !hour_alone()); }
  bool operator==(const SaverFace &o) const {
    return kind == o.kind && numerals == o.numerals && look == o.look && seconds == o.seconds &&
           minute_hand == o.minute_hand && library == o.library && rise == o.rise && set == o.set && alone == o.alone &&
           sky == o.sky
#ifdef SD_MOD_SCENE_TILES
           && air == o.air
#endif
        ;
  }
};

// A face's minute hand where the app does not say (an app before the option): none on a glass where nothing moves,
// which is drawn again for every minute it shows, and one on every other glass.
inline bool saver_minute_hand_default() { return !screen_motion::still(); }
// The photos step's picture on the wire (screen_saver.PHOTOS_ENTITY): no entity of Home Assistant's, the step itself.
inline constexpr char SAVER_PHOTOS[] = "saver.photos";
struct SaverChoice {
  std::string kind, entity, name, title, artist, album, picture, ground;
  SaverFace face;
  std::string weather;  // the clock's outside temperature, ready to draw (firmware 0.31.0+, app 0.4.52)
  // The clock's row of entities, the temperature first (firmware 0.50.0+, app 0.4.81): an icon and a text each.
  std::vector<header_bar::Item> row;
  // A player's keys (firmware 0.33.0+, app 0.4.55): whether it plays or is paused, and what Home Assistant says it can
  // do.
  std::string state;
  uint32_t features = 0;
  bool muted = false;
  // A plugin's face of this step or a plugin's own step (plugin API 0.14, app `pf`): its key (plugin:<plugin>.<saver>),
  // and its options and what it draws from as the app sent them ({"o": ..., "x": ...}), handed to the plugin as they
  // are.
  std::string plugin;
  roomy::Text plugin_data;
  // Its options alone (`pf.o`): other options make the plugin's saver anew, as a tile's do (docs/PLUGINS.md).
  roomy::Text plugin_options;
  // The photos step's photo moves slowly (app `x.mv`, picture_motion.h).
  bool motion = false;
  // The photos come from the album on the SD card (app `x.sd`, card_album.h): the screen walks it by itself.
  card_album::Choice card;
  bool operator==(const SaverChoice &o) const {
    return kind == o.kind && entity == o.entity && name == o.name && title == o.title && artist == o.artist &&
           album == o.album && picture == o.picture && ground == o.ground && weather == o.weather && row == o.row &&
           state == o.state && features == o.features && muted == o.muted && face == o.face && plugin == o.plugin &&
           plugin_data == o.plugin_data && motion == o.motion && card == o.card;
  }
};

SD_GLOBAL SaverChoice saver_next, saver_now;  // the app's latest word, and what the glass shows
inline lv_obj_t *saver_root = nullptr;        // the clock
// The words over the screensaver's picture (firmware 0.32.0+): drawn again with the next track's picture, and
// `saver_words_due` until it has come.
inline lv_obj_t *saver_first = nullptr, *saver_second = nullptr;
inline lv_obj_t *saver_band = nullptr;  // on paper: the black the words and keys stand on (saver_words)
inline bool saver_words_due = false;
// A player's keys over its cover (firmware 0.33.0+): volume up, volume down, play or pause. They take their own tap, so
// the screen stays in standby; a touch anywhere else wakes it. What a key changes shows at once and is squared with
// Home Assistant's word as every control's (saver_wish, docs/OPTIMISTIC.md).
inline std::array<lv_obj_t *, 3> saver_keys{};
inline void saver_keys_draw();
// A next track that came while a picture was on its way (firmware 0.32.0+): followed once that load has ended, so the
// online_image never gets a second link in the middle of a download and the one that lands is the one asked for.
inline bool saver_follow_due = false;
inline void saver_follow_pending();
inline void card_photos_end();     // card_photos_lvgl.h
inline bool saver_camera = false;  // the camera's full view on the glass is the screensaver's (a camera or a cover)
// The full view is the backdrop of a plugin's face (plugin API 0.14, `backdrop: true`): the picture alone, no words, no
// keys.
inline bool saver_bare = false;
inline void saver_words();
inline bool saver_woke = false;  // the last wake took the screensaver away: that touch does nothing else
inline void saver_tick(uint32_t now);
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
