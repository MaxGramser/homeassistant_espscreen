// The screen until its tiles are there: the mark, what it waits for, and what usually fixes a wait that lasts.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_wifi_status.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The starting screen (firmware 0.2.73+): what the screen waits for in the middle of the page with a spinner under it,
// until the first layout arrives. The first render() makes it and the first layout deletes it, spinner and all.
// Above the text stands the Tessera lockup (firmware 0.3.8+): the mosaic mark beside the name, as the website draws it.
inline const lv_font_t *brand_font = nullptr;
inline const void *brand_mark = nullptr;  // the image's lv_image_dsc_t, from the YAML
// The firmware number, small at the foot of the page whatever the screen says (firmware 0.10.0+).
inline const char *firmware_version = nullptr;
inline lv_obj_t *boot_panel = nullptr, *boot_text = nullptr, *boot_spinner = nullptr, *boot_brand = nullptr,
                *boot_version = nullptr;
// The mark and the name side by side in one box, sized to what they hold. Null where the build has neither.
inline lv_obj_t *boot_brand_create(lv_obj_t *parent) {
  if (!brand_font && !brand_mark) return nullptr;
  auto *box = kit::room(parent);
  int width = 0, height = 0, mark = 0;
  lv_obj_t *image = nullptr;
#if LV_USE_IMAGE
  if (brand_mark) {
    image = lv_image_create(box);
    lv_image_set_src(image, brand_mark);
    theme::as_sign(image);  // the brand's mark is a sign, as the top bar's
    lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
    mark = static_cast<const lv_image_dsc_t *>(brand_mark)->header.w;
    width = mark;
    height = static_cast<const lv_image_dsc_t *>(brand_mark)->header.h;
  }
#endif
  if (brand_font) {
    // The website's wordmark: bold, the letters drawn a little closer together (-0.04 em).
    const int space = -(int) lv_font_get_line_height(brand_font) / 28;
    auto *name = lv_label_create(box);
    lv_obj_add_style(name, theme::style(theme::Paint::ink), 0);
    lv_obj_set_style_text_font(name, brand_font, 0);
    lv_obj_set_style_text_letter_space(name, space, 0);
    lv_label_set_text(name, "tessera");
    lv_point_t size;
    lv_text_get_size(&size, "tessera", brand_font, space, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int gap = mark ? mark / 3 : 0;
    // Centred on the mark, as the website's header lines them up.
    const int line = lv_font_get_line_height(brand_font);
    lv_obj_set_pos(name, width + gap, (std::max(height, line) - line) / 2);
    width += gap + size.x;
    height = std::max(height, line);
  }
  // The mark centred on the name's line too, where that is the taller.
  if (image) lv_obj_set_y(image, (height - (int) static_cast<const lv_image_dsc_t *>(brand_mark)->header.h) / 2);
  lv_obj_set_size(box, width, height);
  return box;
}

// `cover`: over everything on the page, opaque, with the spinner turning ("Preparing pages", firmware 0.3.2+).
// `facts` and `hint` (firmware 0.38.0): small lines under the text, what the screen knows of the step it is on (its
// network, its address, how long it has waited) and, once a step takes long, what usually fixes it.
// `qr` (firmware 0.38.0): what a phone's camera reads under the hint, the hotspot to join on the Wi-Fi problem screen,
// drawn with LVGL's QR code where the board builds it (features/hotspot.yaml, the boards with a hotspot).
inline lv_obj_t *boot_facts = nullptr, *boot_hint = nullptr, *boot_qr = nullptr, *boot_steps = nullptr;
// What a person does next, one line per step, each after a small tile in one of the Tessera mark's colours (firmware
// 0.45.0): what a screen shows while it waits for its first tiles. The lines start under each other and the block
// stands in the middle; a line too long for the glass wraps under its own start. Returns the block, sized.
struct StepsSize {
  int tile, gap, row_gap, widest, width, height;
  std::vector<int> heights;
};

inline StepsSize steps_measure(const std::vector<std::string> &steps, const lv_font_t *font, int width) {
  StepsSize m{};
  const int line = lv_font_get_line_height(font);
  // The tile as tall as a capital, its corners the mark's (11 of 43), a capital's width from the words.
  m.tile = std::max(6, line * 58 / 100);
  m.gap = std::max(6, line * 3 / 5);
  m.row_gap = std::max(4, line * 9 / 20);
  const int room = std::max(40, width - m.tile - m.gap);
  for (size_t i = 0; i < steps.size(); ++i) {
    lv_point_t size;
    lv_text_get_size(&size, steps[i].c_str(), font, 0, 0, room, LV_TEXT_FLAG_NONE);
    m.widest = std::max(m.widest, (int) size.x);
    m.heights.push_back(size.y);
    m.height += size.y + (i + 1 < steps.size() ? m.row_gap : 0);
  }
  m.width = m.tile + m.gap + m.widest;
  return m;
}

inline lv_obj_t *steps_create(lv_obj_t *parent, const std::vector<std::string> &steps, const lv_font_t *font,
                              int width) {
  static constexpr theme::Role marks[] = {theme::MARK_AMBER, theme::MARK_BLUE, theme::MARK_PURPLE, theme::MARK_GREEN};
  const int line = lv_font_get_line_height(font);
  const auto m = steps_measure(steps, font, width);
  const int tile = m.tile, gap = m.gap, row_gap = m.row_gap, widest = m.widest;
  const auto &heights = m.heights;
  auto *box = kit::room(parent);
  int y = 0;
  for (size_t i = 0; i < steps.size(); ++i) {
    auto *mark = kit::box(
        box, {.at = {0, 0, tile, tile}, .ground = theme::mark(theme::hex(marks[i % 4])), .radius = tile * 26 / 100});
    // On the middle of the first line.
    lv_obj_set_pos(mark, 0, y + (line - tile) / 2);
    auto *words = lv_label_create(box);
    lv_obj_add_style(words, theme::style(theme::Paint::ink), 0);
    lv_obj_set_style_text_font(words, font, 0);
    lv_label_set_long_mode(words, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(words, widest);
    lv_label_set_text(words, steps[i].c_str());
    lv_obj_set_pos(words, tile + gap, y);
    y += heights[i] + (i + 1 < steps.size() ? row_gap : 0);
  }
  lv_obj_set_size(box, tile + gap + widest, y);
  return box;
}

// The sizes the starting screen is laid out with on this glass.
struct BootLook {
  int width, height;  // of the glass
  int ring, gap, line_gap, foot;
  int text_width;
  const lv_font_t *font, *note_font;

  int text_height(const std::string &words, const lv_font_t *f) const {
    lv_point_t size;
    lv_text_get_size(&size, words.c_str(), f, 0, 0, text_width, LV_TEXT_FLAG_NONE);
    return size.y;
  }
};

inline BootLook boot_look(lv_obj_t *page) {
  const bool large = ui::large();
  auto *display = lv_obj_get_display(page);
  BootLook k;
  k.width = lv_display_get_horizontal_resolution(display);
  k.height = lv_display_get_vertical_resolution(display);
  k.ring = ui::px(large ? 48 : 32);
  k.gap = ui::px(large ? 24 : 16);
  k.line_gap = ui::px(large ? 8 : 4);
  k.foot = ui::px(large ? 16 : 8);
  k.text_width = ui::round()
                     ? display_shape::workspace(k.width, k.height, std::max(8, std::min(k.width, k.height) / 46)).w
                     : k.width - 2 * lv_obj_get_style_x(room_label, LV_PART_MAIN);
  k.font = watch_font ? watch_font : lv_obj_get_style_text_font(room_label, LV_PART_MAIN);
  k.note_font = small_font ? small_font : k.font;
  return k;
}

inline lv_obj_t *boot_words(const BootLook &k, const lv_font_t *font, theme::Paint paint) {
  auto *label = lv_label_create(boot_panel);
  lv_obj_add_style(label, theme::style(paint), 0);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(label, k.text_width);
  return label;
}

// Its parts, once.
inline void boot_make(lv_obj_t *page, const BootLook &k) {
  if (boot_panel) return;
  boot_panel = kit::room(page, {0, 0, lv_pct(100), lv_pct(100)});
  // The name's place in the drawing order: under the tiles, the cards and an alert.
  lv_obj_move_to_index(boot_panel, lv_obj_get_index(room_label));
  boot_brand = boot_brand_create(boot_panel);
  boot_text = boot_words(k, k.font, theme::Paint::ink);
  boot_facts = boot_words(k, k.note_font, theme::Paint::muted);
  boot_hint = boot_words(k, k.note_font, theme::Paint::ink_soft);
  boot_spinner = spinner_create(boot_panel, k.ring, ui::px(ui::large() ? 5 : 4));
  if (!firmware_version) return;
  boot_version = lv_label_create(boot_panel);
  lv_obj_add_style(boot_version, theme::style(theme::Paint::subtle), 0);
  if (small_font) lv_obj_set_style_text_font(boot_version, small_font, 0);
  lv_label_set_text_fmt(boot_version, "v%s", firmware_version);
  lv_obj_align(boot_version, LV_ALIGN_BOTTOM_MID, 0, -k.foot);
}

// A protocol mismatch is a clear, blocking message, also when an older sender connects after a valid layout. Do not
// leave stale tiles underneath the text or let an invisible control take the user's tap.
inline void boot_cover(bool covers) {
  if (covers) {
    lv_obj_add_flag(boot_panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(boot_panel, theme::color(theme::PAGE), 0);
    lv_obj_set_style_bg_opa(boot_panel, LV_OPA_COVER, 0);
    lv_obj_move_foreground(boot_panel);
    return;
  }
  lv_obj_remove_flag(boot_panel, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_opa(boot_panel, LV_OPA_TRANSP, 0);
  // Back under the tiles after a cover (a layout that stopped on its way): a see-through panel over them would lay its
  // words across the cards.
  if (room_label && lv_obj_get_index(boot_panel) > lv_obj_get_index(room_label))
    lv_obj_move_to_index(boot_panel, lv_obj_get_index(room_label));
}

inline int boot_brand_height() { return boot_brand ? (int) lv_obj_get_style_height(boot_brand, LV_PART_MAIN) : 0; }

// The faces of the text and the steps, and whether the lockup stands over them.
struct BootFaces {
  const lv_font_t *title, *steps;
  bool lockup = true;
};

// The steps a person takes next (firmware 0.45.0) and the text over them in the largest faces that leave the block air
// on this glass, the lockup over them where there is room for it too: words to act on come before the name, so
// the 2.8-inch shows them large without the lockup and the 10.1-inch large with it.
inline BootFaces boot_faces(const BootLook &k, const char *text, const std::vector<std::string> &steps) {
  const lv_font_t *steps_font = control_font ? control_font : k.note_font;
  const BootFaces plain{k.font, steps_font};
  if (steps.empty()) return plain;
  const int lockup = boot_brand ? boot_brand_height() + 2 * k.gap : 0;
  for (const auto &faces : {BootFaces{watch_value_font, k.font, true}, BootFaces{watch_value_font, k.font, false},
                            BootFaces{k.font, steps_font, true}, BootFaces{k.font, steps_font, false}}) {
    if (!faces.title || !faces.steps) continue;
    const auto m = steps_measure(steps, faces.steps, k.text_width);
    const int block = (faces.lockup ? lockup : 0) + k.text_height(text, faces.title) + 2 * k.gap + m.height;
    if (block <= k.height * 3 / 5 && m.width <= k.text_width) return faces;
  }
  return plain;
}

#if LV_USE_QRCODE
// The code to scan, `side` large with a quiet zone of a tenth on every side.
inline void boot_code(const std::string &qr, int side) {
  const int zone = std::max(4, side / 10);
  if (!boot_qr) {
    boot_qr = lv_qrcode_create(boot_panel);
    lv_qrcode_set_dark_color(boot_qr, theme::color(theme::QR_DARK));
    lv_qrcode_set_light_color(boot_qr, theme::color(theme::QR_LIGHT));
    lv_obj_set_style_border_color(boot_qr, theme::color(theme::QR_LIGHT), 0);
  }
  if (lv_obj_get_style_border_width(boot_qr, LV_PART_MAIN) != zone) lv_obj_set_style_border_width(boot_qr, zone, 0);
  lv_qrcode_set_size(boot_qr, side - 2 * zone);
  lv_qrcode_update(boot_qr, qr.data(), qr.size());
}
#endif

// The steps under the text: made again when they change, gone without.
inline void boot_list(const BootLook &k, const std::vector<std::string> &steps, const lv_font_t *font) {
  static std::vector<std::string> shown;
  static const lv_font_t *shown_font = nullptr;
  if (boot_steps && (steps != shown || font != shown_font)) {
    lv_obj_delete(boot_steps);
    boot_steps = nullptr;
  }
  if (!steps.empty() && !boot_steps) boot_steps = steps_create(boot_panel, steps, font, k.text_width);
  shown = steps;
  shown_font = font;
}

// Parts one under the other, in the middle of the page as one block: each as high as it says, `before` under the last.
struct BootStack {
  struct Row {
    lv_obj_t *part;
    int before, height;
  };
  std::array<Row, 7> rows{};
  unsigned count = 0;
  int height = 0;

  void add(lv_obj_t *part, int before, int own) {
    rows[count++] = {part, before, own};
    height += before + own;
  }
  // `head`: a part over them all, `after` above the first.
  void place(lv_obj_t *head, int own, int after) const {
    int top = -(height + (head ? own + after : 0)) / 2;
    if (head) {
      lv_obj_align(head, LV_ALIGN_CENTER, 0, top + own / 2);
      top += own + after;
    }
    for (unsigned i = 0; i < count; ++i) {
      top += rows[i].before;
      lv_obj_align(rows[i].part, LV_ALIGN_CENTER, 0, top + rows[i].height / 2);
      top += rows[i].height;
    }
  }
};

inline void boot_status(lv_obj_t *page, const char *text, bool waiting = true, bool cover = false,
                        const std::string &facts = std::string(), const std::string &hint = std::string(),
                        const std::string &qr = std::string(), const std::vector<std::string> &steps = {}) {
  const BootLook k = boot_look(page);
  boot_make(page, k);
  boot_cover(!waiting || cover);
  if (strcmp(lv_label_get_text(boot_text), text) != 0) lv_label_set_text(boot_text, text);
  if (facts != lv_label_get_text(boot_facts)) lv_label_set_text(boot_facts, facts.c_str());
  if (hint != lv_label_get_text(boot_hint)) lv_label_set_text(boot_hint, hint.c_str());
  if (boot_spinner) set_hidden(boot_spinner, !waiting);
  set_hidden(boot_facts, facts.empty());
  set_hidden(boot_hint, hint.empty());
  const BootFaces faces = boot_faces(k, text, steps);
  if (lv_obj_get_style_text_font(boot_text, LV_PART_MAIN) != faces.title)
    lv_obj_set_style_text_font(boot_text, faces.title, 0);
  boot_list(k, steps, faces.steps);

  // The facts sit close under the text they belong to, the hint a step further. The lockup stands a wider step above:
  // it names the screen, the text and the spinner say what it waits for.
  BootStack stack;
  stack.add(boot_text, 0, k.text_height(text, faces.title));
  if (!facts.empty()) stack.add(boot_facts, k.line_gap, k.text_height(facts, k.note_font));
  if (!hint.empty()) stack.add(boot_hint, k.gap, k.text_height(hint, k.note_font));
  bool lockup = boot_brand && (!boot_steps || faces.lockup);
#if LV_USE_QRCODE
  // As large as the room leaves, at most half the glass's width. Where that leaves too small a code, the lockup goes
  // first.
  if (!qr.empty()) {
    const int foot = boot_version ? 2 * k.foot + lv_obj_get_height(boot_version) : k.gap;
    const int free = k.height - foot - 2 * k.gap - stack.height, brand = boot_brand_height() + 2 * k.gap;
    if (boot_brand && free - brand < ui::px(120)) lockup = false;
    const int side = std::max(ui::px(60), std::min(k.width / 2, free - (boot_brand && lockup ? brand : 0)));
    boot_code(qr, side);
    stack.add(boot_qr, k.gap, side);
  }
  if (boot_qr) set_hidden(boot_qr, qr.empty());
#endif
  if (boot_steps) stack.add(boot_steps, 2 * k.gap, lv_obj_get_style_height(boot_steps, LV_PART_MAIN));
  if (boot_spinner && waiting) stack.add(boot_spinner, k.gap, k.ring);
  if (boot_brand) set_hidden(boot_brand, !lockup);
  stack.place(lockup ? boot_brand : nullptr, lockup ? boot_brand_height() : 0, 2 * k.gap);
  // The version under the block, where the block leaves it room (firmware 0.45.0): a long hint with its spinner on the
  // smallest glass reached into it.
  if (boot_version) {
    const int foot = 2 * k.foot + lv_font_get_line_height(small_font ? small_font : k.font) + k.gap;
    const int block = stack.height + (lockup ? boot_brand_height() + 2 * k.gap : 0);
    set_hidden(boot_version, block / 2 > k.height / 2 - foot);
  }
}

// A connection that left before it said who it was (firmware 0.38.0, ESPHome's api on_client_disconnected): every
// client names itself in its first message after the encrypted handshake, so one without a name never got through it.
// That is Home Assistant (or another ESPHome client) with a key that is not this screen's, and the starting screen says
// so while it waits for Home Assistant. A client that does get in clears it.
SD_GLOBAL std::string turned_away;
inline void client_left(const std::string &name, const std::string &address) {
  if (name.empty() && !address.empty()) turned_away = address;
}

inline void client_came() { turned_away.clear(); }
inline void boot_forget() {
  if (boot_panel) lv_obj_delete(boot_panel);
  boot_panel = boot_text = boot_spinner = boot_brand = boot_version = boot_facts = boot_hint = boot_qr = boot_steps =
      nullptr;
}

// A line of fun under "Preparing pages", about what the page being built holds: a joke is welcome where nothing is at
// stake, and waiting for a screen to load is such a moment. Its first tile of a kind with a line of its own picks it;
// every line only looks, so nobody wonders what the screen is doing to a device.
inline uint16_t prepare_joke(int page) {
  std::array<Placement, TILES_MAX> placement;
  place(model, placement);
  std::array<int, CELLS_MAX> first;
  first.fill(-1);
  for (size_t i = 0; i < model.count; ++i)
    if (placement[i].page == page && placement[i].slot < first.size()) first[placement[i].slot] = (int) i;
  for (int index : first) {
    if (index < 0) continue;
    const auto &t = model.tiles[index];
    const auto d = t.domain();
    if (t.is_clock() || t.is_bedside()) return txt::preparing_clock;
    if (d == Domain::LIGHT) return txt::preparing_light;
    if (d == Domain::MEDIA_PLAYER) return txt::preparing_media;
    if (d == Domain::CAMERA || d == Domain::IMAGE) return txt::preparing_camera;
    if (d == Domain::CLIMATE || d == Domain::WATER_HEATER) return txt::preparing_climate;
    if (d == Domain::WEATHER) return txt::preparing_weather;
    if (d == Domain::COVER) return txt::preparing_cover;
    if (d == Domain::VACUUM) return txt::preparing_vacuum;
    if (d == Domain::SUN) return txt::preparing_sun;
    if (d == Domain::SCENE || d == Domain::SCRIPT || d == Domain::AUTOMATION) return txt::preparing_scene;
    if (d == Domain::SWITCH || d == Domain::INPUT_BOOLEAN || d == Domain::FAN || d == Domain::REMOTE)
      return txt::preparing_switch;
    if (d == Domain::SENSOR || d == Domain::BINARY_SENSOR) return txt::preparing_sensor;
  }
  return txt::preparing_default;
}

inline int next_to_prepare();
// "Preparing pages 3/8" over everything while the pages are built after the first layout (firmware 0.3.2+), with the
// line of fun for the page that is next.
inline void prepare_status() {
  if (!room_label) return;
  const unsigned shown = std::min(preparing.done + 1, std::max(1u, preparing.total));
  const int next = next_to_prepare();
  const std::string text =
      fill(fill(txt::status_preparing_pages, "n", (int) shown), "total", std::to_string(preparing.total)) + "\n" +
      tr(next >= 0 ? prepare_joke(next) : txt::preparing_default);
  boot_status(lv_obj_get_parent(room_label), text.c_str(), true, true);
}

// The network as a line of facts: its name, the signal and the address, as far as the screen has them.
inline std::string network_facts(const wifi_status::Link &link) {
  std::string facts = link.ssid;
  auto add = [&](const std::string &part) {
    if (!part.empty()) facts += (facts.empty() ? "" : " \u00B7 ") + part;
  };
  if (link.connected && link.rssi < 0) add(std::to_string(link.rssi) + " dBm");
  add(link.address);
  return facts;
}

// What keeps the screen off its network, in words (wifi_status::trouble), empty while nothing is known to be wrong.
inline std::string trouble_text(const wifi_status::Link &link) {
  switch (wifi_status::trouble(link)) {
    case wifi_status::Trouble::not_found: return tr(txt::status_wifi_not_found);
    case wifi_status::Trouble::password: return tr(txt::status_wifi_password);
    case wifi_status::Trouble::weak:
      return fill(txt::status_wifi_weak, "dbm", std::to_string(link.seen ? link.seen_rssi : link.reason_rssi));
    case wifi_status::Trouble::failed: return tr(txt::status_wifi_failed);
    default: return std::string();
  }
}

// A network the screen cannot reach, said on the loading screen over everything (firmware 0.19.0, wifi_status.h): what
// is wrong, then what fixes it, the hotspot to join with its password or, without one, the way over USB. Since firmware
// 0.38.0 the network it tries and why that fails stand between the two.
// What a phone's camera reads to join the hotspot: the Wi-Fi QR code every phone knows (WIFI:T:WPA;S:...;P:...;;), with
// the characters it reserves escaped.
inline std::string hotspot_qr(const wifi_status::Problem &wifi) {
  if (!wifi.hotspot || wifi.ssid.empty()) return std::string();
  auto escape = [](const std::string &value) {
    std::string out;
    for (char c : value) {
      if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') out += '\\';
      out += c;
    }
    return out;
  };
  return "WIFI:T:" + std::string(wifi.password.empty() ? "nopass" : "WPA") + ";S:" + escape(wifi.ssid) +
         ";P:" + escape(wifi.password) + ";;";
}

inline std::string wifi_fix_text(const wifi_status::Problem &wifi) {
  return wifi.hotspot
             ? fill(fill(std::string(tr(txt::status_wifi_hotspot)), "name", wifi.ssid), "password", wifi.password)
             : std::string(tr(txt::status_wifi_usb));
}

// The starting screen, step by step (firmware 0.38.0). People asked what the screen is doing while it starts, and the
// screen knows: which network it tries and why that fails, its address once it has one, whether Home Assistant came,
// whether Tessera sent the tiles and how many of them arrived. Every step says itself with what the screen knows of it
// and how long it has been at it, and once a step takes long, what usually fixes it. tick() draws it again as soon as
// any of it changes.
enum class BootStep : uint8_t { wifi, address, home_assistant, tessera, choose, tiles };
// `choose`: Tessera said in its hello that it has no tiles for this screen yet (app 0.4.74+, page_protocol.h), so the
// screen waits for a person, not for a program: it says how its tiles are chosen, step by step.
struct BootView {
  std::string title, facts, hint;
  std::vector<std::string> steps;
};

// Set by every hello: whether Tessera has no tiles for this screen yet. The first tiles of a layout clear it.
inline bool awaiting_tiles = false;
// This screen's name as its YAML gives it (esphome: friendly_name), the one Tessera lists it under.
// How long a step may take before the screen says what usually fixes it.
constexpr uint32_t BOOT_HINT_MS = 30000;
inline BootStep boot_step = BootStep::wifi;
inline uint32_t boot_step_since = 0;
inline std::string elapsed_text(uint32_t ms) {
  const uint32_t seconds = ms / 1000;
  char text[12];
  snprintf(text, sizeof(text), "%u:%02u", (unsigned) (seconds / 60), (unsigned) (seconds % 60));
  return text;
}

inline std::string screen_name() {
#ifndef ESP_SCREEN_HOST
  const auto &friendly = esphome::App.get_friendly_name();
  return (friendly.empty() ? esphome::App.get_name() : friendly).str();
#else
  return std::string();
#endif
}

inline BootView boot_view(uint32_t now) {
  if (passport::missing()) {  // a prebuilt firmware written without its passport: only a cable helps
    BootView view;
    view.title = tr(txt::status_wifi_problem);
    view.hint = tr(txt::status_wifi_usb);
    return view;
  }
  const auto link = wifi_status::link();
  const BootStep step = link.wifi && !link.connected ? (link.joined ? BootStep::address : BootStep::wifi)
                        : !ha_connected()            ? BootStep::home_assistant
                        : transfer.begun             ? BootStep::tiles
                        : awaiting_tiles             ? BootStep::choose
                                                     : BootStep::tessera;
  if (step != boot_step || !boot_step_since) {
    boot_step = step;
    boot_step_since = now ? now : 1;
  }
  const uint32_t waited = now - boot_step_since;
  BootView view;
  if (step == BootStep::choose) {
    // Nothing technical to report: the screen is up and waits for its tiles, chosen in Tessera.
    view.title = tr(txt::status_first_tiles);
    view.steps = {tr(txt::status_first_tiles_open), fill(txt::status_first_tiles_pick, "name", screen_name()),
                  tr(txt::status_first_tiles_save)};
    return view;
  }
  std::vector<std::string> lines;
  if (link.wifi) lines.push_back(network_facts(link));
  std::string status;
  switch (step) {
    case BootStep::wifi:
      view.title = tr(txt::status_wifi_connecting);
      status = trouble_text(link);
      break;
    case BootStep::address: view.title = tr(txt::status_wifi_address); break;
    case BootStep::home_assistant:
      view.title = tr(txt::status_connecting);
      if (!turned_away.empty()) view.hint = fill(txt::status_hint_key, "address", turned_away);
      else if (waited >= BOOT_HINT_MS) view.hint = tr(txt::status_hint_home_assistant);
      break;
    case BootStep::tessera:
      view.title = tr(txt::status_waiting);
      if (waited >= BOOT_HINT_MS) view.hint = tr(txt::status_hint_tessera);
      break;
    case BootStep::choose: break;  // said above, with its steps
    case BootStep::tiles:
      view.title = transfer.expected_tiles
                       ? fill(fill(txt::status_loading_tiles_count, "n", (int) transfer.tiles.count()), "total",
                              std::to_string(transfer.expected_tiles))
                       : std::string(tr(txt::status_loading_tiles));
      break;
  }
  // The time a step takes, once it takes long enough to wonder about (a normal start passes each step in a second).
  // Not on a still glass: a clock that counts seconds would be a print for each of them.
  if (waited >= 3000 && !screen_motion::still()) status += (status.empty() ? "" : " \u00B7 ") + elapsed_text(waited);
  if (!status.empty()) lines.push_back(status);
  for (const auto &line : lines)
    if (!line.empty()) view.facts += (view.facts.empty() ? "" : "\n") + line;
  return view;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
