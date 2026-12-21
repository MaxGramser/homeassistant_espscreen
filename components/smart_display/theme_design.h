#pragma once
// The theme a board was built with, as the code reads it (docs/THEMES.md), in four layers: the base (the corner of every
// kind of shape, the width of every kind of line), the parts (what a thing is made of in each of its states), the tiles
// (where their icon, name and value stand) and the drawings (the form of a slider, a switch, a dial, a graph, the page).
// The colours of the theme are in theme.h, in the table they replace; its fonts are the font files of the board profile
// (packages/themes).
//
// A theme is one folder, packages/themes/<name>, with its theme.yaml. The component (__init__.py) turns it into the THEME_
// defines below, and nothing here is looked up while the screen runs: a theme is part of the build, and another theme is
// another build.
// Without the defines, which is how a PC test and a board without a theme read this file, every value is the standard's.
//
// A card asks for the corner of a shape and says what it is in the standard theme: theme::corner(Shape::key, 12). It
// never writes a corner or the width of a card's line of its own; tests/test_theme_design.py holds that.
//
// Free of LVGL.
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "ui_scale.h"

namespace theme {

// What a rounded thing is. A thing that is round because of what it is (a dial, a clock's face, the sun, a dot, a
// spinner, a robot seen from above) is none of these and stays round in every theme.
enum class Shape : uint8_t {
  card,       // a tile, a card of a full page, a row of the settings
  sheet,      // what lies over a page: the alert, a drawer, a panel, the keyboard
  key,        // a key with a soft corner: a keypad's, a text field, a row under a finger, a badge
  button,     // a wide key with words that ends in half circles
  round_key,  // a key as wide as it is high: back, close, - and +, play
  segment,    // a row of choices in one track, and the choice in it
  disc,       // the ground of an icon
  toggle,     // a switch and its knob
  slider,     // the track of a slider and its fill
  handle,     // the bar inside a slider's fill
  knob,       // the round knob of a slider
  bar,        // a thin bar that fills: progress, a meter
  picture,    // a cover, a camera's picture in a card
  chip,       // a small label over a picture or a card
  COUNT
};
constexpr int ROUND = 0x7FFF;  // LV_RADIUS_CIRCLE: as round as the shape's own size lets it be
constexpr int OWN = -1;        // the corner the card gives it

struct Corners { int16_t at[static_cast<size_t>(Shape::COUNT)]; };
// The editor's preview is one program for every screen, so there a theme is handed over before anything is drawn
// (theme_live.h) and what is a constant on a board is a value: THEME_LIVE, which no board and no board's test has.
#ifdef THEME_LIVE
#define THEME_VALUE inline
struct Design { int card = 1, key = 1, part = 0, bar = 1, strokes = 100, tints = 100, graph_fill = 100; };
inline Design design;
#define THEME_LINE_CARD ::theme::design.card
#define THEME_LINE_KEY ::theme::design.key
#define THEME_LINE_PART ::theme::design.part
#define THEME_LINE_BAR ::theme::design.bar
#define THEME_STROKE ::theme::design.strokes
#define THEME_TINT ::theme::design.tints
#define THEME_GRAPH_FILL ::theme::design.graph_fill
#else
#define THEME_VALUE inline constexpr
#endif
constexpr Corners corners_of_the_theme() {
  Corners c{};
  for (size_t i = 0; i < static_cast<size_t>(Shape::COUNT); ++i) c.at[i] = OWN;
#ifdef THEME_SHAPES
#define THEME_ONE(shape, corner) c.at[static_cast<size_t>(Shape::shape)] = corner;
  THEME_SHAPES(THEME_ONE)
#undef THEME_ONE
#endif
  return c;
}
THEME_VALUE Corners CORNERS = corners_of_the_theme();
// The corner of a shape in this board's pixels: the theme's, a size of the reference look like every other size
// (ui::px), or else `own`, what the standard theme draws there. An own corner that is no size of its own is the round
// end of a pill, a disc or a knob.
inline int corner(Shape shape, int own = ROUND) {
  const int set = CORNERS.at[static_cast<size_t>(shape)];
  return set == OWN ? own : set == ROUND ? ROUND : ui::px(set);
}

// ---- lines, in pixels of the glass on a glass that is lit
#ifndef THEME_LINE_CARD
#define THEME_LINE_CARD 1  // around a card
#endif
#ifndef THEME_LINE_KEY
#define THEME_LINE_KEY 1  // around a key that has the colour of its card
#endif
#ifndef THEME_LINE_PART
#define THEME_LINE_PART 0  // around every other ground: a round key, a track, an empty switch. The standard has none
#endif
#ifndef THEME_LINE_BAR
#define THEME_LINE_BAR 1  // around the bar with the back key, over a card's page
#endif
// ---- drawings
#ifndef THEME_STROKE
#define THEME_STROKE 100  // the width of a drawn line (a dial's arc, a graph, a meter), in percent of the standard's
#endif
#ifndef THEME_TINT
#define THEME_TINT 100  // the strength of a pale ground in a state's colour, in percent of the standard's
#endif
#ifndef THEME_GRAPH_FILL
#define THEME_GRAPH_FILL 100  // the strength of the soft area under a graph, in percent of the standard's
#endif
// The width of a drawn line of the standard theme in this one, never less than a pixel.
inline int stroke(int width) { return THEME_STROKE == 100 || width <= 0 ? width : std::max(1, (width * THEME_STROKE + 50) / 100); }

// ---- parts: what a thing is made of, in each state it can be in (docs/THEMES.md, `parts`)
// The names a theme can give rules to. A card says which of these a thing is (theme::dress, at the end of theme.h) after
// it painted the standard theme's look on it; it never asks what the theme makes of it.
enum class Part : uint8_t {
  tile,      // a tile that is a plain card: `on` while what it stands for is on
  disc,      // the ground of a tile's icon and the icon on it
  name,      // a tile's name
  value,     // a tile's value
  key,       // a key with a glyph or words: back, - and +, a keypad's, a wide tile's; `on` while it is lit
  main_key,  // the one key of a card that stands out: play, confirm, the first choice
  track,     // the ground a row of choices or a stepper stands on
  choice,    // one of a row of choices: `on` the chosen one
  COUNT
};
enum class When : uint8_t { rest, on, pressed, COUNT };
// A colour of a rule: where it comes from, and how much of it lies over what is under it.
struct Tone {
  enum From : uint8_t { STANDARD, NONE, STATE, ROLE, OWN, CONTRAST };
  uint8_t from = STANDARD, role = 0, share = 100;  // STATE: the colour the card names; CONTRAST: ink that reads on the ground
  uint32_t light = 0, dark = 0;                    // OWN
};
struct Rule {
  Tone ground, ink, line;
  int8_t width = -1;  // of the line, in pixels of the glass; -1 for the one it has
  constexpr bool given() const { return ground.from || ink.from || line.from || width >= 0; }
};
struct Rules { Rule at[static_cast<size_t>(Part::COUNT)][static_cast<size_t>(When::COUNT)]; };
constexpr Rules rules_of_the_theme() {
  Rules r{};
#ifdef THEME_PARTS
#define THEME_ONE(part, when, g0, g1, g2, g3, g4, i0, i1, i2, i3, i4, l0, l1, l2, l3, l4, width) \
  r.at[static_cast<size_t>(Part::part)][static_cast<size_t>(When::when)] = Rule{{g0, g1, g2, g3, g4}, {i0, i1, i2, i3, i4}, {l0, l1, l2, l3, l4}, width};
  THEME_PARTS(THEME_ONE)
#undef THEME_ONE
#endif
  return r;
}
THEME_VALUE Rules RULES = rules_of_the_theme();
// Whether this build has rules at all: without them theme::dress() is an empty call.
#if defined(THEME_PARTS) || defined(THEME_LIVE)
#define THEME_HAS_PARTS
#endif
inline const Rule &rule(Part part, When when) { return RULES.at[static_cast<size_t>(part)][static_cast<size_t>(when)]; }

// ---- tiles: where the icon, the name and the value of a tile stand, for each form a tile can have (tile_arrange.h)
enum class Form : uint8_t {
  small,    // one cell: icon, name, value
  strip,    // the same over a slider or a graph along its foot
  wide,     // more than one cell wide, beside its control or its graph
  tall,     // more than one cell high, with nothing else on it
  heading,  // the head of a tall tile or a full page, over its controls
  number,   // a sensor that shows its value large
  COUNT
};
// One of a tile's three things in its place. In the order they are read: along a row, then the next row.
struct Place {
  enum What : uint8_t { NOTHING, ICON, NAME, VALUE };
  uint8_t what = NOTHING;
  uint8_t size = 0;    // how many steps larger than the look's; 9 for the largest there is room for
  bool right = false;  // at the right end of its row, with what follows it
  bool row = false;    // starts a row
  bool apart = false;  // that row stands as far from the one above as the room lets it
};
struct Arrangement { Place at[3]; constexpr bool given() const { return at[0].what != Place::NOTHING; } };
struct Arrangements { Arrangement at[static_cast<size_t>(Form::COUNT)]; };
constexpr Place place_of(int code) {
  return {static_cast<uint8_t>(code & 3), static_cast<uint8_t>(code >> 2 & 15), (code >> 6 & 1) != 0, (code >> 7 & 1) != 0, (code >> 8 & 1) != 0};
}
constexpr Arrangements arrangements_of_the_theme() {
  Arrangements a{};
#ifdef THEME_TILES
#define THEME_ONE(form, first, second, third) \
  a.at[static_cast<size_t>(Form::form)] = Arrangement{{place_of(first), place_of(second), place_of(third)}};
  THEME_TILES(THEME_ONE)
#undef THEME_ONE
#endif
  return a;
}
THEME_VALUE Arrangements ARRANGEMENTS = arrangements_of_the_theme();
#if defined(THEME_TILES) || defined(THEME_LIVE)
#define THEME_HAS_TILES
#endif
inline const Arrangement &arrangement(Form form) { return ARRANGEMENTS.at[static_cast<size_t>(form)]; }

// ---- drawings: the form of what is drawn (theme_drawings.h draws them, `drawings` in a theme). The first of each is
// the standard theme's, which its card draws by itself; `own` is a drawing the theme brings (its drawings.h).
enum class SliderForm : uint8_t { bar, scale, dots, blocks, fader, own };
enum class ToggleForm : uint8_t { pill, box, lamp, own };
enum class DialForm : uint8_t { arc, ticks, dots, own };
enum class GraphForm : uint8_t { line, steps, bars, dots, own };
enum class PageForm : uint8_t { plain, dots, grid, lines, own };
enum class ButtonForm : uint8_t { raised, flat };
struct Drawings {
  SliderForm slider = SliderForm::bar;
  ToggleForm toggle = ToggleForm::pill;
  DialForm dial = DialForm::arc;
  GraphForm graph = GraphForm::line;
  PageForm page = PageForm::plain;
  ButtonForm button = ButtonForm::raised;
};
constexpr Drawings drawings_of_the_theme() {
  Drawings d{};
#ifdef THEME_DRAWINGS
#define THEME_ONE(what, Kind, form) d.what = Kind::form;
  THEME_DRAWINGS(THEME_ONE)
#undef THEME_ONE
#endif
  return d;
}
THEME_VALUE Drawings DRAWINGS = drawings_of_the_theme();
#if defined(THEME_DRAWINGS) || defined(THEME_LIVE)
#define THEME_HAS_DRAWINGS
#endif

}  // namespace theme
