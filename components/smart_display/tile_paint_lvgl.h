// A card's colours, from what its tile is and does. A card whose colours would come out as they are is not painted.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how the card is laid out (tile_layout_lvgl.h) and any colour as a number (theme.h).
// What proves it: web/wasm/test_kept_colour.mjs, web/wasm/test_look.mjs, tests/test_card_look.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What the tile's state means for its colours.
struct TileTone {
  bool available;   // Home Assistant answers for it
  bool on;          // what Home Assistant calls active: the rest is grey (firmware 0.2.71+)
  bool slider_on;   // a closed blind's slider keeps the blind's colour while its card is grey (Tile::slider_active)
  uint32_t accent;  // Home Assistant's colour for the state, and a lamp's own while it is on
};

inline TileTone tile_tone(const Tile &t) {
  TileTone tone{fresh() && t.available(), t.builtin() || (fresh() && t.active()), fresh() && t.slider_active(), 0};
  // A locked lock is inactive in Home Assistant and still green, not grey (--state-lock-locked-color); a lock that
  // waits for the second tap is orange.
  if (t.domain() == Domain::LOCK) {
    tone.on = tone.available;
    tone.accent = lock_accent(t);
    return tone;
  }
  // A lamp's own colour goes through Home Assistant's contrast rule before it reaches the glass (lamp_accent, which the
  // colour card's brightness row asks too): a white bulb keeps the amber of a lamp that is on.
  const bool lamp = t.domain() == Domain::LIGHT && tone.on;
  tone.accent = lamp ? tile_controls::lamp_accent(t) : tile_controls::accent(t);
  return tone;
}

// Everything the paint reads, as one value to compare (PaintedFrom): a card whose background alone changed (firmware
// 0.17.0) or whose colour alone changed (GitHub #349) is painted again, one whose inputs are all as they were is not.
inline PaintedFrom painted_from(const Widgets &w, const Tile &t, const TileTone &tone, theme::Face face, bool bare,
                                bool bold_key, bool tight) {
  const bool lock = t.domain() == Domain::LOCK;
  const bool picture = card_art(t) && w.picture && !lv_obj_has_flag(w.picture, LV_OBJ_FLAG_HIDDEN);
  const int state = (tone.available ? 2 : 0) | (tone.on ? 1 : 0) | (tone.slider_on ? 4 : 0) | (picture ? 8 : 0) |
                    (lock && lock_asking(t, false) ? 16 : 0) |
                    (lock ? (int) (lock_panel::color(t.state) & 0xFF) << 8 : 0);
  uint64_t look = uint64_t(face.key()) | (bare ? 1ull << 27 : 0) | (t.is_button() ? 1ull << 60 : 0) |
                  (bold_key ? 1ull << 61 : 0) | (tight ? 1ull << 62 : 0);
#ifdef SD_MOD_SECTIONS
  // The card's look and what lies behind it are part of what it was painted for: a card that moves into or out of a
  // section whose tiles follow its contrast is painted again (sections::place traded its shared styles already).
  look |= (w.look_other ? 1ull << 25 : 0) | (w.ground_other ? 1ull << 26 : 0) | (uint64_t(w.ground_role) << 32);
#endif
  // A button is painted from its key's colour (docs/BUTTON.md): a colour or its neutral look, apart, as black is one
  // too.
  const uint32_t accent = !t.is_button() ? tone.accent : t.button && t.button->colored ? t.button->color : 1u << 24;
  return {state, look, accent, w.key, t.is_page(), letterboxed(w), slider_bar_shown(t, tone.slider_on), w.drawn};
}

// The card itself: its ground, its line and what a finger on it shows.
inline void paint_ground(Widgets &w, const Tile &t, theme::Face face, bool bare) {
  // Every card, the one over the whole page too, is white or its own pastel (firmware 0.2.77+): the state shows in the
  // icon and the controls, as on the other sizes.
  const bool letterbox = letterboxed(w);
  press_ground(w.tile, letterbox ? theme::color(theme::CAMERA_PAGE) : lv_color_hex(theme::surface(face)));
  set_number(w.tile, LV_STYLE_BORDER_WIDTH, 1);
  // "Background: none" hides only the card; geometry and padding stay identical, and the press still shows because it
  // lives on the PRESSED state: a shade of what the finger sees, what is behind the card there (the page or its
  // section), the card everywhere else. A button's card stays as it is under a finger: its key sinks
  // (button_view::draw).
  set_color(w.tile, LV_STYLE_BG_COLOR,
            lv_color_hex(bare            ? theme::pressed(card_ground(w))
                         : t.is_button() ? theme::surface(face)
                                         : theme::pressed(face)),
            LV_STATE_PRESSED);
  set_number(w.tile, LV_STYLE_BG_OPA, bare && !letterbox ? LV_OPA_TRANSP : LV_OPA_COVER);
  set_number(w.tile, LV_STYLE_BORDER_OPA, bare ? LV_OPA_TRANSP : LV_OPA_COVER);
  // The hairline sets the card off from what is behind it: in a contrast section that is the other look, so a card of
  // the page's own colour takes the other look's line (a light line drew a white frame round a cover on a dark panel).
#ifdef SD_MOD_SECTIONS
  theme::LookScope line_look(w.look_other ||
                             (face.kind == theme::Face::CARD && w.ground_role == theme::SECTION_CONTRAST));
#endif
  set_color(w.tile, LV_STYLE_BORDER_COLOR, lv_color_hex(theme::outline(face)));
}

// The parts of a face or a graph that take the card's colours. The rest paint their own as they are drawn.
inline void paint_parts(Widgets &w, uint32_t state_color, lv_color_t ink, lv_color_t muted, lv_color_t icon,
                        bool available) {
  switch (w.drawn) {
    case Drawn::GRAPH:
      w.graph_line = lv_color_hex(theme::state(state_color));
      w.fill_color = lv_color_hex(theme::area(theme::state(state_color)).ground);
      if (w.parts[0]) set_color(w.parts[0], LV_STYLE_LINE_COLOR, w.graph_line);
      break;
    case Drawn::SUNPATH: paint_sunpath(w, ink, muted); break;
    // The moving hand and its centre stand on the card, not on a disc: the icon's colour on a card, which on a glass of
    // ink is ink (the disc's own ink is paper there, and the hand was not there).
    case Drawn::ANALOG:
    case Drawn::ANALOG_DATE:
    case Drawn::DIGITAL: paint_dial(w, ink, muted, available ? lv_color_hex(theme::icon(state_color)) : icon); break;
    case Drawn::CALM:
    case Drawn::FLIP: paint_face(w, ink, muted, icon); break;
    default: break;
  }
}

// What is on stands on a breath of its own colour with its disc filled, so it is seen from across the room; what is off
// stays as quiet as it is.
inline void light_up(Widgets &w, const Tile &t, const TileTone &tone, theme::Face face, bool bare) {
  const auto d = t.domain();
  const bool lit = !w.key && !w.spot && !w.face && !t.is_button() && !bare && w.circle &&
                   !lv_obj_has_flag(w.circle, LV_OBJ_FLAG_HIDDEN) && tone.on && tone.available &&
                   face.kind == theme::Face::CARD &&
                   (d == Domain::LIGHT || d == Domain::SWITCH || d == Domain::INPUT_BOOLEAN || d == Domain::FAN ||
                    d == Domain::MEDIA_PLAYER || d == Domain::CLIMATE);
  if (lit) {
    const uint32_t ground = theme::tint(tone.accent, theme::dark ? 18 : 30);
    set_color(w.tile, LV_STYLE_BG_COLOR, lv_color_hex(ground));
    set_color(w.tile, LV_STYLE_BORDER_COLOR, lv_color_hex(ground));
    set_color(w.circle, LV_STYLE_BG_COLOR, lv_color_hex(theme::foreground(tone.accent)));
    set_color(w.icon, LV_STYLE_TEXT_COLOR, theme::color(theme::ON_ACCENT));
    set_color(w.value, LV_STYLE_TEXT_COLOR, theme::color(theme::INK_SOFT));
  }
}

inline void paint_card(size_t slot, Widgets &w, const Tile &t) {
  const TileTone tone = tile_tone(t);
  // An alarm panel's circle beats while it counts down or goes off, and springs once when it arms or disarms.
  if (t.domain() == Domain::ALARM_CONTROL_PANEL || t.domain() == Domain::LOCK || w.alarm_look || w.alarm_mark)
    alarm_tile_look(slot, &t);
  // A template tile Home Assistant rendered empty hides its card as "Background: none" does (module text_card).
#ifdef SD_MOD_TEXT_CARD
  const bool bare = t.transparent || w.spot || (t.is_text() && text_card_view::empty(t));
#else
  const bool bare = t.transparent || w.spot;
#endif
  // A plugin tile may give its card a colour of its own (plugin API 0.26, ui::set_card_color): it goes over the tile's.
  const theme::Face face = card_face(w);
  const bool bold_key = t.is_button() && t.button && theme::cap_strong(t.button->paint(), t.button->bold);
  // A large value's small icon (layout_value) stands in a disc hardly larger than itself, or smaller, as the glyph
  // comes from one font or the other: two thirds of the disc or more, where a tile's own disc leaves half around it.
  const int disc = lv_obj_get_style_width(w.circle, LV_PART_MAIN), glyph = line_height(w.icon);
  const bool tight = !w.key && t.display == "watch" && disc * 2 < glyph * 3;
  media_fades(w.value, t);
  const PaintedFrom from = painted_from(w, t, tone, face, bare, bold_key, tight);
  if (w.painted == from && !w.panel_dirty) {
    style_tall(w, t);
    ring_favorite(w, t);
    return;
  }
  w.painted = from;
  w.panel_dirty = false;

  const uint32_t state_color = tone.on ? tone.accent : theme::STATE_OFF;
  // A tile's disc and its glyph say on and off as a pair (theme::tile_disc), a key tile's too, whose circle is the tile
  // itself and carries its words.
  const theme::Dress dress = theme::tile_disc(state_color, tone.available, w.key, tight);
  const auto ground = lv_color_hex(dress.ground), icon = lv_color_hex(dress.ink);
  const auto ink = theme::color(theme::INK);
  const auto muted = w.key ? lv_color_hex(theme::on_key(state_color, tone.available))
                           : theme::color(face.kind != theme::Face::CARD ? theme::SLATE : theme::MUTED);
  // Off: a grey track without fill or handle, as in Home Assistant.
  const uint32_t fill = tone.slider_on ? tone.accent : theme::STATE_OFF;
  set_color(w.slider, LV_STYLE_BG_COLOR, lv_color_hex(theme::state(fill)), LV_PART_INDICATOR);
  set_color(w.slider, LV_STYLE_BG_COLOR, lv_color_hex(theme::track(fill)), LV_PART_MAIN);
  slider_bar(w.slider, slider_bar_shown(t, tone.slider_on));

  paint_ground(w, t, face, bare);
  set_color(w.circle, LV_STYLE_BG_COLOR, ground);
  // A button's icon stands on its key with no disc of its own (docs/BUTTON.md).
  set_number(w.circle, LV_STYLE_BG_OPA, t.is_button() ? LV_OPA_TRANSP : LV_OPA_COVER);
  theme::rim(w.circle, !w.key && dress.rim > 0);
  set_color(w.icon, LV_STYLE_TEXT_COLOR, icon);
#ifdef SD_MOD_LIVING_ICONS
  // One thing moves on a tile: where a bar of modes shows the one at work, the tile's own icon stands.
  living_icons::dress(w.icon, tone.available && !w.key && tile_controls::at_work(t) && !mode_bar_segments(w));
#endif
  // A key is its circle: the card takes the circle's colour and its press, with no border (firmware 0.8.0+).
  if (w.key) {
    set_color(w.tile, LV_STYLE_BG_COLOR, ground);
    set_color(w.tile, LV_STYLE_BG_COLOR,
              lv_color_hex(theme::pressed(tone.available ? theme::tint(state_color, 38) : theme::hex(theme::TRACK))),
              LV_STATE_PRESSED);
    set_number(w.tile, LV_STYLE_BG_OPA, LV_OPA_COVER);
    set_number(w.tile, LV_STYLE_BORDER_OPA, LV_OPA_TRANSP);
    theme::rim(w.tile, dress.rim > 0);
  }
  set_color(w.unit, LV_STYLE_TEXT_COLOR, theme::color(t.is_page() ? theme::CHEVRON : theme::SLATE));
  set_color(w.title, LV_STYLE_TEXT_COLOR, ink);
  set_color(w.value, LV_STYLE_TEXT_COLOR, muted);
  // A button is its key (button_view::paint): no card around it, its words in its key's ink.
  if (t.is_button() && !w.spot) button_view::paint(w, t, bold_key);
  else set_number(w.tile, LV_STYLE_BG_OPA, LV_OPA_COVER, LV_STATE_PRESSED);
  // The controls take the state's colour even while the card is grey: a closed blind's position slider stays coloured
  // (Tile::slider_active), while the slider of something off turns grey and the Off mode key has a grey of its own.
  style_panel(w, t, lv_color_hex(theme::state(tone.accent)), ink);
  style_tall(w, t);
  ring_favorite(w, t);
  paint_parts(w, state_color, ink, muted, icon, tone.available);
  light_up(w, t, tone, face, bare);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
