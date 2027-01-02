// Separate Xtensa literal pools; host keeps original inline implementation.
#define SD_GLOBALS_ELSEWHERE
#ifdef ESP_PLATFORM
#include "esphome/core/log.h"
#include "runtime_tiles.h"
namespace page_header {
void Renderer::draw(const Surface &surface, const View &view, void (*on_leading)()) {
    auto *room_label = surface.title, *time_label = surface.clock_anchor, *tile_grid = surface.grid;
    const auto *header_text_font = surface.text_font, *header_icon_font = surface.icon_font;
    const auto *home_mark = static_cast<const lv_image_dsc_t *>(surface.home_mark);
    const auto &header_name = view.title;
    const auto &bar = view.bar;
    const auto &now = view.now;
    const bool live = view.live;
    leading_action = on_leading;

    if (!room_label || !time_label || !header_text_font || !header_icon_font) return;
    set_visible(time_label, false);
    auto *page = lv_obj_get_parent(room_label);
    if (!header_root) {
      header_root = kit::room(page);
      // The clock label's place in the drawing order: under the tiles, cards and overlays.
      lv_obj_move_to_index(header_root, lv_obj_get_index(time_label));
      for (auto &slot : header_slots) {
        slot.icon = header_part(header_root);
        slot.text = header_part(header_root);
        lv_obj_set_style_text_font(slot.icon, header_icon_font, 0);
        lv_obj_set_style_text_font(slot.text, header_text_font, 0);
      }
      header_home_icon = header_part(header_root);
#if LV_USE_IMAGE
      if (home_mark) {
        header_home_mark = lv_image_create(header_root);
        lv_image_set_src(header_home_mark, home_mark);
        lv_obj_remove_flag(header_home_mark, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(header_home_mark, LV_OBJ_FLAG_HIDDEN);
      }
#endif
      // The finger's area, over the glyph and bigger than it: an empty object that only takes taps. It sits on the
      // page itself, one place above the strip that opens the settings page on a long press, so a tap on the house
      // is the house's; the cards and the alert stay above it and keep every tap of their own.
      header_home_tap = kit::room(page);
      lv_obj_add_flag(header_home_tap, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_flag(header_home_tap, LV_OBJ_FLAG_HIDDEN);
      lv_obj_move_to_index(header_home_tap, surface.hold_area && lv_obj_get_parent(surface.hold_area) == page
                                                ? lv_obj_get_index(surface.hold_area) + 1
                                                : lv_obj_get_index(header_root) + 1);
      lv_obj_add_event_cb(
          header_home_tap,
          [](lv_event_t *event) {
            auto *renderer = static_cast<Renderer *>(lv_event_get_user_data(event));
            const auto code = lv_event_get_code(event);
            if (code == LV_EVENT_PRESSED) {
              renderer->leading_down = lv_tick_get();
              renderer->leading_asked = renderer->leading_held = false;
            } else if (code == LV_EVENT_PRESSING) {
              if (!renderer->leading_asked && renderer->leading_hold &&
                  lv_tick_elaps(renderer->leading_down) >= HOLD_MS) {
                renderer->leading_asked = true;  // once a press
                renderer->leading_held = renderer->leading_hold();
              }
            } else if (code == LV_EVENT_CLICKED) {
              if (renderer->leading_held) return;
              if (renderer->leading_action) renderer->leading_action();
            }
          },
          LV_EVENT_ALL, this);
      // The same kind of finger's area over the screen's own items, in the same place in the drawing order.
      status_tap = kit::room(page);
      lv_obj_add_flag(status_tap, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_flag(status_tap, LV_OBJ_FLAG_HIDDEN);
      lv_obj_move_to_index(status_tap, lv_obj_get_index(header_home_tap) + 1);
      lv_obj_add_event_cb(
          status_tap,
          [](lv_event_t *event) {
            auto *renderer = static_cast<Renderer *>(lv_event_get_user_data(event));
            if (renderer->status_action) renderer->status_action();
          },
          LV_EVENT_CLICKED, this);
      // And one over each item, for an entity's that opens a card: the item it covers rides on the area's own user
      // data.
      for (auto *&tap : item_taps) {
        tap = kit::room(page);
        lv_obj_add_flag(tap, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(tap, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_to_index(tap, lv_obj_get_index(status_tap) + 1);
        lv_obj_add_event_cb(
            tap,
            [](lv_event_t *event) {
              auto *renderer = static_cast<Renderer *>(lv_event_get_user_data(event));
              const auto item = reinterpret_cast<uintptr_t>(
                  lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(event))));
              if (renderer->item_action) renderer->item_action(static_cast<size_t>(item));
            },
            LV_EVENT_CLICKED, this);
      }
      header_ring = kit::box(header_root, {.radius = kit::ROUND});
      lv_obj_add_style(header_ring, theme::style(theme::Paint::slate), 0);
      lv_obj_set_style_border_opa(header_ring, LV_OPA_COVER, 0);
      lv_obj_add_flag(header_ring, LV_OBJ_FLAG_HIDDEN);
      for (auto *&hand : header_hands) {
        hand = lv_line_create(header_root);
        lv_obj_remove_flag(hand, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_line_rounded(hand, true, 0);
        lv_obj_add_style(hand, theme::style(theme::Paint::slate), 0);
        lv_obj_add_flag(hand, LV_OBJ_FLAG_HIDDEN);
      }
      // A long name ends in dots instead of running under the items.
      lv_label_set_long_mode(room_label, LV_LABEL_LONG_DOT);
    }
    // Geometry from the profile's own widgets: the name's margin and baseline, the clock's right margin.
    const lv_font_t *name_font = lv_obj_get_style_text_font(room_label, LV_PART_MAIN);
    int page_w = lv_obj_get_width(page), left = lv_obj_get_x(room_label);
    // int32_t is long on the ESP32 toolchain: keep the arithmetic in int.
    int width = std::max(0, page_w + static_cast<int>(lv_obj_get_style_x(time_label, LV_PART_MAIN)) - left);
    // The name's margin from the side of the glass, as the profile placed it before the key moved it along.
    if (header_name_owner != room_label) {
      header_name_owner = room_label;
      header_name_left = left;
    }
    // The key's slot: the mark's picture, or the house of the icon font. Back takes the same slot, so the title and
    // the finger's area stay where they are when a detail page swaps the key for a chevron.
    int slot_w = 0, slot_h = 0;
    lv_font_glyph_dsc_t house, cap;
    if (header_home_mark) {
      slot_w = home_mark->header.w;
      slot_h = home_mark->header.h;
    } else if (lv_font_get_glyph_dsc(header_icon_font, &house, HOME_GLYPH, 0)) {
      slot_w = house.box_w;
      slot_h = house.box_h;
    }
    // The bar keeps one margin all round (firmware 0.14.0+): the top of the key's slot lies as far below the top of
    // the glass as the name lies from its side. Since firmware 0.15.0 the name's capitals are centred on the slot
    // (GitHub #90), so the name and the key share one middle line whatever the fonts, and the bar stays put when the
    // key is switched off.
    if (slot_h && lv_font_get_glyph_dsc(name_font, &cap, 'H', 0) && cap.box_h)
      lv_obj_set_y(room_label, header_name_left + (slot_h + cap.box_h) / 2 + cap.ofs_y -
                                   (name_font->line_height - name_font->base_line));
    int baseline = lv_obj_get_y(room_label) + (name_font->line_height - name_font->base_line);
    lv_obj_set_pos(header_root, 0, 0);
    lv_obj_set_size(header_root, page_w, baseline + name_font->line_height);
    lv_font_glyph_dsc_t zero, dial_glyph;
    if (!lv_font_get_glyph_dsc(header_text_font, &zero, '0', 0) || !zero.box_h) return;
    // Every part of the bar shares the key's middle line (firmware 0.15.0+): the name's capitals, the items' digits,
    // their icons and the dial. Twice the middle keeps the halves exact. Without a key, the digits' own middle on the
    // name's line.
    int middle2 = slot_h ? 2 * header_name_left + slot_h : 2 * (baseline - zero.ofs_y) - zero.box_h;
    // The items' words put their digits on that line; their baseline follows from the digits.
    const int item_baseline = digits_baseline(header_text_font, middle2);
    auto gaps = header_bar::gaps(zero.box_h);
    // The dial is as large as a round icon (clock-outline) of the icon font.
    int dial = lv_font_get_glyph_dsc(header_icon_font, &dial_glyph, 0xF0150, 0) && dial_glyph.box_h
                   ? dial_glyph.box_h
                   : zero.box_h * 3 / 2;

    // A part's own colour: a plugin item's tone, which it says each time it is read (plugin API 0.8).
    struct Part : Piece {
      size_t item = 0;
      bool dial = false;
      uint32_t color = 0;
      bool has_color = false;
    };
    std::array<Part, header_bar::MAX_ITEMS> parts;
    std::array<int, header_bar::MAX_ITEMS> widths{};
    size_t count = 0;
    for (size_t i = 0; i < bar.count; ++i) {
      const auto &item = bar.items[i];
      using header_bar::Kind;
      if ((item.kind == Kind::text || item.kind == Kind::ago) && !live) continue;
      if (!header_bar::shown_at(item, view.epoch)) continue;  // its time in the bar is over (a missed ring's keep)
      Part p;
      p.item = i;
      if (item.kind == Kind::analog) {
        p.dial = true;
        p.width = dial;
      } else if (item.kind == Kind::wifi || item.kind == Kind::link || item.kind == Kind::battery ||
                 item.kind == Kind::plugin) {
        const auto own = header_bar::device_item(item, view.device);
        if (!own.shown) continue;
        const lv_font_t *font = header_icon_font;
        if (item.kind == Kind::wifi && surface.status_font) font = surface.status_font;
        // The battery's charging and alert icons are in the status font, its level icons among the tile icons.
        lv_font_glyph_dsc_t probe;
        if (item.kind == Kind::battery && surface.status_font &&
            lv_font_get_glyph_dsc(surface.status_font, &probe, own.icon, 0))
          font = surface.status_font;
        static_cast<Piece &>(p) = piece(own.icon, font, own.text, header_text_font, gaps);
        p.color = own.color;
        p.has_color = own.has_color;
      } else {
        static_cast<Piece &>(p) = piece(item.icon, header_icon_font, item_text(item, now, view.epoch, view.clock_24h),
                                        header_text_font, gaps);
      }
      if (!p.width) continue;
      widths[count] = p.width;
      parts[count++] = p;
    }
    // The home key at the left, before the name (firmware 0.2.100+). It stands where the name starts, the name moves
    // behind it, and the items on the right keep their space: only the name gives room.
    left = header_name_left;
    // The name may already stand behind the key from the last draw: the room is measured from the profile's own margin.
    width = std::max(0, page_w + static_cast<int>(lv_obj_get_style_x(time_label, LV_PART_MAIN)) - left);
    bool home_on = false, mark_on = false;
    const bool back = view.leading == Leading::back;
    const bool draw_mark = header_home_mark && !back;
    const uint32_t leading_glyph = back ? 0xF0141 : HOME_GLYPH;
    const lv_font_t *leading_font = back && surface.back_font ? surface.back_font : header_icon_font;
    lv_font_glyph_dsc_t leading{};
    if (view.leading != Leading::none && slot_w && slot_h &&
        (draw_mark || (lv_font_get_glyph_dsc(leading_font, &leading, leading_glyph, 0) && leading.box_w))) {
      // The key fills its slot from the bar's top margin down; the name's capitals are centred on it.
      const int ink_bottom = header_name_left + slot_h;
      if (draw_mark) {
        lv_obj_set_pos(header_home_mark, left, ink_bottom - slot_h);
        theme::as_sign(header_home_mark);  // a sign, in the look of now
        mark_on = true;
      } else {
        const int ink_top = ink_bottom - leading.box_h;
        // Its own font, or the bar's; without either LVGL draws the missing-glyph box.
        set_font(header_home_icon, leading_font);
        label(header_home_icon, tile_icon::utf8(leading_glyph));
        // Back replaces Home inside the same slot. Keep the title and touch
        // target fixed even though a chevron is naturally narrower than the mark.
        lv_obj_set_pos(
            header_home_icon, left + (slot_w - leading.box_w) / 2 - leading.ofs_x,
            ink_top - ((leading_font->line_height - leading_font->base_line) - leading.box_h - leading.ofs_y));
      }
      // The finger gets the whole height of the bar and a little air either side of the key, so a tap near the
      // key is a tap on it; the key itself is only a couple of dozen pixels.
      const int pad = gaps.item / 2;
      // The band above the tiles, which the board states as the grid's own y; without it the name's line.
      const int band =
          tile_grid && lv_obj_get_y(tile_grid) > 0 ? lv_obj_get_y(tile_grid) : baseline + name_font->line_height;
      lv_obj_set_pos(header_home_tap, std::max(0, left - pad), 0);
      lv_obj_set_size(header_home_tap, slot_w + 2 * pad, band);
      // The same air on both sides of the key: the margin the board keeps from the edge of the glass stands between
      // the key and the name as well, measured ink to ink like every other gap in this bar.
      const int shift = slot_w + header_name_left;
      left += shift;
      width -= shift;
      home_on = true;
    }
    set_visible(header_home_icon, home_on && !mark_on);
    if (header_home_mark) set_visible(header_home_mark, mark_on);
    set_visible(header_home_tap, home_on);
    // The name's own left bearing, so the gap to the key is the gap the bar draws everywhere else.
    lv_obj_set_x(room_label, home_on ? left - text_ink(name_font, header_name.c_str()).left : left);
    lv_point_t name_size;
    lv_text_get_size(&name_size, header_name.c_str(), name_font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    auto placement = header_bar::place(widths.data(), count, gaps, width, name_size.x);
    lv_obj_set_width(room_label, std::max(1, std::min<int>(name_size.x, placement.name_room)));
    lv_obj_set_height(room_label, lv_font_get_line_height(name_font));

    std::array<bool, header_bar::MAX_ITEMS> icon_on{}, text_on{}, tap_on{};
    // The finger's area of the items: the whole height of the bar and half an item's gap either side, as the home
    // key's.
    const int tap_pad = gaps.item / 2;
    const int tap_band =
        tile_grid && lv_obj_get_y(tile_grid) > 0 ? lv_obj_get_y(tile_grid) : baseline + name_font->line_height;
    bool dial_on = false;
    // The screen's own items on the bar, left edge to right edge, for the finger's area over them.
    int status_left = -1, status_right = -1;
    for (size_t k = placement.first; k < count; ++k) {
      const auto &p = parts[k];
      auto &slot = header_slots[k];
      int x = left + placement.x[k];
      const auto kind = bar.items[p.item].kind;
      if (kind == header_bar::Kind::wifi || kind == header_bar::Kind::link || kind == header_bar::Kind::battery) {
        if (status_left < 0) status_left = x;
        status_right = x + p.width;
      }
      // An entity's item that opens a card, while Home Assistant's values show: a tap opens it.
      if (live && item_action && bar.items[p.item].card != header_bar::NO_CARD && item_taps[k]) {
        lv_obj_set_pos(item_taps[k], std::max(0, x - tap_pad), 0);
        lv_obj_set_size(item_taps[k], p.width + 2 * tap_pad, tap_band);
        lv_obj_set_user_data(item_taps[k], reinterpret_cast<void *>(static_cast<uintptr_t>(p.item)));
        tap_on[k] = true;
      }
      if (p.dial) {
        int top = (middle2 - dial) / 2, stroke = std::max(1, (dial + 5) / 10),
            hand = std::max(1, (dial * 75 + 500) / 1000);
        lv_obj_set_pos(header_ring, x, top);
        lv_obj_set_size(header_ring, dial, dial);
        if (lv_obj_get_style_border_width(header_ring, LV_PART_MAIN) != stroke)
          lv_obj_set_style_border_width(header_ring, stroke, 0);
        int minute = now.is_valid() ? now.hour * 60 + now.minute : 0;
        int key = ((minute * 1024 + x) * 1024 + top) * 64 + dial;
        if (key != header_dial_key) {
          header_dial_key = key;
          float centre = dial / 2.0f, hour_angle = (minute % 720) * 3.14159265f / 360,
                minute_angle = (minute % 60) * 3.14159265f / 30;
          header_points[0] = header_points[2] = {(lv_value_precise_t) centre, (lv_value_precise_t) centre};
          header_points[1] = {(lv_value_precise_t) (centre + 0.24f * dial * sinf(hour_angle)),
                              (lv_value_precise_t) (centre - 0.24f * dial * cosf(hour_angle))};
          header_points[3] = {(lv_value_precise_t) (centre + 0.34f * dial * sinf(minute_angle)),
                              (lv_value_precise_t) (centre - 0.34f * dial * cosf(minute_angle))};
          for (size_t h = 0; h < header_hands.size(); ++h) {
            lv_line_set_points(header_hands[h], header_points + 2 * h, 2);
            lv_obj_set_pos(header_hands[h], x, top);
            set_line_width(header_hands[h], hand);
          }
        }
        dial_on = true;
        continue;
      }
      if (p.icon) {
        set_font(slot.icon, p.font);
        label(slot.icon, tile_icon::utf8(p.icon));
        lv_obj_set_pos(slot.icon, x - p.icon_left, icon_top(p.font, p.icon, middle2));
        const auto &item = bar.items[p.item];
        // The words, icons and dial of the top bar take the slate paint; an item's own colour sits on top of it: an
        // entity's state colour, or the tone a plugin's item says now.
        const bool has_color = p.has_color || item.has_color;
        const uint32_t color = p.has_color ? p.color : item.has_color ? theme::foreground(item.color) : 0;
        if (slot.own != has_color || slot.icon_color != color) {
          if (has_color) lv_obj_set_style_text_color(slot.icon, lv_color_hex(color), 0);
          else lv_obj_remove_local_style_prop(slot.icon, LV_STYLE_TEXT_COLOR, 0);
          slot.own = has_color;
          slot.icon_color = color;
        }
        icon_on[k] = true;
        x += p.icon_w + (p.text_w ? gaps.icon : 0);
      }
      if (p.text_w) {
        label(slot.text, p.text);
        lv_obj_set_pos(slot.text, x - p.text_left, text_top(header_text_font, item_baseline));
        text_on[k] = true;
      }
    }
    for (size_t k = 0; k < header_slots.size(); ++k) {
      set_visible(header_slots[k].icon, icon_on[k]);
      set_visible(header_slots[k].text, text_on[k]);
    }
    for (size_t k = 0; k < item_taps.size(); ++k)
      if (item_taps[k]) set_visible(item_taps[k], tap_on[k]);
    if (status_tap) {
      const bool on = status_left >= 0 && status_action;
      if (on) {
        // The whole height of the bar and half an item's gap either side, as the home key's area.
        const int pad = gaps.item / 2;
        const int band =
            tile_grid && lv_obj_get_y(tile_grid) > 0 ? lv_obj_get_y(tile_grid) : baseline + name_font->line_height;
        lv_obj_set_pos(status_tap, std::max(0, status_left - pad), 0);
        lv_obj_set_size(status_tap, status_right - status_left + 2 * pad, band);
      }
      set_visible(status_tap, on);
    }
    set_visible(header_ring, dial_on);
    for (auto *hand : header_hands) set_visible(hand, dial_on);
  }
}
#endif
