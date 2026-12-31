// Actions to Home Assistant: how one goes out, what waits for its answer, and what is said when none comes.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which action a control asks for (tile_controls.h).
// What proves it: tests/test_action_feedback.cpp, tests/test_optimistic.cpp, tests/test_allowed_check.cpp (the card).
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Between the manager's messages nothing redraws a card, so a command under way gets its own 200 ms LVGL timer: it
// shows the wait once the grace has passed, takes it away as soon as Home Assistant answered or the wait ran
// out, and deletes itself when no tile waits any more (firmware 0.2.59+).
inline lv_timer_t *busy_timer{};
inline void end_wait(size_t index) {
  auto &t = model.tiles[index];
  t.pending = false;
}

inline void busy_watch(lv_timer_t *) {
  const uint32_t now = esphome::millis();
  bool any = false;
  for (auto &w : widgets) {
    if (!w.tile || w.index >= model.count) continue;
    auto &t = model.tiles[w.index];
    if (!t.pending) continue;
    if (!t.waiting(now) && !t.confirmed) end_wait(w.index);
    any = any || t.pending;
    if (tile_waits(t, now) != w.waits) refresh_tile(w.index, redraw_log::TileWhy::wait);
  }
  if (!any && busy_timer) {
    lv_timer_delete(busy_timer);
    busy_timer = nullptr;
  }
}

inline void watch_busy() {
  if (!busy_timer) busy_timer = lv_timer_create(busy_watch, 200, nullptr);
}

#ifdef USE_API_HOMEASSISTANT_ACTION_RESPONSES
// Home Assistant answers an action sent with a call id (firmware 0.2.58+, Home Assistant 2025.10+). ESPHome keeps each
// answer's callback until the answer arrives and has no timeout of its own, so a tap asks for at most four answers at a
// time and ends the ones Home Assistant never gives (actions not allowed, an older Home Assistant) after ten seconds.
// Only a refusal shows: the tile says Refused for a moment instead of waiting.
struct WatchedCall {
  uint32_t id = 0, since = 0;
  // Signed, as in allowed_check.h: an action the tick itself sends goes out after the tick took its time.
  bool over(uint32_t now) const {
    return id && static_cast<int32_t>(now - since) >= static_cast<int32_t>(optimistic::NO_RESPONSE);
  }
};

// The screen's own alert card (firmware 0.38.0): the first tap Home Assistant leaves without an answer explains itself
// once per start, through the same card an automation shows (packages/core.yaml binds it). Such an alert of the
// screen's own sends no esphome.screen_alert event when it closes (alert_life.h, own_next), so no automation takes it
// for its own.
inline void (*hint_alert)(const std::string &title, const std::string &text) = nullptr;
inline AllowedCheck allowed_check;
inline std::array<WatchedCall, 4> watched_calls{};
inline const char *const NO_ANSWER = "no answer";
inline constexpr std::string_view CUT = "Disconnected";  // ESPHome's own word (APIServer, 2026.12)
// The connection went while the action waited: ESPHome's word, not an answer of Home Assistant.
inline bool was_cut(const esphome::api::ActionResponse &answer) {
  return std::string_view(answer.get_error_message().c_str(), answer.get_error_message().size()) == CUT;
}

// Keeps the answer's callback with ESPHome's server, by whichever form the server has. From ESPHome 2026.12 it also
// asks whether the action went out, to fail one that did not. An action is watched before it is sent, so this says yes:
// one that did not go out ends as "no answer", as on 2026.11. Told apart by the server itself, not by a version: the
// preview's stand-in (host_shims.h) has the older form.
template <typename Server, typename Callback>
inline auto keep_answer(Server *server, uint32_t id, Callback callback, int)
    -> decltype(server->register_action_response_callback(id, true, callback)) {
  server->register_action_response_callback(id, true, std::move(callback));
}

template <typename Server, typename Callback>
inline void keep_answer(Server *server, uint32_t id, Callback callback, long) {
  server->register_action_response_callback(id, std::move(callback));
}

// An action was neither answered nor acted on. That is what Home Assistant does when the screen may not perform actions
// (the ESPHome integration's option), but a slow script or a device that fails looks the same: so the screen asks first
// (allowed_check.h). The question clears a notification that never was, which Home Assistant is done with at once.
inline void tell_unanswered(const std::string &entity) {
  ESP_LOGW("runtime_action", "Home Assistant neither answered nor acted on %s", entity.c_str());
  if (!hint_alert || !allowed_check.unanswered(transfer.lease, esphome::millis())) return;  // no card, no question
  static uint32_t last_id = 0x5D000000u;                                                    // apart from watch_call's
  const uint32_t id = ++last_id;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of("persistent_notification.dismiss");
  request.data.init(1);
  esphome::api::HomeassistantServiceMap entry;
  entry.key = api_text::of("notification_id");
  entry.value = api_text::of("tessera_may_this_screen_act");
  request.data.push_back(entry);
  request.call_id = id;
  keep_answer(
      esphome::api::global_api_server, id,
      [](const esphome::api::ActionResponse &answer) {
        if (!was_cut(answer)) allowed_check.answered();
      },
      0);
  esphome::api::global_api_server->send_homeassistant_action(request);
}

// Each tick: the card, once per start, when that question stayed unanswered too. The app shows the fix in the editor.
inline void tell_not_allowed(uint32_t now) {
  if (!allowed_check.tell(transfer.lease, fresh(), now)) return;
  ESP_LOGW("runtime_action", "Home Assistant answers nothing this screen asks: may it perform actions?");
  if (hint_alert) hint_alert(tr(txt::status_no_answer_title), tr(txt::status_no_answer_text));
}

// Returns whether Home Assistant will answer this one (a free place among the four).
inline bool watch_call(esphome::api::HomeassistantActionRequest &request, const std::string &entity) {
  static uint32_t last_id = 0x5C000000u;  // apart from ESPHome's own counter for YAML actions, which starts at 1
  auto slot = std::find_if(watched_calls.begin(), watched_calls.end(), [](const WatchedCall &c) { return c.id == 0; });
  if (slot == watched_calls.end()) return false;
  const uint32_t id = ++last_id;
  *slot = {id, esphome::millis()};
  request.call_id = id;
  const uint64_t session = transfer.lease, revision = transfer.revision;
  keep_answer(
      esphome::api::global_api_server, id,
      [id, entity, session, revision](const esphome::api::ActionResponse &answer) {
        for (auto &c : watched_calls)
          if (c.id == id) c = {};
        const bool cut = was_cut(answer);
        if (!cut && answer.get_error_message().c_str() != NO_ANSWER) allowed_check.answered();
        if (!transfer.active || transfer.lease != session || transfer.revision != revision) return;
        // No answer and no new state in ten seconds: the tile that waits for it says so. A wish keeps its own time
        // (wish_run).
        // The same when the connection went while it waited, which ESPHome says by itself from 2026.12: nobody refused
        // anything, and it says nothing about what this screen may do.
        if (cut || answer.get_error_message().c_str() == NO_ANSWER) {
          bool silent = false;
          const uint32_t now = esphome::millis();
          for (size_t i = 0; i < model.tiles.size(); ++i) {
            auto &t = model.tiles[i];
            // What counts is that no state changed since the tap and no "it worked" came.
            if (t.entity != entity || t.confirmed || t.answered_at || t.revision != t.pending_revision ||
                now - t.pending_since > Tile::BUSY_CAP + 2000)
              continue;
            silent = true;
            t.pending = false;
            t.release_travel();
            t.refused_at = std::max<uint32_t>(1, esphome::millis());
            t.unanswered = true;
            refresh_tile(i, redraw_log::TileWhy::answer);
          }
          if (silent) card_follows(entity);
          if (silent && !cut) tell_unanswered(entity);
          return;
        }
        if (answer.is_success()) {
          wish_answered(entity, true);
          // "It worked" without a new state (a stop on a cover that already stands still) ends the wait in a moment
          // instead of running to the cap.
          if (answer.is_success())
            for (size_t i = 0; i < model.tiles.size(); ++i)
              if (model.tiles[i].entity == entity && model.tiles[i].pending && !model.tiles[i].answered_at)
                model.tiles[i].answered_at = std::max<uint32_t>(1, esphome::millis());
          return;
        }
        ESP_LOGW("runtime_action", "Home Assistant refused the action for %s: %.*s", entity.c_str(),
                 (int) answer.get_error_message().size(), answer.get_error_message().c_str());
        alarm_refused(entity);
        wish_answered(entity, false);
        for (size_t i = 0; i < model.tiles.size(); ++i)
          if (model.tiles[i].entity == entity) {
            model.tiles[i].pending = false;
            model.tiles[i].release_travel();
            model.tiles[i].refused_at = std::max<uint32_t>(1, esphome::millis());
            model.tiles[i].unanswered = false;
            refresh_tile(i, redraw_log::TileWhy::answer);
          }
        card_follows(entity);  // its handle and its keys go back with it
      },
      0);
  return true;
}

inline void expire_calls(uint32_t now) {
  for (auto &c : watched_calls) {
    if (!c.over(now)) continue;
    const uint32_t id = c.id;
    c = {};
    esphome::api::global_api_server->handle_action_response(id, false, esphome::StringRef(NO_ANSWER, 9));
  }
}
#endif
// The line in Home Assistant's logbook for an action that went out (action_log.h; docs/ARCHITECTURE.md, "An action's
// line in the logbook"): `logbook.log` on the entity, with this screen's name, the page on the glass and the tile of
// the entity on it. It asks for no answer and takes none of the four watched places; a Home Assistant without the
// logbook only writes a line in its own log. The host has no name and writes nothing.
inline std::string screen_name();
inline const std::string &media_entity(const Tile &t);
inline action_log::Recent logged_actions;
inline void log_action(const std::string &entity) {
  const std::string screen = screen_name();
  if (screen.empty() || !logged_actions.due(entity, esphome::millis())) return;
  const int page = shown_page ? *shown_page : 0;
  // The tile on this page that shows the entity, or plays on it (a card's media keys act on the speaker it follows).
  std::array<Placement, TILES_MAX> places;
  place(model, places);
  std::string tile;
  for (size_t i = 0; i < model.count && i < grid.max_tiles() && tile.empty(); ++i)
    if (places[i].page == page && (model.tiles[i].entity == entity || media_entity(model.tiles[i]) == entity))
      tile = model.tiles[i].name;
  const std::string message = action_log::message(tr(txt::status_logbook_tile), tr(txt::status_logbook_page), screen,
                                                  model.title_of(page), tile);
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of("logbook.log");
  request.data.init(3);
  const std::string *const values[] = {&screen, &message, &entity};
  const char *const keys[] = {"name", "message", "entity_id"};
  for (int i = 0; i < 3; ++i) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(keys[i]);
    entry.value = api_text::of(*values[i]);
    request.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
}

// Marks every tile of the entity busy and sends; `watch` asks Home Assistant for an answer (a tap).
// `busy`: the tiles of the entity wait for the answer (wait_sign_lvgl.h, greyed keys); a wish (docs/OPTIMISTIC.md)
// shows its value instead and waits for nothing. Returns whether Home Assistant will answer it (watch_call).
inline bool send_action(esphome::api::HomeassistantActionRequest &request, const std::string &entity, bool watch,
                        bool busy = true) {
  if (busy) {
    for (size_t i = 0; i < model.tiles.size(); ++i)
      if (model.tiles[i].entity == entity) {
        model.tiles[i].begin(esphome::millis());
        model.tiles[i].refused_at = 0;
        refresh_tile(i, redraw_log::TileWhy::wait);
      }
    watch_busy();
  }
  bool watched = false;
#ifdef USE_API_HOMEASSISTANT_ACTION_RESPONSES
  if (watch) watched = watch_call(request, entity);
#endif
  esphome::api::global_api_server->send_homeassistant_action(request);
  log_action(entity);
  return watched;
}

// `key2` and `value2`: a second field, for a thermostat's range (both ends in one call, firmware 0.19.0).
// The player a card's media keys act on (firmware 0.26.0+): the speaker it follows (the app's `ct`, a Spotify tile that
// plays on a Sonos), or the tile's own.
inline const std::string &media_entity(const Tile &t) {
  return t.extra().media_target.empty() ? t.entity : t.extra().media_target;
}

// Returns whether Home Assistant will answer it.
inline bool action(const std::string &service, const std::string &entity, const std::string &key = "",
                   const std::string &value = "", bool watch = true, const std::string &key2 = "",
                   const std::string &value2 = "", bool busy = true) {
  // Of any domain: a tile's entity was checked when it came, and a plugin may act on one Tessera draws no tile for.
  if (!fresh() || !entity_id(entity)) return false;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of(service);
  request.data.init(1 + !key.empty() + !key2.empty());
  esphome::api::HomeassistantServiceMap entry;
  entry.key = api_text::of("entity_id");
  entry.value = api_text::of(entity);
  request.data.push_back(entry);
  if (!key.empty()) {
    esphome::api::HomeassistantServiceMap param;
    param.key = api_text::of(key);
    param.value = api_text::of(value);
    request.data.push_back(param);
  }
  if (!key2.empty()) {
    esphome::api::HomeassistantServiceMap param;
    param.key = api_text::of(key2);
    param.value = api_text::of(value2);
    request.data.push_back(param);
  }
  const bool watched = send_action(request, entity, watch, busy);
  ESP_LOGI("runtime_action", "Sent service=%s entity=%s", service.c_str(), entity.c_str());
  return watched;
}

inline bool action_template(const std::string &service, const std::string &entity, const std::string &key,
                            const std::string &value, bool busy = true, const std::string &key2 = "",
                            const std::string &value2 = "");
// An action that waits for nothing: no busy tile, no redraw, and the next one goes out at once. A remote's key and a
// player's volume step, which a finger repeats faster than Home Assistant answers.
inline void step_action(const std::string &service, const std::string &entity, const std::string &key = "",
                        const std::string &value = "") {
  if (!fresh() || !valid_entity(entity)) return;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of(service);
  request.data.init(key.empty() ? 1 : 2);
  esphome::api::HomeassistantServiceMap target, field;
  target.key = api_text::of("entity_id");
  target.value = api_text::of(entity);
  request.data.push_back(target);
  if (!key.empty()) {
    field.key = api_text::of(key);
    field.value = api_text::of(value);
    request.data.push_back(field);
  }
  esphome::api::global_api_server->send_homeassistant_action(request);
  log_action(entity);
  ESP_LOGI("runtime_action", "Sent %s%s%s to %s", service.c_str(), value.empty() ? "" : " ", value.c_str(),
           entity.c_str());
}

// A remote's key (firmware 0.22.0+): remote.send_command with one command, sent as a remote sends it. It changes no
// state, so nothing waits for one, as on the remote in your hand.
inline void remote_key(const std::string &entity, const std::string &command) {
  step_action("remote.send_command", entity, "command", command);
}

// An action whose one value Home Assistant renders itself: a list such as a lamp's hs_color "[20, 100]" does not
// travel as text (firmware 0.3.9+, the lamp page of a light group).
// Returns whether Home Assistant will answer it; `busy` as for action().
inline bool action_template(const std::string &service, const std::string &entity, const std::string &key,
                            const std::string &value, bool busy, const std::string &key2, const std::string &value2) {
  if (!fresh() || !valid_entity(entity)) return false;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of(service);
  request.data.init(1);
  esphome::api::HomeassistantServiceMap target;
  target.key = api_text::of("entity_id");
  target.value = api_text::of(entity);
  request.data.push_back(target);
  request.data_template.init(1 + !key2.empty());
  esphome::api::HomeassistantServiceMap entry;
  entry.key = api_text::of(key);
  entry.value = api_text::of(value);
  request.data_template.push_back(entry);
  if (!key2.empty()) {
    esphome::api::HomeassistantServiceMap second;
    second.key = api_text::of(key2);
    second.value = api_text::of(value2);
    request.data_template.push_back(second);
  }
  const bool watched = send_action(request, entity, true, busy);
  ESP_LOGI("runtime_action", "Sent service=%s entity=%s %s", service.c_str(), entity.c_str(), key.c_str());
  return watched;
}

// A tap's own action (firmware 0.2.58+): the tile's entity with the data the app sent, text as data and the values Home
// Assistant renders itself (numbers, lists, true or false) as a data_template.
inline void perform(const Tile &tile) {
  const auto &x = tile.extra();
  if (!fresh() || !valid_entity(tile.entity) || x.action.empty()) return;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of(x.action);
  request.data.init(1 + x.action_data.size());
  esphome::api::HomeassistantServiceMap target;
  target.key = api_text::of("entity_id");
  target.value = api_text::of(tile.entity);
  request.data.push_back(target);
  for (const auto &pair : x.action_data) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(pair.first);
    entry.value = api_text::of(pair.second);
    request.data.push_back(entry);
  }
  request.data_template.init(x.action_templates.size());
  for (const auto &pair : x.action_templates) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(pair.first);
    entry.value = api_text::of(pair.second);
    request.data_template.push_back(entry);
  }
  send_action(request, tile.entity, true);
  ESP_LOGI("runtime_action", "Sent service=%s entity=%s (%u values)", x.action.c_str(), tile.entity.c_str(),
           (unsigned) (x.action_data.size() + x.action_templates.size()));
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
