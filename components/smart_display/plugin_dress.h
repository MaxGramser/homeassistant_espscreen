#pragma once
// What a plugin's words and blocks wear (docs/PLUGINS.md, "Drawing data"): the role, the tone or the hue it gave them,
// kept on the object itself, so the core paints them again when the look changes. A plugin's on_theme is for what it
// drew with a colour it worked out itself.
//
// The note is a number in the object's user data, which no plugin part of the core uses for a label or a block: a
// plugin that keeps a pointer of its own there keeps it, and paints its colours itself. It costs no memory.
#include <cstdint>
#include "lvgl.h"
#include "theme.h"

namespace plugin_dress {
enum Kind : uint8_t { ROLE = 1, TONE = 2, HUE = 3 };
// `value` is the role or the hue, `tone` the tone over that role.
void note(lv_obj_t *obj, Kind kind, uint8_t value, uint8_t tone = 0);
// Every noted part under `room`, in the look it stands in now.
void paint(lv_obj_t *room);
// The label a colour goes to: the number of a ui::value, any other object itself.
lv_obj_t *words(lv_obj_t *obj);
// The colour an object of a plugin stands on. Inside a call of a tile that is the colour its card is about to have: the
// card is painted after the plugin's call, so what lies on the glass may still be the last look's.
lv_color_t ground(lv_obj_t *obj);
// The colour of a role on what `obj` stands on: on an instrument's face, dark in both looks, the words and lines of a
// card are the instrument's own. So a plugin gives a label theme::INK wherever it stands; a light panel on that face
// keeps the card's. `obj` is a label or a drawn part; for a block, what it lies on: its parent.
lv_color_t worn(lv_obj_t *obj, theme::Role role);
// Whether that is an instrument's face.
bool on_instrument(lv_obj_t *obj);
}  // namespace plugin_dress
