// A check of the real glass: every card's parts inside it and clear of each other, by LVGL's own coordinates.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: diagnostics/run_ui_test.py asks for it.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Inspect actual LVGL coordinates, including padding and the loaded font metrics.
inline bool check_tile_geometry() {
  bool ok = true;
  for (auto &w : widgets) {
    if (!w.tile || lv_obj_has_flag(w.tile, LV_OBJ_FLAG_HIDDEN)) continue;
    lv_obj_update_layout(w.tile);
    lv_area_t title, value, track, content;
    lv_obj_get_content_coords(w.tile, &content);
    lv_obj_get_coords(w.title, &title);
    lv_obj_get_coords(w.value, &value);
    // A camera's or a map's picture fills the card (render_camera_card): its name, if any, stands at the bottom on the
    // picture and the state line, the icon and the parts are hidden, so only the name's place is checked here.
    const bool picture_card = w.index < model.count && (model.tiles[w.index].live() || model.tiles[w.index].is_map()) &&
                              w.drawn == Drawn::TALL;
    bool custom = lv_obj_has_flag(w.title, LV_OBJ_FLAG_HIDDEN) || picture_card;
    const bool extended = !picture_card && w.index < model.count && model.tiles[w.index].row_span() > 1 && !w.full &&
                          (w.drawn == Drawn::TALL || w.drawn == Drawn::COVER_TILT);
    bool fits = true;
    if (picture_card && !lv_obj_has_flag(w.title, LV_OBJ_FLAG_HIDDEN)) {
      const bool named =
          title.x1 >= content.x1 && title.x2 <= content.x2 && title.y1 >= content.y1 && title.y2 <= content.y2;
      if (!named)
        ESP_LOGE("ui_test", "Picture name bounds slot=%u title=%d,%d..%d,%d content=%d,%d..%d,%d", (unsigned) w.index,
                 (int) title.x1, (int) title.y1, (int) title.x2, (int) title.y2, (int) content.x1, (int) content.y1,
                 (int) content.x2, (int) content.y2);
      fits = fits && named;
    }
    if (w.index < model.count && model.tiles[w.index].height > 1 && tile_grid) {
      const int gap = lv_obj_get_style_pad_row(tile_grid, LV_PART_MAIN);
      const int cell = (lv_obj_get_content_height(tile_grid) - (int) (grid.rows - 1) * gap) / (int) grid.rows;
      if (std::abs(lv_obj_get_height(w.tile) - ((int) model.tiles[w.index].row_span() * cell +
                                                ((int) model.tiles[w.index].row_span() - 1) * gap)) > 2) {
        fits = false;
        ESP_LOGE("ui_test", "Tall card height FAIL slot=%u", (unsigned) w.index);
      }
    }
    for (const auto &other : widgets)
      if (other.tile && other.tile != w.tile && !lv_obj_has_flag(other.tile, LV_OBJ_FLAG_HIDDEN)) {
        lv_area_t a, b;
        lv_obj_get_coords(w.tile, &a);
        lv_obj_get_coords(other.tile, &b);
        // A bedside clock's keys lie on its card (firmware 0.8.0+): inside it, never over each other.
        if ((w.key && other.full) || (w.full && other.key)) {
          const lv_area_t &key = w.key ? a : b, &clock = w.key ? b : a;
          if (key.x1 < clock.x1 || key.x2 > clock.x2 || key.y1 < clock.y1 || key.y2 > clock.y2) {
            fits = false;
            ESP_LOGE("ui_test", "Key outside its clock FAIL slot=%u", (unsigned) (w.key ? w.index : other.index));
          }
          continue;
        }
        if (a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2) {
          fits = false;
          ESP_LOGE("ui_test", "Card overlap FAIL slots=%u,%u", (unsigned) w.index, (unsigned) other.index);
        }
      }
    if (w.wide && !w.full && grid.columns > 1 && tile_grid) {
      // A wide card is its cells of the row plus the gaps between them: two, or a span's own (a 3 x 2).
      const int gap = lv_obj_get_style_pad_column(tile_grid, LV_PART_MAIN);
      const int span = w.index < model.count ? (int) model.tiles[w.index].column_span() : 2;
      // The columns' free units: LVGL shares the room exactly and rounds each track, so the sum is rounded once.
      const int room = lv_obj_get_content_width(tile_grid) - (int) (grid.columns - 1) * gap;
      int expected = (span * room + (int) grid.columns / 2) / (int) grid.columns + (span - 1) * gap;
      const bool width_ok = std::abs(lv_obj_get_width(w.tile) - expected) <= 1;
      fits = fits && width_ok;
      if (!width_ok)
        ESP_LOGE("ui_test", "Wide width FAIL slot=%u width=%d expected=%d", (unsigned) w.index,
                 (int) lv_obj_get_width(w.tile), expected);
    }
    {
      // Every card lies inside the tile area, a full card reaches its end, and the area stays clear of the page bar
      // and keeps the side margin at the bottom of the screen (firmware 0.2.69+ moves the rows without the bar).
      lv_area_t card, area, screen;
      auto *grid = lv_obj_get_parent(w.tile);
      lv_obj_get_coords(w.tile, &card);
      lv_obj_get_coords(grid, &area);
      lv_obj_get_coords(lv_obj_get_parent(grid), &screen);
      // The margin is the grid's padding now, and LVGL's lv_obj_get_x() reports a cell without it.
      const int margin = grid_margin;
      bool placed =
          card.y1 >= area.y1 && card.y2 <= area.y2 && area.y2 <= screen.y2 - margin && (!w.full || card.y2 == area.y2);
      if (applied_bar && nav_next) {
        lv_area_t nav;
        lv_obj_get_coords(nav_next, &nav);
        placed = placed && area.y2 < nav.y1;
      }
      if (!applied_bar) placed = placed && area.y2 >= screen.y2 - margin - 3;
      if (!placed) {
        fits = false;
        ESP_LOGE("ui_test", "Card place FAIL slot=%u card=%d..%d area=%d..%d screen_bottom=%d bar=%d",
                 (unsigned) w.index, (int) card.y1, (int) card.y2, (int) area.y1, (int) area.y2, (int) screen.y2,
                 applied_bar);
      }
    }
    // A centred stack (a built-in action, or an on/off card with its switch under the name). Only with its name on the
    // card: a clock hides the name, which keeps the alignment of whatever the card showed before (firmware 0.3.2).
    const bool centered_action = !custom && w.index < model.count && model.tiles[w.index].row_span() > 1 && !w.full &&
                                 lv_obj_get_style_text_align(w.title, LV_PART_MAIN) == LV_TEXT_ALIGN_CENTER;
    if (centered_action) {
      lv_area_t circle;
      lv_obj_get_coords(w.circle, &circle);
      const bool state = !lv_obj_has_flag(w.value, LV_OBJ_FLAG_HIDDEN);
      int bottom = state ? value.y2 : title.y2;
      if (w.panel && !lv_obj_has_flag(w.panel, LV_OBJ_FLAG_HIDDEN)) {
        lv_area_t b;
        lv_obj_get_coords(w.panel, &b);
        fits = fits && b.y1 > bottom && b.x1 >= content.x1 && b.x2 <= content.x2 && b.y2 <= content.y2 &&
               std::abs(b.x1 + b.x2 - content.x1 - content.x2) <= 1;
        bottom = b.y2;
      }
      fits =
          fits && circle.x1 >= content.x1 && circle.x2 <= content.x2 && circle.y1 >= content.y1 && circle.y2 < title.y1;
      fits = fits && title.x1 >= content.x1 && title.x2 <= content.x2 && bottom <= content.y2;
      if (state) fits = fits && value.x1 >= content.x1 && value.x2 <= content.x2 && title.y2 < value.y1;
      fits = fits && std::abs(circle.x1 + circle.x2 - content.x1 - content.x2) <= 1 &&
             std::abs(title.x1 + title.x2 - content.x1 - content.x2) <= 1 &&
             std::abs(circle.y1 + bottom - content.y1 - content.y2) <= 1;
    } else if (extended) {
      lv_area_t circle;
      lv_obj_get_coords(w.circle, &circle);
      fits =
          fits && title.x1 >= content.x1 && title.x2 <= content.x2 && title.y1 >= content.y1 && title.y2 <= content.y2;
      if (!lv_obj_has_flag(w.value, LV_OBJ_FLAG_HIDDEN))
        fits =
            fits && title.y2 < value.y1 && value.x1 >= content.x1 && value.x2 <= content.x2 && value.y2 <= content.y2;
      fits =
          fits && circle.x1 >= content.x1 && circle.x2 < title.x1 && circle.y1 >= content.y1 && circle.y2 <= content.y2;
      for (auto *part : w.parts)
        if (part && !lv_obj_has_flag(part, LV_OBJ_FLAG_HIDDEN)) {
          lv_area_t a;
          lv_obj_get_coords(part, &a);
          // Under the heading, or wholly right of it (a player's volume standing at the card's right, media_standing).
          const bool beside_head =
              a.x1 > std::max(title.x2, lv_obj_has_flag(w.value, LV_OBJ_FLAG_HIDDEN) ? title.x2 : value.x2);
          fits = fits && a.x1 >= content.x1 && a.x2 <= content.x2 &&
                 (beside_head || a.y1 > std::max(title.y2, value.y2)) && a.y1 >= content.y1 && a.y2 <= content.y2;
          if (w.panel && !lv_obj_has_flag(w.panel, LV_OBJ_FLAG_HIDDEN)) {
            lv_area_t b;
            lv_obj_get_coords(w.panel, &b);
            fits = fits && (a.x2 < b.x1 || b.x2 < a.x1 || a.y2 < b.y1 || b.y2 < a.y1);
          }
        }
    } else if (!custom && w.drawn == Drawn::MEDIA_LARGE) {
      // Every part inside the card, the words apart from the keys beside them and from the head (media_large.h).
      lv_area_t head;
      lv_obj_get_coords(w.title, &head);
      fits = fits && title.x1 >= content.x1 && title.x2 <= content.x2 && title.y1 >= content.y1;
      for (auto *part : w.parts)
        if (part && !lv_obj_has_flag(part, LV_OBJ_FLAG_HIDDEN) && part != w.parts[media_part::FILL]) {
          lv_area_t a;
          lv_obj_get_coords(part, &a);
          fits = fits && a.x1 >= content.x1 && a.x2 <= content.x2 && a.y1 >= content.y1 && a.y2 <= content.y2 &&
                 (a.x1 > head.x2 || a.y1 > head.y2);
          for (auto *other : w.parts)
            if (other && other != part && other != w.parts[media_part::FILL] &&
                !lv_obj_has_flag(other, LV_OBJ_FLAG_HIDDEN)) {
              lv_area_t b;
              lv_obj_get_coords(other, &b);
              fits = fits && (a.x2 < b.x1 || b.x2 < a.x1 || a.y2 < b.y1 || b.y2 < a.y1);
            }
        }
    } else if (!custom && w.full) {
      // Everything inside the card, the name above the state, a slider or the controls below them.
      fits = fits && title.x1 >= content.x1 && title.x2 <= content.x2 && value.x1 >= content.x1 &&
             value.x2 <= content.x2 && title.y1 >= content.y1 && title.y2 < value.y1 && value.y2 <= content.y2;
      lv_area_t circle;
      lv_obj_get_coords(w.circle, &circle);
      fits = fits && circle.x1 >= content.x1 && circle.x2 <= content.x2 && circle.y1 >= content.y1 &&
             circle.y2 <= content.y2;
      if (!lv_obj_has_flag(w.slider, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_get_coords(w.slider, &track);
        fits = fits && value.y2 < track.y1 && track.y2 <= content.y2;
      }
    } else if (!custom) {
      // The value stands under the name, or beside it on a card whose room is too low for two lines (one_line: a
      // strip card on a short cell, a card in a section one row high); a big value on a short cell may end its line
      // in the padding (never past the border).
      lv_area_t card;
      lv_obj_get_coords(w.tile, &card);
      const bool big_value = w.index < model.count && model.tiles[w.index].display == "watch";
      // A big value stands under the name on every cell, a short one too (render_slot's watch block, firmware 0.35.0):
      // its line no longer reaches into the name's.
      fits = fits && title.x1 >= content.x1 && title.x2 <= content.x2 && value.x1 >= content.x1 &&
             value.x2 <= content.x2 && (title.y2 < value.y1 || title.x2 < value.x1) &&
             value.y2 <= (big_value ? card.y2 - 1 : content.y2);
      if (!lv_obj_has_flag(w.slider, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_get_coords(w.slider, &track);
        fits = fits && value.y2 < track.y1 && track.y2 <= content.y2;
      }
      if (!lv_obj_has_flag(w.circle, LV_OBJ_FLAG_HIDDEN)) {
        lv_area_t circle, card;
        lv_obj_get_coords(w.circle, &circle);
        lv_obj_get_coords(w.tile, &card);
        bool mini = !lv_obj_has_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
        // The circle may stand in the card's padding on a short cell (head_row), never past its border. It
        // stands beside the name on a cell of the usual height and above it on a tall one, where the card
        // stacks (a ten-inch standing up gives a cell twice the look's height), so both count as in place.
        const bool beside = circle.x2 < title.x1;
        const bool above = circle.y2 <= title.y1 && circle.x2 <= content.x2;
        fits = fits && circle.x1 >= content.x1 && (beside || above) && circle.y1 > card.y1;
        if (mini) fits = fits && circle.y2 < track.y1;
        else fits = fits && circle.y2 < card.y2;
        if (!fits)
          ESP_LOGE("ui_test", "Icon bounds slot=%u circle=%d,%d..%d,%d title_x=%d content=%d,%d..%d,%d",
                   (unsigned) w.index, (int) circle.x1, (int) circle.y1, (int) circle.x2, (int) circle.y2,
                   (int) title.x1, (int) content.x1, (int) content.y1, (int) content.x2, (int) content.y2);
        bool watch = w.index < model.count && model.tiles[w.index].display == "watch";
        bool graph = w.extra && !lv_obj_has_flag(w.extra, LV_OBJ_FLAG_HIDDEN) && w.drawn == Drawn::GRAPH;
        if (!watch && !graph && (mini || !ui::large())) {
          int header_bottom = mini ? track.y1 - ui::px(ui::large() ? 6 : 3) - 1 : content.y2;
          int center_twice = content.y1 + header_bottom;
          fits = fits && std::abs(circle.y1 + circle.y2 - center_twice) <= 2 &&
                 std::abs(title.y1 + value.y2 - center_twice) <= 2;
        }
      }
      if (!lv_obj_has_flag(w.unit, LV_OBJ_FLAG_HIDDEN)) {
        // A large value's unit sits under the name beside the number; a navigation tile's chevron beside both.
        lv_area_t unit;
        lv_obj_get_coords(w.unit, &unit);
        bool chevron = w.index < model.count && model.tiles[w.index].is_page();
        fits = fits && value.x2 < unit.x1 && unit.x2 <= content.x2 && unit.y2 <= content.y2 && unit.y1 >= content.y1 &&
               (chevron ? title.x2 < unit.x1 : unit.y1 > title.y2);
      }
    }
    if (w.panel && !lv_obj_has_flag(w.panel, LV_OBJ_FLAG_HIDDEN)) {
      // Direct controls stay inside the card, right of the name and status, and inside their panel.
      lv_area_t panel;
      lv_obj_get_coords(w.panel, &panel);
      bool inside =
          panel.x1 >= content.x1 && panel.x2 <= content.x2 && panel.y1 >= content.y1 && panel.y2 <= content.y2 &&
          (custom || ((w.full || extended) ? value.y2 < panel.y1 : title.x2 < panel.x1 && value.x2 < panel.x1));
      for (uint32_t i = 0; i < lv_obj_get_child_count(w.panel); ++i) {
        auto *child = lv_obj_get_child(w.panel, i);
        if (lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) continue;
        lv_area_t part;
        lv_obj_get_coords(child, &part);
        inside = inside && part.x1 >= panel.x1 && part.x2 <= panel.x2 && part.y1 >= panel.y1 && part.y2 <= panel.y2;
      }
      if (!inside)
        ESP_LOGE("ui_test", "Panel bounds slot=%u mode=%s panel=%d,%d..%d,%d title_x2=%d content=%d,%d..%d,%d",
                 (unsigned) w.index, w.panel_mode.c_str(), (int) panel.x1, (int) panel.y1, (int) panel.x2,
                 (int) panel.y2, (int) title.x2, (int) content.x1, (int) content.y1, (int) content.x2,
                 (int) content.y2);
      fits = fits && inside;
    }
    if (w.extra && !lv_obj_has_flag(w.extra, LV_OBJ_FLAG_HIDDEN)) {
      // Custom parts stay inside the card; a graph never runs into the text.
      lv_area_t extra;
      lv_obj_get_coords(w.extra, &extra);
      const bool extra_inside =
          extra.x1 >= content.x1 && extra.x2 <= content.x2 && extra.y1 >= content.y1 && extra.y2 <= content.y2;
      if (!extra_inside)
        ESP_LOGE("ui_test", "Extra bounds slot=%u mode=%s extra=%d,%d..%d,%d content=%d,%d..%d,%d", (unsigned) w.index,
                 name_of(w.drawn), (int) extra.x1, (int) extra.y1, (int) extra.x2, (int) extra.y2, (int) content.x1,
                 (int) content.y1, (int) content.x2, (int) content.y2);
      fits = fits && extra_inside;
      // A dial's ticks are strokes standing on the rim of the dial, and a stroke straddles the line it is drawn
      // on: half its width falls outside the circle it marks. On a card whose cell is short the dial fills the
      // content area exactly, so that half stroke reaches into the card's own padding. It is inside the card and
      // reads as intended, the way the icon circle is allowed to stand in the padding on a short cell, so a
      // clock's parts are held to the card's border instead of its content area.
      // The clock's digits are placed by their glyphs (firmware 0.3.6+): the empty top and bottom of a big font's line
      // box may stand in the padding too, the digits themselves stay in the content area.
      // The calendar card's canvas covers the whole card, its padding too (calendar_view.cpp), and paints its plan in
      // the content's coordinates: it is held to the card's border as well. A face of the clock library takes the whole
      // card, its padding and its corner, as the screensaver's take the glass.
      const bool dial = w.drawn == Drawn::ANALOG_DATE || w.drawn == Drawn::CALENDAR || w.drawn == Drawn::ANALOG ||
                        w.drawn == Drawn::CALM || w.drawn == Drawn::FLIP || w.drawn == Drawn::DIGITAL ||
                        w.drawn == Drawn::BEDSIDE || w.drawn == Drawn::LIBRARY;
      lv_area_t card_box;
      lv_obj_get_coords(w.tile, &card_box);
      for (auto *p : w.parts) {
        if (!p || lv_obj_has_flag(p, LV_OBJ_FLAG_HIDDEN)) continue;
        lv_area_t part;
        lv_obj_get_coords(p, &part);
        // The bedside clock's digits count by their glyphs: a font's line box keeps room above the digits that on a
        // 350 px face is taller than the card's padding, and nothing is drawn there.
        if (w.drawn == Drawn::BEDSIDE && (p == w.parts[0] || p == w.parts[1])) {
          int top, h;
          digit_box(bedside_digits(), top, h);
          part.y1 += top;
          part.y2 = part.y1 + h - 1;
        }
        const lv_area_t &room = dial ? card_box : content;
        bool inside = part.x1 >= room.x1 && part.x2 <= room.x2 && part.y1 >= room.y1 && part.y2 <= room.y2;
        if (!inside)
          ESP_LOGE("ui_test", "Part bounds slot=%u mode=%s part=%d,%d..%d,%d room=%d,%d..%d,%d", (unsigned) w.index,
                   name_of(w.drawn), (int) part.x1, (int) part.y1, (int) part.x2, (int) part.y2, (int) room.x1,
                   (int) room.y1, (int) room.x2, (int) room.y2);
        fits = fits && inside;
        if (w.drawn == Drawn::GRAPH && !custom)
          fits = fits && (w.wide && !w.full ? part.x1 > value.x2 : part.y1 > value.y2);
      }
    }
    // The board's bedside digits fit its page in one of the three arrangements (bedside_digits,
    // looks/shared/digits.yaml).
    if (w.drawn == Drawn::BEDSIDE && w.index < model.count) {
      const auto l = bedside_layout(content_width(w), content_height(w),
                                    lv_obj_get_style_space_top(w.tile, LV_PART_MAIN), bedside_names(w.index));
      if (!l.fits) {
        fits = false;
        ESP_LOGE("ui_test", "Bedside digits fit FAIL slot=%u w=%d h=%d pad=%d digit_h=%d key=%d names=%d",
                 (unsigned) w.index, (int) content_width(w), (int) content_height(w),
                 (int) lv_obj_get_style_space_top(w.tile, LV_PART_MAIN), l.digit_h, l.key, l.name_h);
      }
    }
    if (!fits)
      ESP_LOGE("ui_test", "Tile geometry FAIL slot=%u mode=%s wide=%d title_y=%d..%d value_y=%d..%d content_y=%d..%d",
               (unsigned) w.index, name_of(w.drawn), w.wide, (int) title.y1, (int) title.y2, (int) value.y1,
               (int) value.y2, (int) content.y1, (int) content.y2);
    if (w.index < model.count && card_face(w).kind != theme::Face::CARD) {
      bool palette_ok = lv_color_eq(lv_obj_get_style_bg_color(w.tile, LV_PART_MAIN), lv_color_hex(card_surface(w))) &&
                        lv_color_eq(lv_obj_get_style_text_color(w.title, LV_PART_MAIN), theme::color(theme::INK));
      if (!palette_ok) ESP_LOGE("ui_test", "Tile palette FAIL slot=%u", (unsigned) w.index);
      fits = fits && palette_ok;
    }
    if (w.index < model.count) {
      bool bare = model.tiles[w.index].transparent;
      bool opa_ok = (lv_obj_get_style_bg_opa(w.tile, LV_PART_MAIN) == LV_OPA_TRANSP) == bare &&
                    (lv_obj_get_style_border_opa(w.tile, LV_PART_MAIN) == LV_OPA_TRANSP) == bare;
      // A bedside clock's key is its filled circle, without a border (firmware 0.8.0+).
      if (w.key)
        opa_ok = lv_obj_get_style_bg_opa(w.tile, LV_PART_MAIN) == LV_OPA_COVER &&
                 lv_obj_get_style_border_opa(w.tile, LV_PART_MAIN) == LV_OPA_TRANSP;
      if (!opa_ok) ESP_LOGE("ui_test", "Tile background FAIL slot=%u transparent=%d", (unsigned) w.index, bare);
      fits = fits && opa_ok;
    }
    ok = ok && fits;
  }
  // The tiles start below the top bar with room to spare (firmware 0.15.0+, GitHub #90): the tail of a g in the
  // page's name, the lowest any title can reach in its font, stays at least a pixel clear of the tile area.
  if (room_label && tile_grid && !lv_obj_has_flag(room_label, LV_OBJ_FLAG_HIDDEN)) {
    const lv_font_t *font = lv_obj_get_style_text_font(room_label, LV_PART_MAIN);
    lv_font_glyph_dsc_t tail;
    if (font && lv_font_get_glyph_dsc(font, &tail, 'g', 0) && tail.box_h) {
      const int baseline = lv_obj_get_y(room_label) + (font->line_height - font->base_line);
      const int lowest = baseline - tail.ofs_y, grid_top = lv_obj_get_y(tile_grid);
      if (grid_top <= lowest) {
        ok = false;
        ESP_LOGE("ui_test", "Top bar clear FAIL tail=%d grid=%d", lowest, grid_top);
      }
    }
  }
  return ok;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
