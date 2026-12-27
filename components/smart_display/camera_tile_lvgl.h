// A camera, an image or a map as a card that is its picture.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how the picture reaches the screen (docs/PICTURES.md).
// What proves it: tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline bool render_camera_card(Widgets &w, const Tile &t, int width, int height) {
  tile_picture_place(w, t, 0, 0, 0);
  const bool photo = w.picture && !lv_obj_has_flag(w.picture, LV_OBJ_FLAG_HIDDEN),
             waiting = !photo && t.pictured() && tile_picture_waiting(w, t);
  set_loading(w, waiting, width, height);
  if (!photo && !waiting) return false;
  // A tall card to style_tall, which gives the name the picture's ink; it only has no parts of its own.
  hide_panel(w);
  begin_extra(w, Drawn::TALL, width, height);
  for (auto *part : w.parts)
    if (part) lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
  // A map carries its name in the picture (on a pill in the card's own colours), so the label only stands in while the
  // picture is on its way.
  lv_obj_add_flag(w.circle, LV_OBJ_FLAG_HIDDEN);
  set_hidden(w.value, true);
  set_hidden(w.title, !t.overlay || (photo && t.is_map()));
  const auto name = camera_view::name_box(width, height, lv_font_get_line_height(w.title_font));
  set_font(w.title, w.title_font);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  kit::place(w.title, {name.x, name.y, name.w, name.h});
  return true;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
