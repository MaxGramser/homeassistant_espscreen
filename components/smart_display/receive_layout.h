#pragma once
// A layout as the app sends it: a greeting, `begin`, its pages (`page`) and its tiles (receive_tile.h), and `commit`,
// which puts it on the glass; and what changes of it while it stands: names, a page's top bar and sections, one value
// of a bar. docs/PAGES.md has the messages and page_protocol.h the order they come in.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tools/compare_glass.py and
// tests/test_layout_audit.py, whose every tile and card arrives through it.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

inline bool parse_bar_item(JsonVariant value, header_bar::Item &item) {
  if (!value.is<JsonObject>()) return false;
  item.kind = header_bar::kind(string(value["k"], 8));
  if (item.kind == header_bar::Kind::none) return false;
  uint32_t icon = tile_icon::codepoint(string(value["i"], 8));
  item.icon = icon && has_icon_glyph(icon) ? icon : 0;
  item.text = string(value["t"], header_bar::TEXT_BYTES);
  item.epoch = value["e"].is<unsigned>() ? value["e"].as<uint32_t>() : 0;
  item.has_color = header_bar::color(string(value["c"], 8), item.color);
  // The Wi-Fi item that shows only while the signal is weak or gone (firmware 0.38.0), and the battery that shows only
  // while it runs low (firmware 0.41.0).
  item.only_weak = (item.kind == header_bar::Kind::wifi || item.kind == header_bar::Kind::battery) &&
                   value["a"].is<unsigned>() && value["a"].as<unsigned>() == 1;
  item.icon_only = item.kind == header_bar::Kind::plugin && value["o"].is<unsigned>() && value["o"].as<unsigned>() == 1;
  // An entity's item (firmware 0.56.0+): the index of the tile whose card a tap on it opens, one on a page or a tile of
  // the top bar (Tile::BAR_TILE).
  if (value["d"].is<unsigned>() && value["d"].as<unsigned>() < header_bar::DOORBELL_CARD)
    item.card = static_cast<uint16_t>(value["d"].as<unsigned>());
  // A missed ring (module doorbell): its item opens that ring again.
  if (item.kind == header_bar::Kind::ago && value["b"].is<unsigned>() && value["b"].as<unsigned>() == 1)
    item.card = header_bar::DOORBELL_CARD;
  // Until when it stands (`x`, unix time): a missed ring that its automation keeps for a while.
  item.until = value["x"].is<unsigned>() ? value["x"].as<uint32_t>() : 0;
  if (item.kind == header_bar::Kind::ago && item.epoch == 0) return false;
  // A plugin's item names itself: plugin:<plugin>.<item> (docs/PLUGINS.md).
  if (item.kind == header_bar::Kind::plugin && !plugin_key(item.text)) return false;
  return true;
}

inline bool parse_bar(JsonVariant list, header_bar::Bar &out) {
  if (!list.is<JsonArray>() || list.as<JsonArray>().size() > header_bar::MAX_ITEMS) return false;
  for (JsonVariant value : list.as<JsonArray>()) {
    header_bar::Item item;
    if (!parse_bar_item(value, item)) return false;
    out.items[out.count++] = std::move(item);
  }
  out.received = true;
  return true;
}

// The app greets: it gets a session, and the screen hears what the app can do.
OWN_STACK bool on_hello(Message &msg) {
  uint64_t request;
  if (!page_protocol::key(string(msg["request"]), request)) return false;
  // Tessera says whether it has tiles for this screen yet (app 0.4.74+): without, the starting screen asks for them.
  awaiting_tiles = yes(msg["empty"]);
  // What the app reads besides (its `features`): "pictures", every picture asked as one question (picture_question.h).
  // An older app says nothing, and gets the fields it reads.
  app_reads_questions = app_paints_words = false;
  for (JsonVariant feature : items(msg["features"]))
    if (feature.is<const char *>()) {
      const std::string name(feature.as<const char *>());
      if (name == "pictures") app_reads_questions = true;
      if (name == "words_shade") app_paints_words = true;
    }
  const uint64_t random = (uint64_t{esphome::random_uint32()} << 32) | esphome::random_uint32();
  return msg.answer("Session:" + protocol_key(transfer.grant(request, random)));
}

// What locks (docs/LOCK.md): `on` the whole screen after standby, `pages` the ids of the pages that ask the code. The
// code itself never comes this way (the action set_lock_code).
OWN_STACK bool on_lock(Message &msg) {
  if (!msg["on"].is<unsigned>() || !msg["pages"].is<JsonArray>()) return false;
  std::vector<uint64_t> pages;
  for (JsonVariant value : items(msg["pages"])) {
    uint64_t id;
    if (!page_protocol::key(string(value), id)) return false;
    pages.push_back(id);
  }
  lock_view::choose(is_one(msg["on"]), std::move(pages));
  return msg.taken();
}

// A new layout starts: how the glass hangs, its grid, how many pages and tiles come, and how the house writes numbers.
// The way the glass is to hang and the grid the layout is counted on (firmware 0.53.0+, the hello's "grids"): an app
// that sends neither means the way and the grid the screen has. Glass that is not square stands up or lies down with
// the grid of that way; a square screen hangs as it is, its Rotation setting turns it without a new grid. A grid that
// way of the glass cannot take is refused whole, before anything changes.
OWN_STACK bool on_begin(Message &msg) {
  bool upright = canvas_upright;
  if (!msg["upright"].isNull()) {
    if (!msg["upright"].is<bool>()) return false;
    if (!square_glass) upright = msg["upright"].as<bool>();
  }
  Grid target = upright == canvas_upright ? grid : chosen_grids[upright ? 1 : 0];
  if (!msg["grid"].isNull()) {
    auto cells = msg["grid"].as<JsonArray>();
    if (cells.isNull() || cells.size() != 2 || !cells[0].is<unsigned>() || !cells[1].is<unsigned>() ||
        !GRID_RANGES[upright ? 1 : 0].takes(cells[0].as<unsigned>(), cells[1].as<unsigned>())) {
      return msg.refuse("Error: grid");
    }
    target = Grid{cells[0].as<unsigned>(), cells[1].as<unsigned>()};
  }
  const bool regridded = upright != canvas_upright || target.columns != grid.columns || target.rows != grid.rows;
  if (!msg["tiles"].is<unsigned>() || !msg["pages"].is<unsigned>() || !msg["home"].is<unsigned>() ||
      !msg["title"].is<const char *>() || msg["title"].as<std::string>().size() > 96 ||
      msg["pages"].as<unsigned>() == 0 || msg["pages"].as<unsigned>() > target.pages() ||
      msg["tiles"].as<unsigned>() > target.max_tiles() || msg["home"].as<unsigned>() >= msg["pages"].as<unsigned>() ||
      !msg["keepalive"].is<unsigned>() || msg["keepalive"].as<unsigned>() < 5 || msg["keepalive"].as<unsigned>() > 3600)
    return false;
  const bool was_active = transfer.whole(model.ready());
  auto candidate = transfer;
  const auto begin = candidate.begin(msg.revision, msg["pages"].as<unsigned>(), msg["tiles"].as<unsigned>());
  if (begin == page_protocol::Begin::reject) return false;
  const bool was_problem = protocol_problem != ProtocolProblem::none;
  if (begin == page_protocol::Begin::unchanged && !regridded) {
    transfer = candidate;
    protocol_problem = ProtocolProblem::none;
    last_received = esphome::millis();
    keepalive_seconds = msg["keepalive"].as<unsigned>();
    if (was_problem) refresh_all(redraw_log::Why::protocol_problem_over);
    return msg.answer("Synced");
  }
  if (upright != canvas_upright) {
    // The other way round: the grid it is given that way is kept with it, and the screen starts again (hang).
    chosen_grids[upright ? 1 : 0] = target;
    save_grids();
    hang(upright);
    return msg.answer("Restarting");
  }
  if (was_active && shown_page && *shown_page >= 0 &&
      static_cast<size_t>(*shown_page) < model.page_data.records.size()) {
    previous_page_id = model.page_data.records[*shown_page].id;
    had_previous_page = true;
  }
  // A new grid takes new cards: what was open closes first, as for any new layout, and the old layout goes with the
  // cards it was drawn on (model.begin below replaces it).
  if (regridded) {
    cancel_layout_input();
    regrid(target.columns, target.rows);
  }
  if (!model.begin(msg["tiles"].as<unsigned>(), msg["pages"].as<unsigned>(), string(msg["title"], 96),
                   [] { cancel_layout_input(); })) {
    // The layout of the old grid cannot stay on the new one: the screen says it has none (the refusal stays).
    if (regridded) {
      const std::string refusal = model.refusal;
      model.begin(0, 1, "");
      model.refusal = refusal;
      transfer.begun = false;
    }
    refresh_all(redraw_log::Why::layout_refused);
    return msg.refuse(model.refusal.empty() ? "Error: layout" : model.refusal);
  }
  transfer = candidate;
  protocol_problem = ProtocolProblem::none;
  last_received = esphome::millis();
  keepalive_seconds = msg["keepalive"].as<unsigned>();
  model.page_data.home = msg["home"].as<unsigned>();
  inbox = string(msg["inbox"], 160);
  layout_rev = protocol_key(msg.revision);
  if (msg["clock_24h"].is<bool>()) settings_screen::set("clock_24h", msg["clock_24h"].as<bool>() ? 1 : 0);
  uint32_t numbers = screen_text_numbers();
  const int style =
      msg["numbers"].is<const char *>() ? screen_text::number_style_of(msg["numbers"].as<std::string>()) : -1;
  if (style >= 0) numbers = (numbers & ~0xFu) | static_cast<unsigned>(style);
  if (msg["group_min"].is<unsigned>() && msg["group_min"].as<unsigned>() >= 1 && msg["group_min"].as<unsigned>() <= 2)
    numbers = (numbers & ~0x30u) | (msg["group_min"].as<unsigned>() << 4);
  if (msg["percent_space"].is<bool>())
    numbers = (numbers & ~0xC0u) | ((msg["percent_space"].as<bool>() ? 2u : 1u) << 6);
  if (numbers != screen_text_numbers()) {
    screen_text_numbers(numbers);
    numbers_preference.save(&numbers);
  }
  refresh_all(redraw_log::Why::new_layout);
  return msg.answer("Loading tiles");
}

// Titles, names and grounds alone, of a layout that stays as it is.
OWN_STACK bool on_appearance(Message &msg) {
  uint64_t base;
  if (!transfer.whole(model.ready()) || !page_protocol::key(string(msg["base"]), base) || !transfer.matches(base) ||
      !msg["title"].is<const char *>() || msg["title"].as<std::string>().size() > 96 || !msg["pages"].is<JsonArray>() ||
      !msg["tiles"].is<JsonArray>())
    return false;
  const auto pages = msg["pages"].as<JsonArray>(), tiles = msg["tiles"].as<JsonArray>();
  if (pages.size() > page_protocol::MAX_PAGES || tiles.size() > page_protocol::MAX_TILES) return false;
  TileSet seen_tiles;
  uint32_t seen_pages = 0;
  // Validate the complete bounded edit before touching the sole live model. The JSON document is the staging area, not
  // a second set of tile records.
  for (JsonVariant item : pages) {
    if (!item.is<JsonObject>() || !item["p"].is<unsigned>() || !item["title"].is<const char *>()) return false;
    const unsigned page = item["p"].as<unsigned>();
    if (page >= model.page_data.records.size() || (seen_pages & (uint32_t{1} << page)) ||
        item["title"].as<std::string>().size() > 96)
      return false;
    seen_pages |= uint32_t{1} << page;
  }
  for (JsonVariant item : tiles) {
    if (!item.is<JsonObject>() || !item["i"].is<unsigned>() || !item["name"].is<const char *>() ||
        !item["background"].is<const char *>())
      return false;
    const unsigned index = item["i"].as<unsigned>();
    if (index >= model.count || seen_tiles.test(index) || item["name"].as<std::string>().size() > 80 ||
        item["background"].as<std::string>().size() > 16)
      return false;
    seen_tiles.set(index);
  }
  const std::string title = string(msg["title"], 96);
  model.title = title;
  for (JsonVariant item : pages) model.page_data.records[item["p"].as<unsigned>()].title = string(item["title"], 96);
  transfer.revision = msg.revision;
  layout_rev = protocol_key(msg.revision);
  for (JsonVariant item : tiles) {
    const unsigned index = item["i"].as<unsigned>();
    auto &tile = model.tiles[index];
    const std::string name = string(item["name"], 80);
    // A key's name stands under it on its clock, which draws it (firmware 0.8.0+).
    if (tile.is_key() && name != tile.name) refresh_tile(tile.parent, redraw_log::TileWhy::appearance);
    tile.name = name;
    const std::string background = string(item["background"], 16);
    tile.background = tile_palette::color(background);
    tile.transparent = tile_palette::transparent(background);
    refresh_tile(index, redraw_log::TileWhy::appearance);
    if (active_index == static_cast<int>(index)) detail_update(tile);
    refresh_detail(index);
  }
  last_received = esphome::millis();
  refresh_header_only();
  return msg.answer("Synced");
}

// The app is there; it hears whether this screen has its layout.
OWN_STACK bool on_ping(Message &msg) {
  last_received = esphome::millis();
  return msg.answer(transfer.whole(model.ready()) ? "Synced" : "Resend needed");
}
#ifdef SD_MOD_SECTIONS
// Its sections (docs/PAGES.md "Sections"): [column, row, columns, rows, icon, title, summary, options] each, checked
// whole against the grid before the page is taken; a page whose blocks leave the grid or cover each other is refused.
OWN_STACK bool read_sections(JsonVariant list, decltype(page_protocol::Page::sections) &out) {
  if (!list.is<JsonArray>() || list.as<JsonArray>().size() > section_layout::MAX) return false;
  // Exactly its room: a page's sections stay inside the chip as long as the layout (tile_catalogue::SECTION_BYTES).
  out.reserve(list.as<JsonArray>().size());
  for (JsonVariant item : list.as<JsonArray>()) {
    if (!item.is<JsonArray>() || item.as<JsonArray>().size() < 6) return false;
    JsonArray fields = item.as<JsonArray>();
    for (size_t i = 0; i < 4; ++i)
      if (!fields[i].is<unsigned>() || fields[i].as<unsigned>() > section_layout::DIM) return false;
    section_layout::Section section;
    section.column = uint8_t(fields[0].as<unsigned>());
    section.row = uint8_t(fields[1].as<unsigned>());
    section.columns = uint8_t(fields[2].as<unsigned>());
    section.rows = uint8_t(fields[3].as<unsigned>());
    section.icon = tile_icon::codepoint(string(fields[4], 8));
    section.title = string(fields[5], section_layout::TITLE_BYTES);
    if (fields.size() > 6) section.summary = string(fields[6], section_layout::SUMMARY_BYTES);
    // Its options as bits (8th field): 1 the panel in contrast.
    if (fields.size() > 7 && fields[7].is<unsigned>()) {
      section.contrast = (fields[7].as<unsigned>() & 1) != 0;
      // 2: its tiles follow the contrast, the whole section in the other look.
      section.follow = section.contrast && (fields[7].as<unsigned>() & 2) != 0;
      // 4: the console at the page's top, 8: the widget column at its side.
      if (fields[7].as<unsigned>() & 4) section.kind = section_layout::Kind::CONSOLE;
      else if (fields[7].as<unsigned>() & 8) section.kind = section_layout::Kind::WIDGETS;
      section.light = (fields[7].as<unsigned>() & 16) != 0;  // the console on a light ground
    }
    out.push_back(std::move(section));
  }
  return section_layout::valid(out, grid.columns, grid.rows);
}
#endif

// A page of a new layout: its bar, its sections, and how it is reached.
OWN_STACK bool on_page(Message &msg) {
  if (!msg["p"].is<unsigned>() || msg["p"].as<unsigned>() >= model.page_data.records.size()) return false;
  const unsigned index = msg["p"].as<unsigned>();
  if (transfer.active || transfer.received_page(index)) return false;
  page_protocol::Page next;
  if (!parse_bar(msg["items"], next.bar)) return false;
  if (!page_protocol::key(string(msg["id"]), next.id) || !msg["home_control"].is<bool>() ||
      !msg["excluded"].is<bool>() || !msg["title"].is<const char *>() || msg["title"].as<std::string>().size() > 96)
    return false;
  for (size_t i = 0; i < model.page_data.records.size(); ++i)
    if (transfer.received_page(i) && model.page_data.records[i].id == next.id) return false;
  next.title = string(msg["title"], 96);
  next.home_control = msg["home_control"].as<bool>();
  next.excluded = msg["excluded"].as<bool>();
  if (msg["dock"].is<bool>()) next.dock = msg["dock"].as<bool>();
  // The icon its page settings chose, else the one the app finds for it (docs/PAGES.md, "The Dock").
  for (const char *key : {"icon", "dock_icon"})
    if (!next.icon && msg[key].is<const char *>()) next.icon = tile_icon::codepoint(msg[key].as<std::string>());
#ifdef SD_MOD_SECTIONS
  if (!msg["sections"].isNull() && !read_sections(msg["sections"], next.sections)) return msg.refuse("Error: sections");
#endif
  if (!transfer.page(index)) return false;
  model.page_data.records[index] = std::move(next);
  last_received = esphome::millis();
  return msg.answer("Loading tiles");
}

// A page's top bar anew.
OWN_STACK bool on_bar(Message &msg) {
  if (!transfer.active || !msg["p"].is<unsigned>() || msg["p"].as<unsigned>() >= model.page_data.records.size())
    return false;
  const unsigned index = msg["p"].as<unsigned>();
  header_bar::Bar next;
  if (!parse_bar(msg["items"], next)) return false;
  auto &current = model.page_data.records[index].bar;
  bool same = current.count == next.count;
  for (size_t i = 0; same && i < current.count; ++i) same = current.items[i] == next.items[i];
  current = std::move(next);
  if (!same && shown_page && *shown_page == static_cast<int>(index)) refresh_header_only();
  return msg.synced();
}

// One item of the bar anew, on every page that shows it.
OWN_STACK bool on_bar_value(Message &msg) {
  if (!transfer.active || !msg["targets"].is<JsonArray>()) return false;
  const auto targets = msg["targets"].as<JsonArray>();
  if (targets.size() == 0 || targets.size() > page_protocol::MAX_PAGES * header_bar::MAX_ITEMS) return false;
  header_bar::Item item;
  if (!parse_bar_item(msg["item"], item)) return false;
  // A target is page * stride + index: six, or what the app says it numbered by (`w`, app 0.4.57+, to a screen whose
  // hello said it takes more items), so an app and a screen of different ages still mean the same slot.
  const unsigned stride = msg["w"].is<unsigned>() ? msg["w"].as<unsigned>() : header_bar::WIRE_ITEMS;
  if (stride < 1 || stride > header_bar::MAX_ITEMS) return false;
  std::bitset<page_protocol::MAX_PAGES * header_bar::MAX_ITEMS> seen;
  // Validate every destination before changing any page. No staging copy of the page bars or additional persistent
  // firmware storage is needed.
  for (JsonVariant value : targets) {
    if (!value.is<unsigned>()) return false;
    const unsigned target = value.as<unsigned>();
    const unsigned page = target / stride, index = target % stride;
    if (page >= model.page_data.records.size() || index >= model.page_data.records[page].bar.count ||
        target >= seen.size() || seen.test(target))
      return false;
    seen.set(target);
  }
  bool visible_changed = false;
  for (JsonVariant value : targets) {
    const unsigned target = value.as<unsigned>();
    const unsigned page = target / stride, index = target % stride;
    auto &current = model.page_data.records[page].bar.items[index];
    if (!(current == item)) {
      current = item;
      visible_changed |= shown_page && *shown_page == static_cast<int>(page);
    }
  }
  if (visible_changed) refresh_header_only();
  return msg.synced();
}
#ifdef SD_MOD_SECTIONS
// A page's section summaries anew (`t`, one text per section, in its order), as their entities change.
OWN_STACK bool on_sums(Message &msg) {
  if (!transfer.active || !msg["p"].is<unsigned>() || msg["p"].as<unsigned>() >= model.page_data.records.size() ||
      !msg["t"].is<JsonArray>())
    return false;
  const unsigned index = msg["p"].as<unsigned>();
  auto &sections = model.page_data.records[index].sections;
  if (msg["t"].as<JsonArray>().size() != sections.size()) return false;
  size_t i = 0;
  for (JsonVariant text : items(msg["t"])) sections[i++].summary = string(text, section_layout::SUMMARY_BYTES);
  ::sections::summaries(int(index));
  return msg.synced();
}
#endif

// The layout is here: the screen shows it.
OWN_STACK bool on_commit(Message &msg) {
  // A retried commit with a new sequence acknowledges the same document. It must not navigate back to the page shown
  // before the transfer.
  if (transfer.whole(model.ready())) return msg.synced();
  // Every key stands under a bedside clock of this layout (firmware 0.8.0+): a key of anything else has no place.
  for (size_t i = 0; i < model.count; ++i)
    if (model.tiles[i].is_key() &&
        (static_cast<size_t>(model.tiles[i].parent) >= model.count ||
         !model.tiles[model.tiles[i].parent].is_bedside() || !model.tiles[model.tiles[i].parent].full)) {
      return msg.refuse("Error: incomplete layout");
    }
  if (!transfer.commit()) return msg.refuse("Error: incomplete layout");
  model.configured = true;
  if (shown_page) *shown_page = model.page_data.restore(previous_page_id, had_previous_page);
  if (layout_changed) layout_changed();
  // A new layout takes the whole glass: on a glass of ink one whole print, at once, also where no pages are built ahead
  // (one page, no room for kept pages) and on a glass that prints on the minute (paper_print.h).
  glass_moment::whole(esphome::millis());
  prepare_start();  // every other page built ahead (firmware 0.3.2+)
  last_received = esphome::millis();
  // The room is sampled once this layout has settled (tile_memory::SETTLE_MS, firmware 0.51.0).
  layout_landed_at = std::max<uint32_t>(1, last_received);
  refresh_all(redraw_log::Why::layout_complete);
#ifdef USE_ESP32
  // Building every tile inside the API's call is the deepest the loop task goes; this is the figure the
  // loop_task_stack_size in hardware/esp-idf.yaml is sized from (firmware 0.3.1+).
  loop_stack::report("layout applied, ", (unsigned) uxTaskGetStackHighWaterMark(nullptr));
#endif
  return msg.answer("Synced");
}

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
