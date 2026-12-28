#pragma once
// The app's answers to what the screen asked: a picture's link, a history, a folder of a player's library, the options
// of a select, the notes of an event, the energy of a period. Each carries the number of its question, and an answer to
// an older question is dropped: the card it was for shows something else by now.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tools/compare_glass.py and
// tests/test_layout_audit.py, whose every tile and card arrives through it.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

// A map's full view (app 0.4.36, firmware 0.21.0+): where its markers are on the picture, the one a finger picked, and
// that one's card. Pixels and words, never a place; checked whole before it replaces the last.
OWN_STACK void read_map_sheet(JsonVariant m, const std::string &entity) {
  MapSheet next;
  next.entity = entity;
  next.focus = string(m["f"], 120);
  for (JsonVariant hit : items(m["h"])) {
    if (!hit.is<JsonArray>() || hit.size() != 4 || next.hits.size() >= 16) continue;
    const std::string id = string(hit[0], 120);
    if (!valid_entity(id) || !hit[1].is<int>() || !hit[2].is<int>() || !hit[3].is<int>()) continue;
    next.hits.push_back({id, hit[1].as<int>(), hit[2].as<int>(), std::max(1, std::min(200, hit[3].as<int>()))});
  }
  if (m["c"].is<JsonObject>()) {
    auto c = m["c"];
    next.title = string(c["t"], 60);
    // Rows as the effects page draws them: Home Assistant's icon (a codepoint), a name and a value at the right.
    for (JsonVariant row : items(c["r"])) {
      if (!row.is<JsonArray>() || row.size() != 3 || next.rows.size() >= 8) continue;
      const std::string code = string(row[0], 6);
      next.rows.push_back(
          {code.empty() ? 0u : (uint32_t) strtoul(code.c_str(), nullptr, 16), string(row[1], 40), string(row[2], 24)});
    }
  }
  camera_map_sheet(next);
}

// A link to a camera's image (app 0.2.66+): the answer to camera_request ("full"), or an alert's image ("alert",
// announced with an empty link before show_alert and sent again with the link), or the media card's cover ("cover", app
// 0.2.77+). Only ESP Screens' own port.
OWN_STACK bool on_camera(Message &msg) {
  std::string view = string(msg["t"], 8), entity = string(msg["e"], view == "live" ? 400 : 120);
  const std::string url = string(msg["u"], 240);
  uint32_t number = msg["view"].is<unsigned>() ? msg["view"].as<unsigned>() : 0;
  bool numbered = msg["view"].is<unsigned>();
  // "q" (an app that reads questions, picture_question.h): the answer to a question by its number `n`, which says how
  // it was asked (the `t` and `e` an older app answers with) and the owner's own number of it, so it goes on where that
  // answer always went.
  if (view == "q") {
    const auto *asked = msg["n"].is<unsigned>() ? picture_numbers.find(msg["n"].as<unsigned>()) : nullptr;
    if (!asked) {
      ESP_LOGD("picture", "answer to a question no longer asked: dropped");
      return msg.answer("Synced");
    }
    view = roomy::plain(asked->kind);
    entity = roomy::plain(asked->entity);
    number = asked->own;
    numbered = true;
  }
  // "live" (app 0.2.91+): a page's pictures, asked per tile (tile_picture.h); `e` names the tile's entity. "lib" (app
  // 0.4.42+, firmware 0.24.0+): the covers of a page of a player's library, one picture. "saver" (app 0.4.48, firmware
  // 0.29.0+): the screensaver's picture of the whole glass, as a full view's. "vmap" (module vacuum): a vacuum card's
  // map, cleaned up by the app (vacuum_map.py). "pcard" (plugin API 0.13): the pictures of a plugin's card over the
  // page; `e` names the card (plugin:<p>.<card>). "psaver" (plugin API 0.14): the pictures of a plugin's screensaver;
  // `e` names it (plugin:<p>.<saver>). "plive" (plugin API 0.17, a question only): the stream of a plugin tile's live
  // place; `e` names its camera.
  if (view == "live" ? !valid_entity_list(entity)
                     : (!valid_entity(entity) && entity != SAVER_PHOTOS) ||
                           (view != "full" && view != "alert" && view != "cover" && view != "lib" && view != "saver" &&
                            view != "vmap" && view != "pcard" && view != "psaver" && view != "plive"))
    return false;
  // A link on the LAN, or "own:" for a live tile of this screen's own camera (plugin API 0.22, live_view::is_own).
  if (!url.empty() && url.rfind("http://", 0) != 0 && !(view == "live" && live_view::is_own(url))) return false;
  // Every answer but an alert's carries the number of its question; one to an older question is dropped. A tile's
  // picture is the answer to that tile's last question (tile_picture::Questions).
  const bool current = view == "live"     ? tile_questions.answered(number) >= 0
                       : view == "pcard"  ? plugin_host::card_question(number)
                       : view == "psaver" ? plugin_host::saver_question(number)
                       : view == "plive"  ? live_place_question(number)
                                          : number == (view == "cover"  ? cover_view_id
                                                       : view == "lib"  ? library_art_view_id
                                                       : view == "vmap" ? vacuum_map_view_id
                                                                        : camera_view_id);
  if (view != "alert" && (!numbered || !current)) {
    ESP_LOGD("picture", "answer %u (%s) to an older question: dropped", (unsigned) number, view.c_str());
    return msg.answer("Synced");
  }
  if (view == "full" && msg["m"].is<JsonObject>()) read_map_sheet(msg["m"], entity);
  camera_answer(view, entity, url, number);
  return msg.taken();
}

OWN_STACK bool on_history(Message &msg) {
  if (!msg["view"].is<unsigned>() || msg["view"].as<unsigned>() != history_view_id) return msg.answer("Synced");
  // A detail card's history (app 0.2.59+), the answer to history_request. Checked whole before it replaces the one the
  // screen holds.
  History next;
  next.entity = string(msg["entity"], 120);
  next.hours = msg["hours"] | 0u;
  if (!valid_entity(next.entity) || (next.hours != 1 && next.hours != 24 && next.hours != 168)) return false;
  // An answer to an earlier question (another card, another range) would push out the one the card waits for.
  if (next.entity != history_asked_entity || next.hours != history_asked_hours) return msg.taken();
  next.start = msg["start"] | 0u;
  next.end = msg["end"] | 0u;
  next.offset = std::clamp(msg["off"] | 0, -14 * 3600, 14 * 3600);
  if (next.end <= next.start) return false;
  next.line = string(msg["kind"], 12) != "timeline";
  for (JsonVariant moment : items(msg["xt"])) {
    if (next.times.size() == 8) break;
    if (moment.is<unsigned>()) next.times.push_back(moment.as<uint32_t>());
  }
  if (next.line) {
    unsigned i = 0;
    for (JsonVariant value : items(msg["values"])) {
      if (i == history_view::PARTS) break;
      float v = number(value);
      next.has[i] = std::isfinite(v);
      next.values[i] = next.has[i] ? v : 0;
      ++i;
    }
    next.bottom = number(msg["dom"][0], 0);
    next.top = number(msg["dom"][1], 1);
    if (!(next.top > next.bottom)) next.top = next.bottom + 1;
    for (JsonVariant tick : items(msg["yt"])) {
      if (next.ticks.size() == 6) break;
      float v = number(tick[0]);
      if (std::isfinite(v)) next.ticks.emplace_back(v, string(tick[1], 16));
    }
    next.high = number(msg["hi"][0]);
    next.has_high = std::isfinite(next.high);
    next.high_at = msg["hi"][1] | 0u;
    next.low = number(msg["lo"][0]);
    next.has_low = std::isfinite(next.low);
    next.low_at = msg["lo"][1] | 0u;
    next.decimals = std::clamp(msg["dec"] | 1, 0, 4);
    next.unit = string(msg["unit"], 16);
  } else {
    next.slots = static_cast<uint16_t>(std::clamp(msg["slots"] | 96u, 1u, 96u));
    for (JsonVariant state : items(msg["states"])) {
      if (next.states.size() == 7) break;
      HistoryState s;
      s.label = string(state[0], 24);
      s.color = std::strtoul(string(state[1], 8).c_str(), nullptr, 16);
      s.seconds = state[2] | 0u;
      next.states.push_back(std::move(s));
    }
    for (JsonVariant item : items(msg["seg"])) {
      if (next.runs.size() == 96) break;
      const unsigned slot = item[0] | 0u;
      const int state = item[1] | -1;
      if (slot >= next.slots || state >= static_cast<int>(next.states.size()) || state < -1) return false;
      history_view::Run run;
      run.slot = static_cast<uint16_t>(slot);
      run.state = static_cast<int8_t>(state);
      run.begin = item[2] | 0u;
      run.end = std::max<uint32_t>(run.begin, item[3] | 0u);
      run.seconds = item[4] | 0u;
      next.runs.push_back(run);
    }
    for (JsonVariant pair : items(msg["words"])) {
      if (next.words.size() == 12) break;
      next.words.emplace_back(string(pair[0], 32), string(pair[1], 24));
    }
    next.began = msg["began"] | 0u;
    next.active = msg["active"] | -1;
    if (next.active >= static_cast<int>(next.states.size())) next.active = -1;
  }
  history = std::move(next);
  history_received_at = esphome::millis();
  history_answered = true;
  history_received();
  return msg.taken();
}
#ifdef SD_MOD_ENERGY_HISTORY
// The energy history's answer (module energy_history, app energy_history.py): one view of one period, checked whole and
// kept within the card's caps before the card sees it.
OWN_STACK bool on_energy(Message &msg) {
  namespace eh = energy_history;
  auto d = std::make_shared<eh::Data>();
  if (!eh::what_of(string(msg["what"], 12), d->what) || !eh::span_of(string(msg["span"], 8), d->span)) return false;
  d->back = static_cast<uint16_t>(std::min<unsigned>(msg["back"] | 0u, eh::max_back(d->span)));
  d->t0 = msg["t0"] | 0u;
  d->offset = msg["o"] | 0;
  d->n = static_cast<uint8_t>(std::min<unsigned>(msg["n"] | 0u, eh::MAX_BUCKETS));
  d->now = static_cast<int8_t>(std::clamp(msg["now"] | -1, -1, int(d->n) - 1));
  d->id = string(msg["id"], 120);
  d->name = string(msg["name"], eh::NAME_BYTES);
  d->used = number(msg["u"], 0);
  d->error = msg["error"].is<const char *>();
  for (JsonVariant key : items(msg["k"])) {
    if (d->layers.size() == eh::MAX_SERIES) break;
    d->layers.push_back(eh::layer_of(string(key, 8)));
  }
  for (JsonVariant series : items(msg["s"])) {
    if (d->series.size() == d->layers.size()) break;
    std::vector<float> values(d->n, NAN);
    unsigned i = 0;
    if (series.is<JsonArray>())
      for (JsonVariant v : series.as<JsonArray>()) {
        if (i == d->n) break;
        values[i++] = number(v);
      }
    d->series.push_back(std::move(values));
  }
  if (d->series.size() != d->layers.size()) d->layers.resize(d->series.size());
  for (JsonVariant v : items(msg["tot"])) {
    if (d->totals.size() == d->layers.size()) break;
    d->totals.push_back(number(v, 0));
  }
  if (msg["f"].is<JsonArray>()) {
    d->forecast.assign(d->n, NAN);
    unsigned i = 0;
    for (JsonVariant v : items(msg["f"])) {
      if (i == d->n) break;
      d->forecast[i++] = number(v);
    }
  }
  d->tracked = number(msg["t"], 0);
  d->untracked = number(msg["x"], 0);
  d->biggest = number(msg["max"], 0);
  d->page = static_cast<uint8_t>(std::min<unsigned>(msg["pg"] | 0u, 255));
  d->pages = static_cast<uint8_t>(std::clamp<unsigned>(msg["pages"] | 1u, 1, 255));
  // The tabs the house has, and for Storage the charge, the moment and what the batteries did (docs/ENERGY_HISTORY.md).
  d->tabs = static_cast<uint8_t>((msg["tb"] | unsigned(eh::TABS_ALL)) & eh::TABS_ALL);
  if (msg["sc"].is<JsonArray>()) {
    d->charge.assign(d->n, NAN);
    unsigned i = 0;
    for (JsonVariant v : items(msg["sc"])) {
      if (i == d->n) break;
      d->charge[i++] = number(v);
    }
  }
  d->soc_now = number(msg["sn"]);
  d->power = number(msg["pw"]);
  d->capacity = number(msg["cap"]);
  d->cycles = number(msg["cy"]);
  d->full_at = msg["tf"] | 0u;
  d->empty_at = msg["te"] | 0u;
  if (msg["sp"].is<JsonArray>()) {
    unsigned i = 0;
    for (JsonVariant v : items(msg["sp"])) {
      if (i == 4) break;
      d->split[i++] = number(v);
    }
  }
  d->coverage = static_cast<int8_t>(std::clamp(msg["cv"] | -1, -1, 100));
  d->efficiency = static_cast<int8_t>(std::clamp(msg["ef"] | -1, -1, 100));
  for (JsonVariant b : items(msg["bt"])) {
    if (d->batteries.size() == 4 || !b.is<JsonArray>()) break;
    d->batteries.push_back({string(b[0], eh::NAME_BYTES), number(b[1]), number(b[2])});
  }
  for (JsonVariant r : items(msg["d"])) {
    if (d->rows.size() == size_t(eh::MAX_ROWS)) break;
    eh::Row row;
    row.entity = string(r["e"], 120);
    row.name = string(r["n"], eh::NAME_BYTES);
    row.value = number(r["v"], 0);
    row.color = static_cast<uint8_t>(std::min<unsigned>(r["c"] | 0u, 8));
    row.inside = static_cast<uint16_t>(std::min<unsigned>(r["in"] | 0u, 999));
    row.icon = tile_icon::codepoint(string(r["i"], 8));
    if (!valid_entity(row.entity)) continue;
    d->rows.push_back(std::move(row));
  }
  energy_history_view::receive(std::move(d));
  return msg.taken();
}
#endif

// The rest of a tapped short event (app calendar_feed.detail), the answer to calendar_view's question.
OWN_STACK bool on_calendar_event(Message &msg) {
  if (!msg["view"].is<unsigned>() || msg["view"].as<unsigned>() != calendar_view_id) return msg.answer("Synced");
  calendar_view::detail(msg["view"].as<unsigned>(), msg["c"] | -1, msg["s"] | 0, msg["e"] | 0, string(msg["t"], 128),
                        string(msg["p"], 100), string(msg["n"], 500), is_one(msg["x"]));
  return msg.taken();
}

OWN_STACK bool on_options(Message &msg) {
  if (!msg["view"].is<unsigned>() || msg["view"].as<unsigned>() != options_view_id) return msg.answer("Synced");
  // The names a picker on a light's effects page asked for (options_request), one page per message.
  std::string entity = string(msg["e"], 120);
  if (!valid_entity(entity) || !msg["o"].is<JsonArray>()) return false;
  // Only as many as this screen has memory for, and the room asked for in one go: a list that doubles its way there
  // leaves the heap in pieces, and the allocation that does not fit aborts the firmware instead of failing
  // (effects_page::names_room).
  JsonArray sent = msg["o"].as<JsonArray>();
  const size_t room = effects_page::names_room(heap_room ? heap_room() : 0);
  std::vector<std::string> names;
  names.reserve(std::min(room, static_cast<size_t>(sent.size())));
  for (JsonVariant name : sent) {
    if (names.size() >= room) break;
    std::string text = string(name, 48);
    if (!text.empty()) names.push_back(std::move(text));
  }
  if (options_received) options_received(entity, msg["i"] | 0u, msg["n"] | 1u, std::move(names));
  return msg.taken();
}

// A folder of a player's library (app 0.4.42+, firmware 0.24.0+), the answer to library_request: one page of its items,
// each [number, title, what it can do, icon]. Checked whole before the library takes it.
OWN_STACK bool on_browse(Message &msg) {
  if (!msg["view"].is<unsigned>() || msg["view"].as<unsigned>() != library_view_id) return msg.answer("Synced");
  media_library::Answer answer;
  answer.entity = string(msg["e"], 120);
  if (!valid_entity(answer.entity) || !msg["k"].is<JsonArray>()) return false;
  answer.folder = msg["f"] | 0u;
  answer.title = string(msg["t"], 48);
  answer.page = msg["i"] | 0u;
  answer.pages = std::max(1u, msg["n"] | 1u);
  answer.count = std::min<unsigned>(msg["c"] | 0u, media_library::LIMIT);
  answer.failed = is_one(msg["x"]);
  for (JsonVariant item : items(msg["k"])) {
    if (answer.items.size() >= media_library::LIMIT || !item.is<JsonArray>() || item.size() != 4 ||
        !item[0].is<unsigned>())
      continue;
    media_library::Item next;
    next.token = item[0].as<uint32_t>();
    next.title = string(item[1], 48);
    next.flags = static_cast<uint8_t>(item[2] | 0u);
    next.icon = tile_icon::codepoint(string(item[3], 8));
    if (!next.title.empty()) answer.items.push_back(std::move(next));
  }
  media_library::received(std::move(answer));
  return msg.taken();
}
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
// The app has something to ask of the SD card, or someone has the Storage tab open (docs/STORAGE.md, "The wire"): a
// link, and nothing else. Taken at once; the work is storage_link's own task's.
OWN_STACK bool on_storage(Message &msg) {
  if (!storage_link::knock(string(msg["u"], 240))) return false;
  return msg.taken();
}
#endif

// An answer of the app to a plugin's request (docs/PLUGINS.md, tessera::send): to that plugin, as it came.
OWN_STACK bool on_plugin(Message &msg) {
  const std::string plugin = string(msg["p"], 32);
  if (plugin.empty() || !msg["m"].is<JsonObject>()) return false;
  plugin_host::message(plugin, msg["m"].as<JsonObjectConst>());
  return msg.taken();
}

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
