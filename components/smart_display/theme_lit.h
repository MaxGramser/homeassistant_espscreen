// The stylesheet of a glass that is lit (docs/GLASS_KINDS.md): what every part of theme_parts.h is where a pixel is a
// colour and a frame is free. A state is a colour, a part that waits is paler, a key is a shade of its card, and a
// picture carries words under a shade.
//
// Included by theme_parts.h, inside the pure half of theme.h, and by nothing else: read by itself this file is empty.
// Its twin is theme_ink.h: the same names, each as a glass of ink shows it. A card never names either; it asks
// theme_parts.h for the part.
#if defined(THEME_READS_A_STYLESHEET) && !defined(THEME_LIT_STYLESHEET)
#define THEME_LIT_STYLESHEET 1

namespace theme::on_lit {

// ---- a state's colour
// Grey is what Home Assistant draws for something off; the add-on's timelines add a lighter grey for off and one for no
// data. Those greys come from the table; every other state colour stays itself, or is the theme's own for that state.
inline uint32_t state(uint32_t color) {
  color = state_of_the_theme(color);
  if (color == STATE_OFF) return hex(OFF);
  if (color == standard::ROLES[HISTORY_OFF].light || color == ROLES[HISTORY_OFF].light) return hex(HISTORY_OFF);
  if (color == standard::ROLES[HISTORY_EMPTY].light || color == ROLES[HISTORY_EMPTY].light) return hex(HISTORY_EMPTY);
  return color;
}
// Drawn as a glyph, a line or words on the page or a card. Dark lifts the deep ones (indigo, purple) until they read
// on graphite.
inline uint32_t foreground(uint32_t color) {
  color = state(color);
  if (!deep()) return color;
  const uint32_t l = lightness(color);
  return l >= 110 ? color : mix(color, 0xFFFFFF, static_cast<uint8_t>(255 - (110 - l) * 3 / 2));
}
// The colour at `amount` over the card, and a little more over a dark one, where the same share would vanish; a theme
// with quieter or stronger grounds says so (THEME_TINT).
inline uint32_t tint(uint32_t color, uint8_t amount) {
  color = state(color);
  const unsigned share = (deep() ? amount + amount / 3 + 8 : amount) * THEME_TINT / 100;
  return mix(color, hex(CARD), static_cast<uint8_t>(share > 255 ? 255 : share));
}
inline uint32_t field(uint32_t color, uint8_t amount) { return tint(color, amount); }
// A touch darker in light, so a pale bulb still shows; a touch lighter in dark.
inline uint32_t icon(uint32_t color) {
  color = state(color);
  return deep() ? mix(foreground(color), 0xFFFFFF, 230) : mix(color, 0x333333, 205);
}
inline uint32_t disc(uint32_t color) { return tint(color, 38); }
inline uint32_t on_disc(uint32_t color) { return icon(color); }
inline uint32_t track(uint32_t color) { return tint(color, 51); }
inline uint32_t rail(uint32_t quiet, uint32_t) { return quiet; }
inline uint32_t wash(uint32_t color, uint32_t ground, uint8_t amount) { return mix(color, ground, amount); }
inline uint32_t unlit(uint32_t ink, uint32_t ground, uint8_t amount) { return mix(ink, ground, amount); }
inline uint32_t mark(uint32_t color) { return color; }
inline uint32_t stage_mark(Role role) { return hex(role); }
inline uint32_t absent() { return hex(OFF); }
inline uint32_t soft(uint32_t words, uint32_t ground, uint8_t amount) { return mix(words, ground, amount); }
inline uint32_t chosen(uint32_t color) { return color; }
inline uint32_t scrim() { return hex(SCRIM); }
inline uint32_t toggle_knob(bool) { return hex(KNOB); }
inline uint32_t key_swatch(uint32_t key) { return key; }

// ---- a card and what stands in it
inline uint32_t key_on(uint32_t card, uint8_t depth) {
  return deep() ? mix(card, 0xFFFFFF, static_cast<uint8_t>(255 - (255 - depth) * 3 / 2)) : mix(card, 0x000000, depth);
}
// An eighth of the way to black on a light card and to white on a dark one, the same share on white, on a pastel and on graphite.
inline uint32_t pressed(uint32_t card) { return mix(card, deep() ? 0xFFFFFF : 0x000000, 224); }
inline uint32_t surface(Face f) {
  switch (f.kind) {
    case Face::SWATCH: return deep() ? SWATCHES[f.swatch].dark : SWATCHES[f.swatch].light;
    case Face::INSTRUMENT: return hex(INSTRUMENT);
    default: return hex(CARD);
  }
}
// Any light value that is no swatch stands as it is in the light look and is the card in the dark one.
inline uint32_t surface(uint32_t own) {
  if (!own) return hex(CARD);
  if (!deep()) return own;
  for (const auto &s : SWATCHES) if (s.light == own) return s.dark;
  return hex(CARD);
}
// The card's own colour a little darker in light, a little lighter in dark.
inline uint32_t outline(Face f) {
  switch (f.kind) {
    case Face::SWATCH: return deep() ? mix(surface(f), 0xFFFFFF, 232) : mix(SWATCHES[f.swatch].light, 0x000000, 220);
    case Face::INSTRUMENT: return hex(INSTRUMENT_LINE);
    default: return hex(LINE);
  }
}
inline uint32_t outline(uint32_t own) {
  if (!own) return hex(LINE);
  return deep() ? mix(surface(own), 0xFFFFFF, 232) : mix(own, 0x000000, 220);
}
// An instrument's face is dark in both looks, so it goes towards white in both.
inline uint32_t pressed(Face f) { return mix(surface(f), deep() || f.kind == Face::INSTRUMENT ? 0xFFFFFF : 0x000000, 224); }
// A button's key. Neutral: the stepper's key (white by day, graphite at night) on a grey edge, words in ink and the
// icon in the screen's blue. Pure white and pure black: that face exactly, with dark words on white and white on
// black, on a grey edge. In a colour, soft (the default): a pastel
// of the colour as a card's disc has it, as strong as the words in ink still read on at 4.5:1, and the icon in the
// colour, made deeper where it would read under 3:1 on the pastel. In a colour, bold: the colour itself, with white
// words where they read at 3:1 (WCAG's rule for large and bold words) on the colour or on it made up to two steps
// deeper, which the face then takes, and dark words on a colour too light for that (yellow, lime, amber).
// The key is as flat as a card, with a card's hairline, and stands on a low edge of the face's colour deeper (no light
// from above and no shadow: it stood higher than the cards round it, docs/BUTTON.md); under a finger the face goes a
// shade deeper still. The line is the card's own on the neutral key and the face's colour a little deeper by day and
// lighter at night on any other, and black's edge at night where black would melt into the page.
inline Cap cap(int32_t color, bool down, bool bold) {
  Cap c;
  const bool dark = deep();
  const bool neutral = color < 0, white = color == 0xFFFFFF, black = color == 0;
  const uint32_t rgb = neutral ? 0 : uint32_t(color);
  uint32_t face = hex(STEPPER_KEY);
  if (neutral) {
    c.ink = hex(INK);c.soft = hex(MUTED);c.icon = hex(ACCENT);
  } else if (white || black) {
    face = rgb;
    c.ink = c.soft = c.icon = white ? 0x1C1C1C : 0xFFFFFF;
  } else if (!bold) {
    // The pastel as strong as the words on it still read at 4.5:1 (a light colour in dark goes towards the card).
    c.ink = hex(INK);c.soft = hex(MUTED);c.icon = icon(rgb);
    int amount = dark ? 70 : 56;
    face = tint(rgb, uint8_t(amount));
    while (amount > 16 && contrast(c.ink, face) < 4.5f) face = tint(rgb, uint8_t(amount -= 8));
    for (int step = 0; step < 6 && contrast(c.icon, face) < 3.0f; ++step) c.icon = mix(dark ? 0xFFFFFF : 0x000000, c.icon, 40);
  } else {
    uint32_t deeper = rgb;
    for (int step = 0; step < 2 && contrast(0xFFFFFF, deeper) < 3.0f; ++step) deeper = mix(0x000000, deeper, 18);
    face = rgb;
    if (contrast(0xFFFFFF, deeper) >= 3.0f) { face = deeper;c.ink = 0xFFFFFF; }
    else c.ink = 0x1C1C1C;
    c.soft = c.icon = c.ink;
  }
  const bool strong = white || black || (bold && !neutral);
  const uint32_t rest = face;
  if (down) face = black ? mix(0xFFFFFF, face, 22) : mix(dark && !strong ? 0xFFFFFF : 0x000000, face, 14);
  c.face = face;
  c.foot = neutral ? mix(0x000000, rest, dark ? 120 : 52) : black ? 0x404040 : white ? 0xBDBDBD
         : bold ? mix(0x000000, rest, 92) : tint(rgb, dark ? 120 : 130);
  c.line = neutral ? hex(LINE) : black && dark ? c.foot : dark ? mix(rest, 0xFFFFFF, 232) : mix(rest, 0x000000, 220);
  c.rim = THEME_LINE_KEY;
  c.sinks = DRAWINGS.button == ButtonForm::raised;
  return c;
}

// ---- lines and strengths
inline int hairline() { return THEME_LINE_KEY; }
inline int card_line() { return THEME_LINE_CARD; }
inline int bar_line() { return THEME_LINE_BAR; }
inline int list_line() { return THEME_LINE_CARD; }
inline int shape_rim() { return THEME_LINE_PART; }
inline bool lined() {
#ifdef THEME_HAS_PARTS
  return true;
#else
  return THEME_LINE_PART > 0;
#endif
}
inline uint32_t line(uint32_t color) { return color; }
inline uint8_t gone(uint8_t opa) { return opa; }
inline uint8_t whole(uint8_t opa) { return opa; }
inline uint8_t solid(uint8_t opa) { return opa; }
inline bool shades() { return true; }
inline bool stage_coloured(bool own) { return own; }

// ---- a full-glass view that is dark in both looks: a player, a clock at rest
inline uint32_t stage_ground(uint32_t own) { return own; }
inline uint32_t stage_ink() { return hex(CAMERA_INK); }

// ---- the theme's rules for a part
// A colour of a rule over what is under it. STATE is the colour the card named, as a fill or, for words and lines, as it
// reads on a card.
inline uint32_t tone(const Tone &t, uint32_t color, uint32_t under, uint32_t own, bool written) {
  uint32_t full = own;
  switch (t.from) {
    case Tone::NONE: return under;
    case Tone::STATE: full = written ? foreground(color) : state(color); break;
    case Tone::ROLE: full = hex(static_cast<Role>(t.role)); break;
    case Tone::OWN: full = deep() ? t.dark : t.light; break;
    case Tone::CONTRAST: full = contrast(0xFFFFFF, under) >= contrast(0x141414, under) ? 0xFFFFFF : 0x141414; break;
    default: break;
  }
  return t.share >= 100 ? full : mix(full, under, static_cast<uint8_t>(t.share * 255 / 100));
}
// `own` is the part as the standard theme has it; what the theme says of it lies over that. A rule that changes the ground
// and names no ink keeps what stands on it readable: the part's own ink, or else the colour or the ink that reads there.
inline Dress dressed([[maybe_unused]] Part part, [[maybe_unused]] When when, [[maybe_unused]] uint32_t color, [[maybe_unused]] uint32_t under, Dress own) {
#ifdef THEME_HAS_PARTS
  const Rule &r = rule(part, when);
  if (!r.given()) return own;
  Dress d = own;
  if (r.ground.from) { d.ground = tone(r.ground, color, under, own.ground, false); d.opa = r.ground.from == Tone::NONE ? 0 : 255; }
  const uint32_t stands_on = d.opa ? d.ground : under;
  if (r.ink.from) d.ink = r.ink.from == Tone::STATE ? readable(tone(r.ink, color, stands_on, own.ink, true), stands_on) : tone(r.ink, color, stands_on, own.ink, true);
  else if (r.ground.from && contrast(d.ink, stands_on) < 2.5f) d.ink = contrast(foreground(color), stands_on) >= 2.5f ? foreground(color) : tone(Tone{Tone::CONTRAST}, 0, stands_on, 0, true);
  if (r.width >= 0) d.rim = static_cast<uint8_t>(r.width);
  else if (r.line.from && r.line.from != Tone::NONE && !d.rim) d.rim = static_cast<uint8_t>(THEME_LINE_PART > 0 ? THEME_LINE_PART : 1);
  if (r.line.from == Tone::NONE) d.rim = 0;
  else if (r.line.from) d.line = tone(r.line, color, stands_on, own.line, true);
  else if (!d.line) d.line = hex(RIM);
  return d;
#else
  return own;
#endif
}

// ---- parts with a ground and what stands on it
inline Dress state_disc(uint32_t color, bool available, bool on, uint8_t amount) {
  const Dress own{available ? tint(color, amount) : hex(TRACK), available ? icon(color) : hex(OFF)};
  return dressed(Part::disc, on && available && state(color) != hex(OFF) ? When::on : When::rest, available ? color : hex(OFF), hex(CARD), own);
}
// Whether an icon stands in a disc at all: without a ground and a line it is a glyph, and takes a glyph's room.
inline bool disc_shown() {
  const Rule &r = rule(Part::disc, When::on);
  return r.ground.from != Tone::NONE || r.line.from > Tone::NONE || r.width > 0;
}
inline Dress icon_disc(uint32_t color, bool available, uint8_t amount, bool) { return state_disc(color, available, true, amount); }
inline Dress tile_disc(uint32_t color, bool available, bool, bool) { return state_disc(color, available, true, 38); }
inline uint32_t on_key(uint32_t, bool) { return hex(INK); }
inline uint32_t name_ink(uint32_t color, bool on, uint32_t quiet, uint32_t ground) {
  return reading(dressed(Part::name, on ? When::on : When::rest, color, ground, {ground, quiet}).ink, quiet, ground);
}
inline uint32_t value_ink(uint32_t color, bool on, uint32_t quiet, uint32_t ground) {
  return reading(dressed(Part::value, on ? When::on : When::rest, color, ground, {ground, quiet}).ink, quiet, ground);
}
inline Worn worn_card([[maybe_unused]] uint32_t color, [[maybe_unused]] bool on, [[maybe_unused]] uint32_t under, [[maybe_unused]] Face face, [[maybe_unused]] uint32_t line) {
  Worn w;
#ifdef THEME_HAS_PARTS
  const When when = on ? When::on : When::rest;
  if (!rule(Part::tile, when).given()) return w;
  w.given = true;
  w.card = dressed(Part::tile, when, state(color), under, {surface(face), hex(INK), 255, static_cast<uint8_t>(card_line()), line});
  w.pressed = pressed(w.card.opa ? w.card.ground : under);
  // A ground hardly apart from the card's own changes nothing of what stands on it.
  w.covers = w.card.opa && contrast(w.card.ground, surface(face)) > 1.3f;
  if (!w.covers) return w;
  w.ink = w.card.ink;
  // What is drawn is large enough to keep the state's colour where that is only told apart from the ground.
  w.drawn = contrast(foreground(color), w.card.ground) > 1.7f ? foreground(color) : w.ink;
  w.track = mix(w.drawn, w.card.ground, 70);
  w.disc = rule(Part::disc, When::on).ground.from != Tone::STANDARD;
#endif
  return w;
}
inline Arrangement arranged(Form form) { return arrangement(form); }
inline Drawings drawings() { return DRAWINGS; }
inline Dress half(bool chosen) { return {hex(chosen ? CARD : TRACK), hex(chosen ? INK : MUTED)}; }
inline Dress pager_dot(bool current, Role rest, uint8_t rest_opa) {
  return {hex(current ? INK : rest), 0, static_cast<uint8_t>(current ? 255 : rest_opa)};
}
inline Dress area(uint32_t colour) { return {colour, colour, fill_opacity()}; }
inline int pager_span() { return 1; }
inline Dress haze(uint32_t words, uint8_t opa) { return {words, words, opa}; }
inline Dress rail(uint32_t words, uint32_t ground, uint8_t amount) { return {mix(words, ground, amount), words}; }
inline Dress orb(uint32_t color, bool) { return {color, color}; }

// ---- a calendar's own colour (Home Assistant's, from its registry or the frontend's palette): an event's pale block,
// the words on it, a progress track, and what is past, a step towards the card. The same shares as Apple's and the
// frontend's events: the colour reads, the words stay dark (light in dark).
inline uint32_t calendar_key(uint32_t c) { return c; }
inline uint32_t calendar_block(uint32_t c) { return deep() ? mix(c, hex(CARD), 80) : mix(c, hex(CARD), 58); }
inline uint32_t calendar_ink(uint32_t c) { return deep() ? mix(c, 0xFFFFFF, 110) : mix(c, 0x000000, 120); }
inline uint32_t calendar_track(uint32_t c) { return deep() ? mix(c, hex(CARD), 90) : mix(c, hex(CARD), 70); }
inline uint32_t calendar_past(uint32_t c) { return mix(c, hex(CARD), 130); }
inline uint32_t calendar_key_past(uint32_t c) { return calendar_past(c); }
inline uint32_t calendar_block_past(uint32_t c) { return calendar_past(calendar_block(c)); }
inline uint32_t calendar_ink_past(uint32_t c) { return mix(calendar_ink(c), hex(CARD), 150); }

// ---- the clock faces of the screensaver (module_clock_faces.cpp), each in the face's own look
inline uint32_t tone(Role r, bool in_dark) { return in_dark ? ROLES[r].dark : ROLES[r].light; }
inline ClockTones clock(bool in_dark) {
  ClockTones k;
  k.face = in_dark ? tone(CAMERA_PAGE, true) : tone(PAGE, false);
  k.ink = tone(INK, in_dark);
  k.soft = mix(k.ink, k.face, 150);
  k.tick = mix(k.ink, k.face, in_dark ? 225 : 235);
  k.minor = mix(k.ink, k.face, in_dark ? 120 : 110);
  k.hand = tone(CLOCK_HAND, in_dark);
  k.edge = in_dark ? k.face : mix(k.ink, k.face, 200);
  k.accent = ha::ORANGE;
  k.raised = tone(CARD, in_dark);
  k.hands_rimmed = !in_dark;
  return k;
}
inline BauhausTones bauhaus(bool in_dark) {
  BauhausTones b;
  b.cream = tone(BAUHAUS_CREAM, in_dark);
  b.black = tone(BAUHAUS_BLACK, in_dark);
  b.red = tone(BAUHAUS_RED, in_dark);
  b.yellow = tone(BAUHAUS_YELLOW, in_dark);
  b.blue = tone(BAUHAUS_BLUE, in_dark);
  b.hand = in_dark ? tone(BAUHAUS_CREAM, false) : tone(BAUHAUS_BLACK, false);
  b.mark = b.red;
  b.face = in_dark ? b.black : b.cream;
  return b;
}

}  // namespace theme::on_lit

#endif  // THEME_READS_A_STYLESHEET
