// What the screen asks of the app: a picker's names, a player's library, a picture, a history, a setting that changed.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what is done with the answer (page_receiver.cpp).
// What proves it: tests/test_picture_question.cpp, tests/test_media_library.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A picker on a light's effects page asks the manager for its names (app 0.2.83+ answers with op "options"), one
// page at a time. An event, like history_request.
inline void options_request(const std::string &entity, unsigned page) {
  if (inbox.empty()) return;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of("esphome.screen_options");
  request.is_event = true;
  const std::string number = std::to_string(page);
  const std::string keys[] = {"inbox", "entity", "page", "session", "rev", "view"},
                    values[] = {inbox,      entity,
                                number,     protocol_key(transfer.lease),
                                layout_rev, std::to_string(++options_view_id)};
  request.data.init(6);
  for (int i = 0; i < 6; ++i) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(keys[i]);
    entry.value = api_text::of(values[i]);
    request.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
  ESP_LOGI("effects", "Asked for the names of %s, page %u", entity.c_str(), page);
}

// A player's library (firmware 0.24.0+, app 0.4.42+ answers): events like options_request, each with the screen's
// session and layout, so an answer for an older one is dropped. `esphome.screen_browse` asks for a page of a folder
// (op "browse"), `esphome.screen_play` plays an item on a speaker or where the player plays now.
inline void library_event(const char *service, std::initializer_list<std::pair<const char *, std::string>> pairs) {
  if (inbox.empty()) return;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of(service);
  request.is_event = true;
  // The values live until the request is sent: the request holds references to them.
  std::vector<std::pair<std::string, std::string>> data = {
      {"inbox", inbox}, {"session", protocol_key(transfer.lease)}, {"rev", layout_rev}};
  for (const auto &pair : pairs) data.emplace_back(pair.first, pair.second);
  request.data.init(data.size());
  for (const auto &pair : data) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(pair.first);
    entry.value = api_text::of(pair.second);
    request.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
}

// ---- The one question for a picture (picture_question.h, docs/PICTURES.md) ----
// Every owner asks the same way: the question, how an older app would have answered it (`kind`, `entity`) and the
// owner's own number of it. To an app whose hello says `pictures` it goes as the question (`q`) with one number for
// every owner (`n`); to an older app as the fields that app reads, with the owner's number (`view`). The answer finds
// its owner either way (page_receiver, op "camera").
inline bool app_reads_questions = false;
// The app paints the shade of a large cover tile's words (its hello's `words_shade`, tile_picture::WORDS); for an older
// one the whole cover is dimmed, as on a smaller card.
inline bool app_paints_words = false;
SD_GLOBAL picture_question::Numbers picture_numbers;
inline void picture_ask(const picture_question::Question &q, const char *kind, const std::string &entity,
                        uint32_t own) {
#if defined(USE_ESP32) && !defined(SCREEN_PICTURES)
  // A board without pictures (the CYD, picture_store.h) never shows one, so it asks for none, and the question's text
  // (json, legacy) stays out of its flash. The host builds (the render, the WASM preview) ask as a board with pictures.
  (void) q;
  (void) kind;
  (void) entity;
  (void) own;
#else
  if (inbox.empty() || !esphome::api::global_api_server) return;
  // The values live until the request is sent: the request holds references to them.
  picture_question::Fields data = {{"inbox", inbox}, {"session", protocol_key(transfer.lease)}, {"rev", layout_rev}};
  if (app_reads_questions) {
    // A screen whose engine takes a format whole (a P4 decodes JPEG in hardware, picture_engine::whole_formats) names
    // it first in its question, and the app picks the format per picture, a photo as JPEG and a drawn map as BMP
    // (docs/PICTURES.md, "Formats").
    picture_question::Question asked = q;
    for (const auto &format : picture_engine::whole_formats(q.w, q.h))
      if (std::find(asked.formats.begin(), asked.formats.end(), format) == asked.formats.end())
        asked.formats.insert(asked.formats.begin(), format);
    data.emplace_back("n", std::to_string(picture_numbers.ask(kind, entity, own)));
    data.emplace_back("q", picture_question::json(asked));
  } else {
    // An app from before the feature `pictures`. To remove one day, with picture_question::legacy (see there).
    data.emplace_back("view", std::to_string(own));
    for (auto &field : picture_question::legacy(q)) data.push_back(std::move(field));
  }
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of("esphome.screen_camera");
  request.is_event = true;
  request.data.init(data.size());
  for (const auto &pair : data) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(pair.first);
    entry.value = api_text::of(pair.second);
    request.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
  ESP_LOGD("picture", "asked %s %s as %s", picture_question::owner_text(q.owner),
           q.sources.empty() ? "" : q.sources.front().c_str(), app_reads_questions ? "a question" : kind);
#endif
}

inline void library_request(const std::string &entity, uint32_t folder, unsigned page) {
  library_event("esphome.screen_browse", {{"entity", entity},
                                          {"folder", std::to_string(folder)},
                                          {"page", std::to_string(page)},
                                          {"view", std::to_string(++library_view_id)}});
  ESP_LOGI("library", "Asked for folder %u of %s, page %u", (unsigned) folder, entity.c_str(), page);
}

// A tap in the speaker menu (firmware 0.26.0+): the app picks the speaker, joins it to the group or takes it out, or
// sets its volume, each through Home Assistant's own action (speakers.py).
inline void speaker_request(const std::string &entity, const std::string &speaker, const char *op, int volume = -1) {
  if (volume >= 0)
    library_event("esphome.screen_speaker",
                  {{"entity", entity}, {"speaker", speaker}, {"op", op}, {"volume", std::to_string(volume)}});
  else library_event("esphome.screen_speaker", {{"entity", entity}, {"speaker", speaker}, {"op", op}});
}

inline void play_request(const std::string &entity, uint32_t item, const std::string &source) {
  library_event("esphome.screen_play", {{"entity", entity}, {"item", std::to_string(item)}, {"source", source}});
  ESP_LOGI("library", "Play %u on %s%s%s", (unsigned) item, entity.c_str(), source.empty() ? "" : " on ",
           source.c_str());
}

// A detail card asks the manager for its history (app 0.2.59+ answers with op "history"). An event, like
// setting_event: it needs no permission to call Home Assistant actions.
inline void history_request(const std::string &entity, uint32_t hours) {
  if (inbox.empty()) return;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of("esphome.screen_history");
  request.is_event = true;
  const std::string span = std::to_string(hours);
  const std::string keys[] = {"inbox", "entity", "hours", "session", "rev", "view"},
                    values[] = {inbox,      entity,
                                span,       protocol_key(transfer.lease),
                                layout_rev, std::to_string(++history_view_id)};
  request.data.init(6);
  for (int i = 0; i < 6; ++i) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(keys[i]);
    entry.value = api_text::of(values[i]);
    request.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
  history_asked_at = esphome::millis();
  history_answered = false;
  history_asked_entity = entity;
  history_asked_hours = hours;
  ESP_LOGI("history", "asked for %u h of %s", static_cast<unsigned>(hours), entity.c_str());
}

inline void setting_event(const std::string &key, int value) {
  if (inbox.empty()) return;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of("esphome.screen_setting");
  request.is_event = true;
  std::string number = std::to_string(value);
  request.data.init(3);
  const std::string keys[] = {"inbox", "key", "value"}, values[] = {inbox, key, number};
  for (int i = 0; i < 3; ++i) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(keys[i]);
    entry.value = api_text::of(values[i]);
    request.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
