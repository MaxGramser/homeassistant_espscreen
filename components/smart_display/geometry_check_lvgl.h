// A check of the real glass: every card's parts inside it and clear of each other, by LVGL's own coordinates.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: diagnostics/run_ui_test.py asks for it.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- What is asked of two boxes
namespace geometry {
inline bool shown(const lv_obj_t *o) { return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }
inline lv_area_t area(const lv_obj_t *o) {
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  return a;
}

inline bool across(const lv_area_t &a, const lv_area_t &room) { return a.x1 >= room.x1 && a.x2 <= room.x2; }
inline bool upright(const lv_area_t &a, const lv_area_t &room) { return a.y1 >= room.y1 && a.y2 <= room.y2; }
inline bool inside(const lv_area_t &a, const lv_area_t &room) { return across(a, room) && upright(a, room); }
inline bool apart(const lv_area_t &a, const lv_area_t &b) {
  return a.x2 < b.x1 || b.x2 < a.x1 || a.y2 < b.y1 || b.y2 < a.y1;
}

inline bool centred(const lv_area_t &a, const lv_area_t &room) {
  return std::abs(a.x1 + a.x2 - room.x1 - room.x2) <= 1;
}
}  // namespace geometry

// One card on the glass, by LVGL's own coordinates: its padding and the metrics of the fonts it really has.
struct TileCheck {
  Widgets &w;
  const Tile *const tile = w.index < model.count ? &model.tiles[w.index] : nullptr;
  const lv_area_t card = geometry::area(w.tile), title = geometry::area(w.title), value = geometry::area(w.value),
                  circle = geometry::area(w.circle), content = room(w.tile);
  // A camera's or a map's picture fills the card (render_camera_card): its name, if any, stands at the bottom on the
  // picture and the state line, the icon and the parts are hidden, so only the name's place is checked here.
  const bool picture = tile && (tile->live() || tile->is_map()) && w.drawn == Drawn::TALL;
  const bool custom = !geometry::shown(w.title) || picture;  // it draws itself instead of its name and value
  const bool tall = tile && tile->row_span() > 1 && !w.full;
  const bool extended = !picture && tall && (w.drawn == Drawn::TALL || w.drawn == Drawn::COVER_TILT);
  const bool has_value = geometry::shown(w.value), has_slider = geometry::shown(w.slider);
  bool fits = true;

  static lv_area_t room(const lv_obj_t *o) {
    lv_area_t a;
    lv_obj_get_content_coords(o, &a);
    return a;
  }
  void must(bool ok) { fits = fits && ok; }
  // A fault of its own: said in the log with where the box stands and where it should.
  void must(bool ok, const char *what, const lv_area_t &a, const lv_area_t &in) {
    if (!ok)
      ESP_LOGE("ui_test", "%s FAIL slot=%u mode=%s panel=%s box=%d,%d..%d,%d room=%d,%d..%d,%d", what,
               (unsigned) w.index, name_of(w.drawn), w.panel_mode.c_str(), (int) a.x1, (int) a.y1, (int) a.x2,
               (int) a.y2, (int) in.x1, (int) in.y1, (int) in.x2, (int) in.y2);
    must(ok);
  }

  // ---- The card in its page

  void check_height() {
    if (!tile || tile->height <= 1 || !tile_grid) return;
    const int gap = lv_obj_get_style_pad_row(tile_grid, LV_PART_MAIN), rows = (int) grid.rows,
              span = (int) tile->row_span();
    const int cell = (lv_obj_get_content_height(tile_grid) - (rows - 1) * gap) / rows;
    must(std::abs(lv_obj_get_height(w.tile) - (span * cell + (span - 1) * gap)) <= 2, "Tall card height", card,
         content);
  }

  // A wide card is its cells of the row plus the gaps between them: two, or a span's own (a 3 x 2).
  void check_width() {
    if (!w.wide || w.full || grid.columns <= 1 || !tile_grid) return;
    const int gap = lv_obj_get_style_pad_column(tile_grid, LV_PART_MAIN), columns = (int) grid.columns,
              span = tile ? (int) tile->column_span() : 2;
    // The columns' free units: LVGL shares the room exactly and rounds each track, so the sum is rounded once.
    const int free = lv_obj_get_content_width(tile_grid) - (columns - 1) * gap;
    const int expected = (span * free + columns / 2) / columns + (span - 1) * gap;
    must(std::abs(lv_obj_get_width(w.tile) - expected) <= 1, "Wide width", card, content);
  }

  void check_neighbours() {
    for (const auto &other : widgets) {
      if (other.tile == w.tile || !geometry::shown(other.tile)) continue;
      const lv_area_t theirs = geometry::area(other.tile);
      // A bedside clock's keys lie on its card (firmware 0.8.0+): inside it, never over each other.
      if (w.key && other.full) must(geometry::inside(card, theirs), "Key outside its clock", card, theirs);
      else if (w.full && other.key) must(geometry::inside(theirs, card), "Key outside its clock", theirs, card);
      else must(geometry::apart(card, theirs), "Card overlap", card, theirs);
    }
  }

  // Every card lies inside the tile area, a full card reaches its end, and the area stays clear of the page bar and
  // keeps the side margin at the bottom of the screen (firmware 0.2.69+ moves the rows without the bar).
  void check_place() {
    const lv_obj_t *const cells = lv_obj_get_parent(w.tile);
    const lv_area_t area = geometry::area(cells), screen = geometry::area(lv_obj_get_parent(cells));
    // The margin is the grid's padding now, and LVGL's lv_obj_get_x() reports a cell without it.
    const int end = screen.y2 - grid_margin;
    bool placed = geometry::upright(card, area) && area.y2 <= end && (!w.full || card.y2 == area.y2);
    if (applied_foot == Foot::NONE) placed = placed && area.y2 >= end - 3;
    else if (applied_foot == Foot::BAR && nav_next) placed = placed && area.y2 < geometry::area(nav_next).y1;
    must(placed, "Card place", card, area);
  }

  // ---- The name, the value and the icon, by the form the card has

  // The parts a card draws itself, each of them handed to `ask`; not the fill a large player lays under them.
  template <typename Ask>
  void each_part(Ask ask) const {
    for (auto *part : w.parts)
      if (geometry::shown(part) && !(w.drawn == Drawn::MEDIA_LARGE && part == w.parts[media_part::FILL])) ask(part);
  }

  // A centred stack: a built-in action, or an on/off card with its switch under the name.
  void check_stack() {
    int bottom = has_value ? value.y2 : title.y2;
    if (geometry::shown(w.panel)) {
      const lv_area_t panel = geometry::area(w.panel);
      must(panel.y1 > bottom && geometry::across(panel, content) && panel.y2 <= content.y2 &&
           geometry::centred(panel, content));
      bottom = panel.y2;
    }
    must(geometry::across(circle, content) && circle.y1 >= content.y1 && circle.y2 < title.y1);
    must(geometry::across(title, content) && bottom <= content.y2);
    if (has_value) must(geometry::across(value, content) && title.y2 < value.y1);
    must(geometry::centred(circle, content) && geometry::centred(title, content) &&
         std::abs(circle.y1 + bottom - content.y1 - content.y2) <= 1);
  }

  // A tall card: the icon, the name and the value at the top, its parts and its controls under them.
  void check_tall() {
    must(geometry::inside(title, content));
    if (has_value) must(title.y2 < value.y1 && geometry::across(value, content) && value.y2 <= content.y2);
    must(circle.x1 >= content.x1 && circle.x2 < title.x1 && geometry::upright(circle, content));
    const int head_right = has_value ? std::max(title.x2, value.x2) : title.x2;
    each_part([&](const lv_obj_t *part) {
      const lv_area_t a = geometry::area(part);
      // Under the heading, or wholly right of it (a player's volume standing at the card's right, media_standing).
      must(geometry::inside(a, content) && (a.x1 > head_right || a.y1 > std::max(title.y2, value.y2)));
      if (geometry::shown(w.panel)) must(geometry::apart(a, geometry::area(w.panel)));
    });
  }

  // A large player: every part inside the card, the words apart from the keys beside them and from the head
  // (media_large.h).
  void check_large_player() {
    must(geometry::across(title, content) && title.y1 >= content.y1);
    each_part([&](const lv_obj_t *part) {
      const lv_area_t a = geometry::area(part);
      must(geometry::inside(a, content) && (a.x1 > title.x2 || a.y1 > title.y2));
      each_part([&](const lv_obj_t *other) {
        if (other != part) must(geometry::apart(a, geometry::area(other)));
      });
    });
  }

  void check_slider() {
    if (!has_slider) return;
    const lv_area_t track = geometry::area(w.slider);
    must(value.y2 < track.y1 && track.y2 <= content.y2);
  }

  // A card over the whole page: the name above the state, a slider or the controls below them.
  void check_full() {
    must(geometry::across(title, content) && geometry::across(value, content));
    must(title.y1 >= content.y1 && title.y2 < value.y1 && value.y2 <= content.y2);
    must(geometry::inside(circle, content));
    check_slider();
  }

  // A card of one row. The value stands under the name, or beside it on a card whose room is too low for two lines
  // (one_line: a strip card on a short cell, a card in a section one row high).
  void check_row() {
    const bool big_value = tile && tile->display == "watch";
    must(geometry::across(title, content) && geometry::across(value, content));
    must(title.y2 < value.y1 || title.x2 < value.x1);
    // A big value on a short cell may end its line in the padding, never past the border. It stands under the name on
    // every cell (render_slot's watch block, firmware 0.35.0).
    must(value.y2 <= (big_value ? card.y2 - 1 : content.y2));
    check_slider();
    if (geometry::shown(w.circle)) check_icon(big_value);
    if (geometry::shown(w.unit)) check_unit();
  }

  // The circle may stand in the card's padding on a short cell (head_row), never past its border. It stands beside the
  // name on a cell of the usual height and above it on a tall one, where the card stacks (a ten-inch standing up gives
  // a cell twice the look's height), so both count as in place.
  void check_icon(bool big_value) {
    const int track = has_slider ? (int) geometry::area(w.slider).y1 : 0;
    const bool beside = circle.x2 < title.x1, above = circle.y2 <= title.y1 && circle.x2 <= content.x2;
    must(circle.x1 >= content.x1 && (beside || above) && circle.y1 > card.y1 &&
             circle.y2 < (has_slider ? track : (int) card.y2),
         "Icon bounds", circle, content);
    const bool graph = geometry::shown(w.extra) && w.drawn == Drawn::GRAPH;
    if (big_value || graph || (!has_slider && ui::large())) return;
    // The icon and the two lines share one middle: of the card, or of what the slider leaves.
    const int bottom = has_slider ? track - ui::px(ui::large() ? 6 : 3) - 1 : (int) content.y2;
    const int middle = content.y1 + bottom;
    must(std::abs(circle.y1 + circle.y2 - middle) <= 2 && std::abs(title.y1 + value.y2 - middle) <= 2);
  }

  // A large value's unit sits under the name beside the number; a navigation tile's chevron beside both.
  void check_unit() {
    const lv_area_t unit = geometry::area(w.unit);
    const bool chevron = tile && tile->is_page();
    must(value.x2 < unit.x1 && unit.x2 <= content.x2 && geometry::upright(unit, content));
    must(chevron ? title.x2 < unit.x1 : unit.y1 > title.y2);
  }

  void check_words() {
    // A clock hides the name, which keeps the alignment of whatever the card showed before (firmware 0.3.2): only a
    // name on the card says that it stacks.
    const bool stack = tall && lv_obj_get_style_text_align(w.title, LV_PART_MAIN) == LV_TEXT_ALIGN_CENTER;
    if (picture) {
      if (geometry::shown(w.title)) must(geometry::inside(title, content), "Picture name", title, content);
    } else if (custom) {
      if (extended) check_tall();
    } else if (stack) check_stack();
    else if (extended) check_tall();
    else if (w.drawn == Drawn::MEDIA_LARGE) check_large_player();
    else if (w.full) check_full();
    else check_row();
  }

  // ---- What else stands on the card

  // Direct controls stay inside the card, right of the name and status or under them, and inside their panel.
  void check_panel() {
    if (!geometry::shown(w.panel)) return;
    const lv_area_t panel = geometry::area(w.panel);
    const bool under = value.y2 < panel.y1, beside = title.x2 < panel.x1 && value.x2 < panel.x1;
    bool ok = geometry::inside(panel, content) && (custom || (w.full || extended ? under : beside));
    for (uint32_t i = 0; i < lv_obj_get_child_count(w.panel); ++i) {
      const lv_obj_t *const child = lv_obj_get_child(w.panel, i);
      if (geometry::shown(child)) ok = ok && geometry::inside(geometry::area(child), panel);
    }
    must(ok, "Panel bounds", panel, content);
  }

  // The parts that are held to the card's border instead of its content area. A dial's ticks are strokes standing on
  // its rim, and half a stroke's width falls outside the circle it marks: on a short cell the dial fills the content
  // exactly and that half reaches into the padding, the way the icon circle may. A clock's digits are placed by their
  // glyphs (firmware 0.3.6+), so the empty top and bottom of a big font's line box may stand there too. The calendar's
  // canvas covers the whole card and paints its plan in the content's coordinates (calendar_view.cpp), and a face of
  // the clock library takes the card with its corners, as the screensaver's take the glass.
  bool fills_card() const {
    switch (w.drawn) {
      case Drawn::ANALOG_DATE:
      case Drawn::CALENDAR:
      case Drawn::ANALOG:
      case Drawn::CALM:
      case Drawn::FLIP:
      case Drawn::DIGITAL:
      case Drawn::BEDSIDE:
      case Drawn::LIBRARY: return true;
      default: return false;
    }
  }

  // Custom parts stay inside the card; a graph never runs into the text.
  void check_parts() {
    if (!geometry::shown(w.extra)) return;
    must(geometry::inside(geometry::area(w.extra), content), "Extra bounds", geometry::area(w.extra), content);
    const lv_area_t &room = fills_card() ? card : content;
    for (auto *p : w.parts) {
      if (!geometry::shown(p)) continue;
      lv_area_t part = geometry::area(p);
      // The bedside clock's digits count by their glyphs: a font's line box keeps room above the digits that on a 350
      // px face is taller than the card's padding, and nothing is drawn there.
      if (w.drawn == Drawn::BEDSIDE && (p == w.parts[0] || p == w.parts[1])) {
        int top, h;
        digit_box(bedside_digits(), top, h);
        part.y1 += top;
        part.y2 = part.y1 + h - 1;
      }
      must(geometry::inside(part, room), "Part bounds", part, room);
      if (w.drawn == Drawn::GRAPH && !custom) must(w.wide && !w.full ? part.x1 > value.x2 : part.y1 > value.y2);
    }
  }

  // The board's bedside digits fit its page in one of the three arrangements (bedside_digits,
  // looks/shared/digits.yaml).
  void check_bedside() {
    if (w.drawn != Drawn::BEDSIDE || !tile) return;
    const auto l = bedside_layout(content_width(w), content_height(w), lv_obj_get_style_space_top(w.tile, LV_PART_MAIN),
                                  bedside_names(w.index));
    if (!l.fits) ESP_LOGE("ui_test", "Bedside digits: digit_h=%d key=%d names=%d", l.digit_h, l.key, l.name_h);
    must(l.fits, "Bedside digits fit", card, content);
  }

  // ---- Its colours

  void check_ground() {
    if (!tile) return;
    if (card_face(w).kind != theme::Face::CARD)
      must(lv_color_eq(lv_obj_get_style_bg_color(w.tile, LV_PART_MAIN), lv_color_hex(card_surface(w))) &&
               lv_color_eq(lv_obj_get_style_text_color(w.title, LV_PART_MAIN), theme::color(theme::INK)),
           "Tile palette", card, content);
    const lv_opa_t ground = lv_obj_get_style_bg_opa(w.tile, LV_PART_MAIN),
                   border = lv_obj_get_style_border_opa(w.tile, LV_PART_MAIN);
    const bool bare = tile->transparent;
    // A bedside clock's key is its filled circle, without a border (firmware 0.8.0+).
    const bool ok = w.key ? ground == LV_OPA_COVER && border == LV_OPA_TRANSP
                          : (ground == LV_OPA_TRANSP) == bare && (border == LV_OPA_TRANSP) == bare;
    must(ok, bare ? "Transparent tile" : "Tile background", card, content);
  }

  bool check() {
    check_height();
    check_width();
    check_neighbours();
    check_place();
    check_words();
    check_panel();
    check_parts();
    check_bedside();
    if (!fits)
      ESP_LOGE("ui_test", "Tile geometry FAIL slot=%u mode=%s wide=%d title_y=%d..%d value_y=%d..%d content_y=%d..%d",
               (unsigned) w.index, name_of(w.drawn), w.wide, (int) title.y1, (int) title.y2, (int) value.y1,
               (int) value.y2, (int) content.y1, (int) content.y2);
    check_ground();
    return fits;
  }
};

// The tiles start below the top bar with room to spare (firmware 0.15.0+, GitHub #90): the tail of a g in the page's
// name, the lowest any title can reach in its font, stays at least a pixel clear of the tile area.
inline bool check_top_bar() {
  if (!tile_grid || !geometry::shown(room_label)) return true;
  const lv_font_t *font = lv_obj_get_style_text_font(room_label, LV_PART_MAIN);
  lv_font_glyph_dsc_t tail;
  if (!font || !lv_font_get_glyph_dsc(font, &tail, 'g', 0) || !tail.box_h) return true;
  const int baseline = lv_obj_get_y(room_label) + (font->line_height - font->base_line);
  const int lowest = baseline - tail.ofs_y, grid_top = lv_obj_get_y(tile_grid);
  if (grid_top > lowest) return true;
  ESP_LOGE("ui_test", "Top bar clear FAIL tail=%d grid=%d", lowest, grid_top);
  return false;
}

inline bool check_tile_geometry() {
  bool ok = true;
  for (auto &w : widgets) {
    if (!geometry::shown(w.tile)) continue;
    lv_obj_update_layout(w.tile);
    ok = TileCheck{w}.check() && ok;
  }
  return check_top_bar() && ok;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
