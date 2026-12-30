#pragma once
// How a cover closes and how it is drawn: its kind, the side it closes from and its style (docs/COVERS.md).
//
// What it knows: the words the app sends for a tile's choices (`kind`, `closes`, `look`), Home Assistant's device
// classes, and what a glass can show. What it does not know: LVGL, a tile or a board's name; the caller hands it facts.
// What proves it: tests/test_cover_look.cpp.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace cover_look {

// What hangs there. Home Assistant's frontend draws seven device classes with a shape of their own and the rest (a
// door, a window, a damper) as a plain panel (src/state-control/cover/shapes); these are the same, but for a window
// (CASEMENT, its word is "window"): before a view of its own a plain panel reads as a shade, so its sash swings there.
enum Kind : uint8_t { PANEL = 0, CURTAIN, SHADE, BLIND, SHUTTER, AWNING, GARAGE, GATE, CASEMENT };
// The edges that stand still while it closes: a curtain of two halves comes from both sides.
enum Way : uint8_t { DOWN = 0, UP, SIDES, LEFT, RIGHT };
// LEVEL: the steps of a glass of ink (still_glass_lvgl.h), which shows no movement and takes no shades.
enum Style : uint8_t { LEVEL = 0, FLAT, WINDOW, REAL };

inline Kind kind_of(const std::string &word) {
  if (word == "curtain") return CURTAIN;
  if (word == "shade") return SHADE;
  if (word == "blind") return BLIND;
  if (word == "shutter") return SHUTTER;
  if (word == "awning") return AWNING;
  if (word == "garage") return GARAGE;
  if (word == "gate") return GATE;
  if (word == "window") return CASEMENT;
  return PANEL;
}

// The side a kind closes from where the tile says nothing: a curtain from both sides (Home Assistant's icon and its
// arrows for one show two halves, its drawing one), a gate from the left as Home Assistant slides it, the rest falls.
inline Way usual_way(Kind kind) { return kind == CURTAIN ? SIDES : kind == GATE ? LEFT : DOWN; }
// The sides a kind can close from. A curtain and a gate stand, a garage door and an awning come from above; a shade, a
// blind and a shutter also exist from below (a top-down shade). A plain panel may be any of them, and so may a window:
// the side it closes from is the side its hinges are on, and from both sides it has two sashes.
inline bool takes(Kind kind, Way way) {
  if (kind == CURTAIN || kind == GATE) return way >= SIDES;
  if (kind == PANEL || kind == CASEMENT) return true;
  return way == DOWN || (way == UP && (kind == SHADE || kind == BLIND || kind == SHUTTER));
}

inline bool way_word(const std::string &word, Way &way) {
  if (word == "top") way = DOWN;
  else if (word == "bottom") way = UP;
  else if (word == "sides") way = SIDES;
  else if (word == "left") way = LEFT;
  else if (word == "right") way = RIGHT;
  else return false;
  return true;
}

// A tile's choices as it keeps them: 0 is "by itself" for each.
struct Choice {
  uint8_t kind = 0, way = 0, style = 0;  // each the word's value plus one
  uint32_t fabric = 0;                   // the colour of its cloth with the top byte set, 0 for the style's own
  bool operator==(const Choice &o) const {
    return kind == o.kind && way == o.way && style == o.style && fabric == o.fabric;
  }
};

inline Choice choice_of(const std::string &kind, const std::string &closes, const std::string &look) {
  Choice c;
  const Kind k = kind_of(kind);
  if (k != PANEL || kind == "panel") c.kind = static_cast<uint8_t>(k + 1);
  Way w;
  if (way_word(closes, w)) c.way = static_cast<uint8_t>(w + 1);
  if (look == "flat") c.style = FLAT + 1;
  else if (look == "window") c.style = WINDOW + 1;
  else if (look == "real") c.style = REAL + 1;
  return c;
}

inline Kind kind(const Choice &c, const std::string &device_class) {
  return c.kind ? static_cast<Kind>(c.kind - 1) : kind_of(device_class);
}

inline Way way(const Choice &c, const std::string &device_class) {
  const Kind k = kind(c, device_class);
  if (c.way && takes(k, static_cast<Way>(c.way - 1))) return static_cast<Way>(c.way - 1);
  return usual_way(k);
}

// What a glass can show.
struct Glass {
  bool shades = true;     // it has shades to mix (theme::shades): a glass of ink has none
  bool pictures = false;  // the firmware has the drawn styles (module cover_window) and the board memory for a picture
};

inline Style usual_style(const Glass &g) {
  if (!g.shades) return LEVEL;
  if (!g.pictures) return FLAT;
  return WINDOW;  // the almost real one is only ever somebody's choice
}

inline Style style(const Choice &c, const Glass &g) {
  if (!g.shades) return LEVEL;
  if (!g.pictures) return FLAT;
  return c.style ? static_cast<Style>(c.style - 1) : usual_style(g);
}

inline bool across(Way w) { return w >= SIDES; }  // it moves from side to side
// How much of the opening is covered (0 to 1) at a position of 0 to 100. Home Assistant counts how far a cover is
// open; an awning that is open is out, so it covers the more the further it is open.
inline float covered(Kind k, float position) {
  const float open = std::clamp(position, 0.0f, 100.0f) / 100.0f;
  return k == AWNING ? open : 1.0f - open;
}

// The other way round, past 0 and 100 too.
inline float position_of(Kind k, float covered) { return 100.0f * (k == AWNING ? covered : 1.0f - covered); }
// Where the moving edge runs along the opening, in pixels from its left or its top: its place when nothing is covered
// and when all is. Of two halves it is the left one; the right one is its mirror in `length`.
struct Track {
  float open = 0, shut = 0, length = 0;
  float edge(float covered) const { return open + (shut - open) * covered; }
  // The covered share with the edge at `at`, past 0 and 1 too, so a finger that started beside the handle keeps its
  // distance to it. `mirror`: the finger holds the right half.
  float covered(float at, bool mirror) const {
    if (mirror) at = length - at;
    return shut == open ? 0 : (at - open) / (shut - open);
  }
};

// The half a finger holds of two: the one it landed on; where they meet, the one it pulls open.
inline bool right_half(const Track &t, float landed, float now, float covered) {
  const float middle = t.length / 2, near = t.length * 0.14f;
  if (covered > 0.85f && std::fabs(landed - middle) < near && now != landed) return now > landed;
  return landed > middle;
}

// The arrows of open and close: which way the edge goes.
enum class Arrow : uint8_t { UP, DOWN, LEFT, RIGHT, APART, TOGETHER };
inline Arrow arrow(Kind k, Way w, bool open) {
  if (k == AWNING) open = !open;  // out is open
  switch (w) {
    case SIDES: return open ? Arrow::APART : Arrow::TOGETHER;
    case LEFT: return open ? Arrow::LEFT : Arrow::RIGHT;
    case RIGHT: return open ? Arrow::RIGHT : Arrow::LEFT;
    case UP: return open ? Arrow::DOWN : Arrow::UP;
    default: return open ? Arrow::UP : Arrow::DOWN;
  }
}

// Light outside (the drawn styles): by the sun where the app sent today's times, else by the clock. Minutes of the day.
enum Light : uint8_t { DAY = 0, DUSK, NIGHT };
constexpr int TWILIGHT = 40;
inline Light light(int minute, int rise, int set) {
  if (rise < 0 || set < 0 || rise >= set) {
    rise = 7 * 60;
    set = 20 * 60;
  }
  if (minute < rise - TWILIGHT || minute > set + TWILIGHT) return NIGHT;
  if (minute < rise + TWILIGHT || minute > set - TWILIGHT) return DUSK;
  return DAY;
}

}  // namespace cover_look
