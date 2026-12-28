#pragma once
// What happens in the house and is told to every screen or to this one: a call, a ring at the door, an alert, a sound,
// what the screensaver shows, a robot that drives. Each goes to the module that owns it; on a screen without that
// module the message is taken and nothing happens.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tests/test_calls.py,
// tests/test_doorbell.py and tests/test_screen_saver.py, which hold what the app sends.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

#ifdef SD_MOD_VACUUM_CARD
// A robot's place on its map while it drives (`at`: x and y in ten-thousandths of the picture, its shape, and how wide
// the robot is on it), a message of a few bytes beside its state: only its maps on the glass move
// (module_vacuum_floor.cpp).
OWN_STACK bool on_robot(Message &msg) {
  const std::string entity = string(msg["e"], 120);
  const auto at = msg["at"].as<JsonArray>();
  if (!valid_entity(entity) || at.size() < 3) return false;
  bool known = false, cleans = false;
  for (size_t i = 0; i < model.count; ++i)
    if (model.tiles[i].entity == entity) {
      known = true;
      cleans = model.tiles[i].state == "cleaning";
    }
  if (known) {
    vacuum_live::found(entity, at[0] | 0u, at[1] | 0u, std::max(100u, at[2] | 1000u), cleans, esphome::millis(),
                       at[3] | 0u);
    const auto grid = msg["w"].as<JsonArray>();
    if (grid.size() == 3 &&
        !vacuum_live::drove(entity, grid[0] | 0u, grid[1] | 0u, (grid[2] | 0u) != 0, string(msg["l"], 4000)))
      return false;
    vacuum_face::moved(entity);
    vacuum_card::moved(entity);
  }
  return msg.synced();
}
#endif

// A call between screens (module call, docs/CALLS.md): `s` out, ring, live, held or end; `k` its key, `n` the other
// screen's name, `i` its icon, `vd` video, `l` the stream of the other, `tk` where this screen sends its voice, `ds`
// the token this screen serves its own camera and voice under in a direct call (call_serve.h; `l` is then the other
// screen's own address and `tk` is absent), `pc` the other's camera is on, `w` why it ended, `vs` and `ec` the call's
// voice switching and echo cancelling (docs/CALLS.md, "Echo"; the state `set` brings only these), `zm` the other end is
// a Zoom meeting (docs/ZOOM.md), whose people come with the op `room`, `mu` what the call starts without (an automation
// made it), `rt` with a ring: the link of the ringtone chosen for this screen (docs/CALLS.md, "Ringtone").
OWN_STACK bool on_call(Message &msg) {
#ifdef SD_MOD_CALL
  if (string(msg["s"], 8) == "live") zoom_room::begin(string(msg["k"], 16), is_one(msg["zm"]));
  if (msg["mu"].is<unsigned>()) call::start_without(string(msg["k"], 16), msg["mu"].as<unsigned>());
  call::on_call(string(msg["s"], 8), string(msg["k"], 16), string(msg["n"], 60), string(msg["i"], 8), is_one(msg["vd"]),
                string(msg["l"], 200), string(msg["tk"], 200),
                !(msg["pc"].is<unsigned>() && msg["pc"].as<unsigned>() == 0), string(msg["w"], 16),
                msg["vs"].is<unsigned>() ? static_cast<int>(msg["vs"].as<unsigned>() == 1) : -1,
                msg["ec"].is<unsigned>() ? static_cast<int>(msg["ec"].as<unsigned>() == 1) : -1, string(msg["ds"], 32),
                string(msg["rt"], 200));
#endif
  return msg.taken();
}

// Who is in the Zoom meeting of call `k` (docs/ZOOM.md, "The panel"): `h` this screen is a host, `w` the view, `t` how
// many there are, `r` the rows {id, f flags, n name}, in parts as `contacts` is. Without a call, `nx` is what a tile
// for the next meeting says and `go` that there is one.
OWN_STACK bool on_room(Message &msg) {
#ifdef SD_MOD_CALL
  if (msg["nx"].is<const char *>()) {
    zoom_room::on_next(string(msg["nx"], 100), is_one(msg["go"]));
    return msg.taken();
  }
  std::string rows;
  serializeJson(msg["r"], rows);
  zoom_room::on_room(string(msg["k"], 16), is_one(msg["h"]), string(msg["w"], 8),
                     msg["t"].is<unsigned>() ? static_cast<int>(msg["t"].as<unsigned>()) : 0, rows,
                     msg["p"].is<unsigned>() && msg["p"].as<unsigned>() > 0, is_one(msg["more"]));
#endif
  return msg.taken();
}

OWN_STACK bool on_contacts(Message &msg) {
#ifdef SD_MOD_CALL
  std::string rows;
  serializeJson(msg["r"], rows);
  call::on_contacts(rows, msg["p"].is<unsigned>() && msg["p"].as<unsigned>() > 0, is_one(msg["more"]));
#endif
  return msg.taken();
}

// A sound chosen in the app that belongs to no module (docs/SOUNDS.md): `u` the link of its file, played once as soon
// as it is here (an alert's tone, sent beside the alert). Only a screen whose hello says `sounds` gets it.
OWN_STACK bool on_sound(Message &msg) {
#ifdef USE_SPEAKER
  kept_sound::play(string(msg["u"], 200));
#endif
  return msg.taken();
}

// A ring (module doorbell, docs/DOORBELL.md): an automation fired esp_screens_doorbell, and ESP Screens names its
// camera (`e`), its name (`n`), the ring's key (`k`), when it rang (`r`, unix time) and how long it stays untouched
// (`t`, seconds), whether its view opens quiet (`m`) and rings without the chime (`nc`), its door when it has one (`d`:
// 1 a lock, with its state `ds`, 2 an action), the stream the app made for this screen (`l`, opened at once), where it
// sends its voice (`tk`, its Talk key) and the chime chosen for it (`ch`, docs/SOUNDS.md); or, with `c`, that this ring
// was answered on another screen or dismissed and closes here too; or, with `ds` alone, its lock's new state. Only a
// screen whose hello says `doorbell` gets it.
OWN_STACK bool on_doorbell(Message &msg) {
#ifdef SD_MOD_DOORBELL
  const std::string key = string(msg["k"], 16);
  if (key.empty()) return false;
  if (is_one(msg["c"])) {
    doorbell::close_ring(key);
  } else if (msg["e"].isNull() && msg["ds"].is<const char *>()) {
    doorbell::door_state(key, string(msg["ds"], 16));
  } else {
    const std::string entity = string(msg["e"], 120), name = string(msg["n"], 60);
    if (!valid_entity(entity)) return false;
    doorbell::ring(entity, name.empty() ? entity : name, key, whole(msg["r"]), whole(msg["t"]),
                   msg["d"].is<unsigned>() ? msg["d"].as<unsigned>() : 0, string(msg["ds"], 16), is_one(msg["m"]),
                   !(is_one(msg["nc"])), string(msg["l"], 200), string(msg["tk"], 200), string(msg["ch"], 200));
  }
#endif
  return msg.taken();
}

// What ESP Screens says of an alert beside show_alert, which keeps its seven fields (alert_life.h; the hello's
// `alert_pile`): the alert of this title that follows stands for a doorbell's ring (`s` "ring"), the alerts of this
// title end (`s` "end"), or the one of a ring does (`s` "unring").
OWN_STACK bool on_alert(Message &msg) {
  const std::string what = string(msg["s"], 8), title = string(msg["t"], 240);
  if (what == "ring") alert_life::the().next_is_doorbell(title, esphome::millis());
  else if (what == "end") alert_life::the().dismiss_titled(title, false, "remote");
  else if (what == "unring") alert_life::the().dismiss_titled(title, true, "remote");
  else return false;
  return msg.taken();
}

// From the album on the SD card (hello `saver_card`, card_album.h): how long each stands, the order and the fit.
inline bool read_album(JsonVariant sd, SaverChoice &next) {
  const int every = sd["s"] | 0;
  if (every < 10 || every > 3600) return false;
  next.card.every = static_cast<uint16_t>(every);
  next.card.shuffled = (sd["o"] | 1) != 0;
  const int fit = sd["f"] | 0;
  next.card.fit = fit == 1 ? card_album::Fit::FILL : fit == 2 ? card_album::Fit::WHOLE : card_album::Fit::AUTO;
  return true;
}

// A plugin's face of the step, or its step of its own (plugin API 0.14): which saver, and its options and what it draws
// from, kept as the app sent them for the plugin. One that is not readable leaves the step's own face.
inline void read_plugin_face(JsonVariant pf, SaverChoice &next) {
  const std::string key = string(pf["p"], 72);
  if (key.rfind("plugin:", 0) == 0 && valid_entity(key)) {
    next.plugin = key;
    JsonDocument data;
    data["o"] = pf["o"];
    data["x"] = pf["x"];
    serializeJson(data, next.plugin_data);
    serializeJson(pf["o"], next.plugin_options);
  }
}

// What a player plays: its words, its picture's mark and its colours, and the keys' state (app 0.4.55, firmware
// 0.33.0+): "playing" or "paused", and Home Assistant's supported_features.
inline void read_playing(Message &msg, SaverChoice &next) {
  auto extra = msg["x"];
  next.title = string(msg["t"], 80);
  next.artist = string(extra["artist"], 80);
  next.album = string(extra["album"], 80);
  next.picture = string(extra["pic"], 16);
  next.ground = string(extra["g"], 13);
  next.state = string(msg["s"], 8);
  next.features = msg["f"].is<uint32_t>() ? msg["f"].as<uint32_t>() : 0;
  next.muted = is_one(msg["m"]);
}

// The row of entities (app 0.4.81, firmware 0.50.0+): the temperature first, as the top bar's text and moment items;
// one that is not readable leaves the temperature alone on the glass, as before.
inline void read_row(JsonVariant list, std::vector<header_bar::Item> &out) {
  if (!list.is<JsonArray>() || list.size() > header_bar::MAX_ITEMS) return;
  std::vector<header_bar::Item> row;
  for (JsonVariant value : list.as<JsonArray>()) {
    header_bar::Item item;
    if (!parse_bar_item(value, item) || (item.kind != header_bar::Kind::text && item.kind != header_bar::Kind::ago)) {
      return;
    }
    row.push_back(std::move(item));
  }
  out = std::move(row);
}
#ifdef SD_MOD_CLOCK_FACES
// The clock's face (module clock_faces, app `cf`): which one, its numerals, its seconds hand, its minute hand and its
// look. A face this firmware does not know leaves the digital clock. A face without its minute hand stands for ten
// minutes, so it has no seconds hand either.
OWN_STACK void read_clock_face(JsonVariant cf, SaverFace &out) {
  const std::string face = string(cf["f"], 12), look = string(cf["l"], 8);
  out.kind = face == "glass"     ? SaverFace::GLASS
             : face == "classic" ? SaverFace::CLASSIC
             : face == "bauhaus" ? SaverFace::BAUHAUS
                                 : SaverFace::DIGITAL;
  // A face of the library the clock tile shares (firmware 0.60.0+, app `clock_library`), with the sun's times for the
  // sun face (`sr`, `ss`). The tile's own faces (`analog`, `dial`, `digital`, `corner`) are no screensaver's.
  if (face != "digital" && face != "analog" && face != "dial" && face != "corner") {
    const auto library = clock_faces::face_of(face);
    if (library != clock_faces::NONE) {
      out.kind = SaverFace::LIBRARY;
      out.library = library;
    }
  }
  out.rise = string(cf["sr"], 5);
  out.set = string(cf["ss"], 5);
  const int numerals = cf["n"].is<int>() ? cf["n"].as<int>() : 4;
  out.numerals = numerals == 0 || numerals == 12 ? numerals : 4;
  out.minute_hand = cf["m"].is<int>() ? cf["m"].as<int>() != 0 : saver_minute_hand_default();
  // A face of the library has its minutes always, and shows its seconds only where the app asks (`s`, the choice
  // `library_seconds`; firmware before it showed none).
  if (out.kind == SaverFace::LIBRARY) out.seconds = cf["s"].is<int>() && cf["s"].as<int>() != 0;
  else out.seconds = out.minute_hand && (!cf["s"].is<int>() || cf["s"].as<int>() != 0);
  out.look = look == "light" ? SaverFace::LIGHT : look == "auto" ? SaverFace::FOLLOW : SaverFace::DARK;
}
#endif

#ifdef SD_MOD_SCENE_TILES
// The digital clock on the weather outside (`sky`): its word `c`, what is measured `a`, the sun's times `sr`, `ss`, and
// `o` for the weather alone, without the clock.
inline void read_sky(JsonVariant sky, SaverFace &out) {
  out.sky = string(sky["c"], 24);
  out.air = air_of(sky["a"]);
  out.alone = is_one(sky["o"]);
  out.rise = string(sky["sr"], 5);
  out.set = string(sky["ss"], 5);
  if (!out.sky.empty()) out.kind = SaverFace::SKY;
}
#endif

// What the screensaver shows (app 0.4.48, firmware 0.29.0+, screen_saver.py): "media", "camera", "clock" or "" for
// none. A player brings its words and the marks of its picture; the picture is asked for as camera "saver". "photos"
// (app 0.4.89): a photo of a folder, its mark in `x.pic`; "plugin" (plugin API 0.14): a plugin's step of its own, all
// of it in `pf`.
OWN_STACK bool on_saver(Message &msg) {
  SaverChoice next;
  next.kind = string(msg["k"], 8);
  const bool media = next.kind == "media", photos = next.kind == "photos", camera = next.kind == "camera";
  const bool clock = next.kind == "clock", plugin = next.kind == "plugin";
  if (!next.kind.empty() && !media && !photos && !camera && !clock && !plugin) return false;
  if (media || camera || photos) {
    next.entity = string(msg["e"], 120);
    if (photos ? next.entity != SAVER_PHOTOS : !valid_entity(next.entity)) return false;
    next.name = string(msg["n"], 80);
  }
  if (photos) {
    next.picture = string(msg["x"]["pic"], 16);
    // It moves slowly (app 0.4.89): a photo larger than the glass moves a pixel at a time (picture_motion.h).
    next.motion = is_one(msg["x"]["mv"]);
    if (msg["x"]["sd"].is<JsonObject>() && !read_album(msg["x"]["sd"], next)) return false;
  }
  if (msg["pf"].is<JsonObject>()) read_plugin_face(msg["pf"], next);
  if (plugin && next.plugin.empty()) return false;
  if (media) read_playing(msg, next);
  if (clock) {
    // The outside temperature under the clock (app 0.4.52, firmware 0.31.0+), ready to draw: "21°".
    next.weather = string(msg["w"], 8);
    read_row(msg["wi"], next.row);
#ifdef SD_MOD_CLOCK_FACES
    if (msg["cf"].is<JsonObject>()) read_clock_face(msg["cf"], next.face);
#endif

#ifdef SD_MOD_SCENE_TILES
    if (msg["sky"].is<JsonObject>()) read_sky(msg["sky"], next.face);
#endif
  }
  saver_receive(next);
  return msg.taken();
}
#ifdef SD_MOD_SAVER_MENU
// The screensaver's card on the settings page (module saver_menu, screen_saver.menu in the app): `t` the card's words,
// `sw` and `s` Show in standby's name and state, `r` the rows of choices, each its key `k`, its name `n`, its options
// `o` as [id, words] and the chosen one's place `c` (-1 for none). Checked whole: a menu past the screen's caps, or
// with an id it could not send back as it came, is refused and the card stays as it was.
OWN_STACK bool on_saver_menu(Message &msg) {
  saver_menu::Menu next;
  next.title = string(msg["t"], saver_menu::WORDS_BYTES);
  next.show_words = string(msg["sw"], saver_menu::WORDS_BYTES);
  next.show = is_one(msg["s"]);
  if (next.title.empty() || next.show_words.empty() || !msg["r"].is<JsonArray>() ||
      msg["r"].as<JsonArray>().size() > saver_menu::MAX_CHOICES)
    return false;
  for (JsonVariant row : items(msg["r"])) {
    saver_menu::Choice choice;
    choice.key = string(row["k"], saver_menu::KEY_BYTES + 1);
    choice.words = string(row["n"], saver_menu::WORDS_BYTES);
    if (!saver_menu::valid_key(choice.key) || choice.key == saver_menu::SHOW || choice.words.empty() ||
        !row["o"].is<JsonArray>() || row["o"].as<JsonArray>().size() > saver_menu::MAX_OPTIONS)
      return false;
    for (JsonVariant pair : items(row["o"])) {
      if (!pair.is<JsonArray>() || pair.size() != 2 || !pair[0].is<const char *>()) return false;
      saver_menu::Option option{string(pair[0], saver_menu::ID_BYTES + 1), string(pair[1], saver_menu::WORDS_BYTES)};
      if (!saver_menu::valid_id(option.id) || option.words.empty()) return false;
      choice.options.push_back(std::move(option));
    }
    const int chosen = row["c"].is<int>() ? row["c"].as<int>() : -1;
    choice.chosen = chosen >= 0 && static_cast<size_t>(chosen) < choice.options.size() ? chosen : -1;
    next.choices.push_back(std::move(choice));
  }
  saver_menu_rows::receive(std::move(next));
  return msg.taken();
}
#endif

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
