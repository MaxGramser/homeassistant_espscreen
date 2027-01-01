#pragma once
// Who is in a Zoom meeting, beside its picture (module call; docs/ZOOM.md, "The panel"). ESP Screens says who is there
// (the op `room`, zoom_calls.py), this file keeps it and draws it: the view (everyone, or only who speaks), a row a
// person whose tap pins them, and for a host the microphone of each, everyone's at once and who waits outside. It knows
// no call and no stream: module_call.cpp gives it a room on its view and sends what a finger asked (`ask`, "what who").
// zoom_people.h holds what can be proven without a screen (tests/test_zoom_people.cpp).
#include "esphome/core/defines.h"
#ifdef SD_MOD_CALL
#include <functional>
#include <string>
#include <vector>
#include "lvgl.h"
#include "live_view.h"

namespace runtime_tiles {
namespace zoom_room {
// What a finger asked of the meeting, and that something here changed what the call's own keys show.
extern std::function<void(const std::string &what)> ask;
extern std::function<void()> changed;

void begin(const std::string &call, bool zoom);  // a call goes live: whether its other end is a Zoom meeting
void end();
void on_room(const std::string &call, bool host, const std::string &view, int total, const std::string &rows,
             bool append, bool more);

// A Call tile set to the next meeting (`call_to` is "zoom"): what it says, ready from the app, and whether there is
// one.
extern const char *const NEXT;
void on_next(const std::string &line, bool any);
const std::string &next_line();
bool next_any();

bool here();  // the call is a Zoom meeting
bool open();  // the panel is asked for
void toggle();
// On a glass too small for every key of the call: the ones that wait in the panel's submenu instead, with what each is
// now. A finger on one calls `press` and the row is painted anew.
struct Choice {
  uint16_t text;
  std::function<bool()> on;
  std::function<void()> press;
};

extern std::vector<Choice> choices;
int people();   // how many others are in it
int waiting();  // how many wait outside: the key says so

// The panel on `root`, in `at`. It goes with its root; closing() forgets it. With room for it everything is on it at
// once; where `small` or the height says there is none, the people have it, and the views, what mutes everyone and
// `choices` are behind the key in its head.
void build(lv_obj_t *root, const live_view::Rect &at, bool small);
void closing();
}  // namespace zoom_room
}  // namespace runtime_tiles
#endif
