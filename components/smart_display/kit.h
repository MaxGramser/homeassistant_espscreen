#pragma once
// The parts every page and card is built of: a box, a card, words, a key, a row of choices, a slider. One of each, so a
// key on a settings page is made the way a key on a player's card is, and a change to all of them is a change here.
//
// A part is made with its properties by name, as a component is given its props. What is not named is as most of them
// are, and the struct of each part says what it takes:
//
//   auto *more = kit::key(root, {.at = slot, .icon = glyph::PLUS, .on_tap = more_tapped});
//   auto *play = kit::key(root, {.at = slot, .icon = glyph::PLAY, .tone = kit::ACCENT, .on_tap = play_tapped});
//   kit::words(card, t.name, {.x = pad, .y = pad, .w = width, .font = title, .align = LV_TEXT_ALIGN_CENTER});
//
// What it knows nothing of: a tile, an entity, a card or what a tap does. What a card's key does and when it may is
// card_keys_lvgl.h's; how a page is laid out is the plain header beside each page (media_card.h, settings_screen.h).
// Colours come from the theme by role (theme.h), and what differs on a glass of ink is asked of the theme there, so a
// part looks right on both.
//
// Its functions stand in kit.cpp, one copy for the whole firmware. A new property: a member with the default that
// changes nothing for the parts there are. What proves it: tools/compare_glass.py (every card and page, to the pixel),
// tests/test_kit.py (no page makes a key or a slider of its own).
#include <string>
#include <vector>
#include "lvgl.h"
#include "key_sizes.h"
#include "rect.h"
#include "theme.h"

namespace kit {
using ui::Rect;

constexpr int ROUND = LV_RADIUS_CIRCLE;   // a corner as round as the part is high
constexpr int CONTENT = LV_SIZE_CONTENT;  // as large as what stands in it

// A colour: a role of the theme, looked up when the part is painted, or one that comes from elsewhere (a state's, a
// cover's), as 0xRRGGBB. NONE is no colour: the part shows what lies under it.
class Colour {
 public:
  constexpr Colour() = default;
  constexpr Colour(theme::Role role) : value_(role), kind_(ROLE) {}
  constexpr Colour(uint32_t rgb) : value_(rgb), kind_(RGB) {}
  constexpr explicit operator bool() const { return kind_ != NOTHING; }
  constexpr bool by_role() const { return kind_ == ROLE; }
  constexpr bool is(theme::Role role) const { return kind_ == ROLE && value_ == role; }
  constexpr theme::Role role() const { return static_cast<theme::Role>(value_); }
  uint32_t hex() const { return kind_ == ROLE ? theme::hex(role()) : value_; }
  lv_color_t color() const { return lv_color_hex(hex()); }

 private:
  enum Kind : uint8_t { NOTHING, ROLE, RGB };
  uint32_t value_ = 0;
  Kind kind_ = NOTHING;
};

inline constexpr Colour NONE{};

// ---- A box: a ground of a colour. A room: a place without one, for other parts ----
struct Box {
  Rect at;
  Colour ground = NONE;
  int radius = 0;
  Colour line = NONE;   // a hairline around it
  bool stands = false;  // it has to be told from what is under it: on a glass of ink, a ground of paper takes its rim
};

// A finger on either goes to what it stands in, until it is made to answer one itself.
lv_obj_t *box(lv_obj_t *parent, const Box &props);
// Without a place, whoever makes the room places it later.
inline lv_obj_t *room(lv_obj_t *parent, const Rect &at = {}) { return box(parent, {at}); }
// A part that stands already, put at `at` with that size.
inline void place(lv_obj_t *part, const Rect &at) {
  lv_obj_set_pos(part, at.x, at.y);
  lv_obj_set_size(part, at.w, at.h);
}

// A room its maker draws itself: `draw` hears LV_EVENT_DRAW_MAIN, with `user` as its data.
lv_obj_t *canvas(lv_obj_t *parent, lv_event_cb_t draw, const Rect &at = {}, void *user = nullptr);
// A room a finger scrolls up and down, with a thin bar at its side while it moves.
lv_obj_t *scroller(lv_obj_t *parent, const Rect &at = {});
// What fills the glass: a page's ground, or a dim over what lies under it (`strength`). It takes every press, so
// nothing leaks through to the tiles and the keys behind it.
lv_obj_t *page(lv_obj_t *parent, Colour ground, lv_opa_t strength = LV_OPA_COVER);
// A card's paper with its hairline.
inline lv_obj_t *card(lv_obj_t *parent, const Rect &at, int radius) {
  return box(parent, {at, theme::CARD, radius, theme::LINE});
}

// ---- Words, and an icon (a glyph of an icon font) ----
struct Words {
  int x = 0, y = 0;
  int w = CONTENT;  // words longer than this end in dots
  int lines = 1;    // the lines its room is high; 0: as many as the words take at that width, none of them cut
  const lv_font_t *font = nullptr;
  Colour ink = theme::INK;
  lv_text_align_t align = LV_TEXT_ALIGN_LEFT;
};

lv_obj_t *words(lv_obj_t *parent, const std::string &text, const Words &props);
// As large as its glyph, where `x` and `y` say.
struct Icon {
  int x = 0, y = 0;
  const lv_font_t *font = nullptr;
  Colour ink = theme::INK;
};

lv_obj_t *icon(lv_obj_t *parent, const std::string &glyph, const Icon &props);

// A round ground with an icon on its middle, that no finger taps.
struct Disc {
  Rect at;
  const char *icon = nullptr;
  const lv_font_t *font = nullptr;
  Colour ground = theme::KEY;
  Colour ink = theme::INK;
  bool stands = false;               // as a box's
  lv_opa_t strength = LV_OPA_COVER;  // of its ground
};

lv_obj_t *disc(lv_obj_t *parent, const Disc &props);
// The glyph of an icon by its number where `font` carries it, else `otherwise`: a board's icon font holds a fixed set.
std::string glyph_in(const lv_font_t *font, uint32_t icon, const char *otherwise);

// ---- A key: what a finger taps ----
// How a key is coloured: its ground, its ground under a finger, and what stands on it.
struct Tone {
  Colour ground, pressed, ink;
  // On a glass of ink a ground of paper needs a rim to be a shape at all: the theme knows which roles do.
  enum Rim : uint8_t { BY_ROLE, NEVER, ALWAYS } rim = BY_ROLE;
  lv_opa_t strength = LV_OPA_COVER;  // of the ground while no finger is on it
  Colour line = NONE;                // a card's hairline around it, on either kind of glass
};

inline constexpr Tone GREY{theme::KEY, theme::KEY_PRESSED, theme::INK};  // a page's own keys
inline constexpr Tone RIMLESS{theme::KEY, theme::KEY_PRESSED, theme::INK,
                              Tone::NEVER};  // the same where a glass of ink needs no rim to show it
inline constexpr Tone ACCENT{theme::ACCENT, theme::ACCENT_PRESSED, theme::ON_ACCENT};  // the one that matters most
inline constexpr Tone LINED{theme::CARD, theme::KEY,   theme::INK,
                            Tone::NEVER, LV_OPA_COVER, theme::LINE};                      // beside an ACCENT one
inline constexpr Tone PAPER{theme::CARD, theme::CARD_PRESSED, theme::INK, Tone::ALWAYS};  // on the page, beside cards
// The - and + inside a stepper's pill: the pill has the rim, its keys are its parts.
inline constexpr Tone STEPPER{theme::STEPPER_KEY, theme::STEPPER_KEY_PRESSED, theme::INK, Tone::NEVER};
inline constexpr Tone CAMERA{theme::CAMERA_TRACK, theme::KEY_PRESSED, theme::CAMERA_INK,
                             Tone::NEVER};  // on the dark page
struct Key {
  Rect at;
  // What stands on it: an icon; or words, in dots where they do not fit; or an icon with the words beside it, and the
  // icon alone where they do not fit whole. With neither, whoever makes the key puts its own parts on it.
  const char *icon = nullptr;
  const char *words = nullptr;
  const lv_font_t *font = nullptr;       // of either; without one an icon is in the top bar's (detail_bar::icon_font)
  const lv_font_t *icon_font = nullptr;  // of an icon with words beside it
  Colour icon_ink = NONE;                // of that icon; NONE: as the words
  Tone tone = GREY;
  int radius = ROUND;
  int margin = 6;                 // what its words keep free at either side
  bool row = false;               // a row of a list: it answers as a key and keeps its size under a finger
  int reach = 0;                  // how far past its edge it takes a finger
  lv_opa_t faded = LV_OPA_COVER;  // its strength while it is not enabled
  bool enabled = true;
  lv_event_cb_t on_tap = nullptr;
  void *user = nullptr;
  bool repeats = false;  // held, it goes on
};

lv_obj_t *key(lv_obj_t *parent, const Key &props);
// What a finger does on a part, said here so that every part means the same by it. A tap is a finger that came down on
// the part and let go on it, however long it stayed (screen_input::SlowPress).
void taps(lv_obj_t *part, lv_event_cb_t on_tap, void *user = nullptr);
// A key that goes on while it is held, as - and + do: a tap, the start of a hold and every repeat (LVGL's
// LONG_PRESSED_REPEAT) all call `on_tap`, or the repeats `on_repeat`.
void repeats(lv_obj_t *key, lv_event_cb_t on_tap, void *user = nullptr, lv_event_cb_t on_repeat = nullptr);
// A part with something of its own for a finger that rests on it: `on_press` hears LV_EVENT_SHORT_CLICKED for a tap and
// LV_EVENT_LONG_PRESSED for a hold. Where a hold means nothing it says so (screen_input::slow_press.nothing_held()),
// and the lift is a tap.
void taps_and_holds(lv_obj_t *part, lv_event_cb_t on_press, void *user = nullptr);
// A tap from code: the part hears what it hears after a quick finger.
void tap(lv_obj_t *part);
// How every key answers a finger besides its colour: it is 2 px smaller while it is held, on a glass where things move.
// kit::key does this itself; whoever makes a key of other parts calls it once.
void gives(lv_obj_t *key);
// A key that is there already, as `props` say now: its place, its tone, what stands on it and whether it is enabled.
// Only what differs is set. What its tap does stays.
void again(lv_obj_t *key, const Key &props);
// Other words on a key that has an icon beside them: the two are centred again.
void say(lv_obj_t *key, const std::string &words);
// What stands on a key or a disc: its icon, or its words.
inline lv_obj_t *face(const lv_obj_t *key) { return lv_obj_get_child(key, 0); }
// The key's colours, again: another tone, or the same after the look changed. Only what differs is set (theme::put).
void wear(lv_obj_t *key, const Tone &tone);

// ---- A row of choices, one of them chosen ----
// The chosen one does nothing under a finger, and shows nothing.
inline constexpr Tone CHOSEN{theme::ACCENT, theme::ACCENT, theme::ON_ACCENT, Tone::NEVER};
inline constexpr Tone UNCHOSEN{theme::ACCENT, theme::ACCENT_TINT, theme::INK, Tone::NEVER, LV_OPA_TRANSP};
struct Segments {
  Rect at;
  std::vector<std::string> labels;  // six at most
  int chosen = -1;
  const lv_font_t *font = nullptr;
  const lv_font_t *smaller = nullptr;  // where the words do not fit in `font`: they shrink before they are cut
  Colour track = theme::TRACK;
  Colour line = NONE;
  bool even = false;  // all as wide, instead of each by its words with an equal share of the rest
};

// The keys on the row's track, from left to right, for whoever makes them answer. However thin the row is drawn, each
// takes a finger's worth of touch.
std::vector<lv_obj_t *> segments(lv_obj_t *parent, const Segments &props);
// Whether every word stands whole on the track, with air on both sides, in its font or the smaller one. Where it does
// not, a row with somewhere to go shows its choices as a list instead (climate_card_lvgl.h).
bool segments_fit(const Segments &props);
inline void choose(lv_obj_t *segment, bool chosen) { wear(segment, chosen ? CHOSEN : UNCHOSEN); }

// ---- A slider: a value a finger drags ----
// What a finger holds of it.
enum class Grip : uint8_t {
  BAR,    // a short bar inside the end of the fill, as on Home Assistant's own sliders
  ROUND,  // a round knob, thicker than the track: a player's volume
  RING,   // a ring on a track that shows its colours, without a fill: a hue, a white shade
  LEVER,  // a wide handle inside a slider as wide as a hand is: the brightness on a light's card
  MARK,   // a handle on its place, without a fill, that never leaves the track: the tilt of a blind
};

struct Slider {
  Rect at;
  Grip grip = Grip::BAR;
  bool standing = false;  // its fill rises from the foot
  bool reversed = false;  // its lowest value is at the far end: the right, or the top a blind hangs from
  Colour track = NONE;    // under a MARK a box of its own, so what the slider draws first lies on it; NONE: whoever
                          // paints it sets both, as a tile does in its own colour
  Colour fill = NONE;
  Colour knob = theme::KNOB;
  const uint32_t *colours = nullptr;  // of a RING's track, from its start to its end
  int colour_count = 0;
  int low = 0, high = 1000, value = 0;
  bool stub = true;  // of a BAR: at its lowest a little fill stays, so that its handle has something to stand in
  int handle = 0;    // how thick a BAR's is, or how far a ROUND or a RING stands out; 0: as the slider asks
  int corner = -1;   // of a BAR's track and fill; -1: as the slider asks
  int reach = 0;     // how far past its edge it takes a finger
  lv_opa_t faded = LV_OPA_COVER;
  bool enabled = true;
  lv_event_cb_t on_move = nullptr;  // every event of it
  void *user = nullptr;
};

lv_obj_t *slider(lv_obj_t *parent, const Slider &props);
// The place, the grip and the range of a slider that is there already: a tile's, whose card became another size.
void shape(lv_obj_t *slider, const Slider &props);

}  // namespace kit
