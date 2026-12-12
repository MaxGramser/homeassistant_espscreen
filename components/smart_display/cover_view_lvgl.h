// A cover on the glass: its position as something to look at and to hold (docs/COVERS.md).
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets). ESPHome also includes every
// header of a component on its own (esphome.h): there this file is empty, which is what RUNTIME_TILES_PARTS is for.
//
// One view stands behind every place that shows a cover's position: a window (an object of its own, on a tile or on the
// cover's card) and a bar (the slider a tile, a panel or a group's card already has, which keeps its own way of taking a
// finger). It holds how the cover moves (cover_motion.h) and draws it flat, or as a picture (module cover_window).
// What it knows nothing of: which entity it shows. The caller says what Home Assistant reports (feed) and hears what a
// finger asked for (View::said).
// On a glass of ink there are no views: a slider there is a level, and nothing moves (docs/PAPER.md).
// What proves it: tests/test_cover_look.cpp, tests/test_cover_motion.cpp, tests/test_cover_scene.cpp and
// web/wasm/test_cover_window.mjs.
#ifdef RUNTIME_TILES_PARTS
#ifdef SD_MOD_COVER_WINDOW
#include "module_cover_window.h"
#endif
#include "cover_motion.h"
namespace runtime_tiles {
inline lv_color_t ground_under(lv_obj_t *o);  // media_card_lvgl.h
// The slider or the window a finger holds: the page keeps its card as it is meanwhile.
inline lv_obj_t *captured_slider=nullptr;
namespace cover_view {
using namespace cover_look;

// Whether this glass shows a cover that moves. A glass of ink keeps its levels.
inline bool able() { return theme::shades() && !screen_motion::still(); }

struct View {
  lv_obj_t *obj = nullptr;
  bool bar = false;               // a slider's drawing; else a window that takes the finger itself
  bool on_card = false;           // it stands on an open card's own box, which is no parent of it
  bool turns = false;             // it shows and turns a blind's slats (their tilt), not the cover's position
  Kind kind = PANEL;
  Way way = DOWN;
  Style style = FLAT;
  uint32_t fabric = 0;
  Light light = DAY;
  cover_motion::Motion motion;
  cover_motion::Finger finger;
  cover_motion::Spring tilt;      // how far the slats stand open
  float tilt_to = 35;
  int8_t moving = 0;              // Home Assistant says it opens (+1) or closes (-1)
  bool ready = false, sets = false, pulls = false;  // answers a finger; takes a position; only opens and closes
  bool fed = false, mirror = false, flat_only = false, at_half = false;
  lv_point_t landed{};
  float covered_landed = 0;
  uint32_t stepped = 0;
#ifdef SD_MOD_COVER_WINDOW
  cover_window::Picture *picture = nullptr;
  // What the glass was last sent, so the next frame sends only what is another picture (redraw).
  cover_window::Shown seen{};
  float seen_handle = 0;
  bool seen_apart = false, seen_once = false;
  bool quick = false;    // a large window that moves: drawn a little coarser
  uint32_t still = 0;    // how long it stood still, in ms
#endif
  int tag = 0;                                                       // the caller's: which tile, or the card
  bool (*said)(View &, cover_motion::Finger::Result) = nullptr;      // a finger asked for this; false when nothing went out
  void (*held)(View &, float position) = nullptr;                    // a finger holds it here; NAN when it let go
  void (*rests)(View &) = nullptr;                                   // a finger lies still on it: the card's own hold
};
// What follows lives in a unit of its own (cover_view.cpp says why); the tile, the card and a group's page call these.
Glass glass();
extern std::vector<View *> views;  // every one there is, and the timer that runs while one of them moves
extern lv_timer_t *clock;
// Where its edge runs on the glass, and the middle of its handle across that way: what a finger of software needs too.
struct Lane { Way way; Track track; float middle; };
Lane lane(const View &v);
// The view drawn on this object, if it is one.
View *of(lv_obj_t *obj);
// A window of w by h, drawn and held by itself; `turns`: a blind's slats.
View *make(lv_obj_t *parent, int x, int y, int w, int h, bool turns = false);
// What Home Assistant says of the cover, each time its tile is painted.
void feed(View &v, const Tile &t);
// A tile's slider as it is painted: a cover's takes the view's drawing, any other's is LVGL's own.
void bar(lv_obj_t *slider, const Tile &t);
// A finger on such a slider. HOLDS: it drags, so the cover follows. DROPS: it let go there, and the handle stays until
// the tile says what came of it. LEAVES: it only landed beside the strip, or something else took it.
enum class Touch : uint8_t { HOLDS, DROPS, LEAVES };
void bar_finger(lv_obj_t *slider, Touch touch);
}  // namespace cover_view
// What a finger asked of a window, on a tile or on the cover's card: a place, or open and close for a cover that takes
// no place. The slats' window asks for a tilt.
inline void cover_said(Tile &t,const cover_view::View &v,const cover_motion::Finger::Result &r){
  using End=cover_motion::Finger::End;
  if(r.end==End::SET)cover_go(t,tile_controls::cover_position_action(t,(v.turns?r.position:100-r.position)*10,v.turns),r.position,0,v.turns);
  else if(r.end!=End::NOTHING)cover_key(t,r.end==End::OPEN?tile_controls::COVER_OPEN:tile_controls::COVER_CLOSE);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
