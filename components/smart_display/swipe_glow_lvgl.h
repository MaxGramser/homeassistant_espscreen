// The light at the edge a swipe came from.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_new_screen_swipe.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- The acknowledgement of a swipe (firmware 0.2.100+) ----
// A white haze at the edge the gesture came from: an oval, half of it off the glass, that lights up the moment the
// swipe is taken and fades out in a quarter of a second. One object with one property animated and nothing else on
// the page moving, so it costs a blend over its own corner and no redraw of the tiles. The colour is the light the
// glass already makes: white on the light look, and on the dark one too, where it reads as a glow instead of a haze.
enum class Edge : uint8_t { left, right, bottom };
inline lv_obj_t *swipe_glow_obj = nullptr;
// The haze at its brightest, before the fade. White on a light page barely lifts its grey, so there it starts at
// full and the gradient does the softening; on the dark look white is loud, so it starts at little over half.
// Measured on the host render: white at 43 % over the light page is invisible.
inline int glow_peak() { return theme::dark ? 150 : 255; }
// It stays at full for a breath and then takes its time: bright enough to notice out of the corner of an eye, and
// slow enough on the way out to read as the page coming in rather than a blink.
constexpr int GLOW_HOLD_MS = 90, GLOW_MS = 420;
inline void swipe_glow(Edge edge) {
  if (!room_label || screen_motion::still()) return;
  auto *page = lv_obj_get_parent(room_label);
  // The page's own glass, the way the top bar measures it, not the display: a screen that was turned, or built
  // standing up, then lights the edge the finger really came from.
  const int width = lv_obj_get_width(page), height = lv_obj_get_height(page);
  if (width <= 0 || height <= 0) return;
  if (!swipe_glow_obj) {
    swipe_glow_obj = lv_obj_create(page);
    lv_obj_remove_style_all(swipe_glow_obj);
    lv_obj_remove_flag(swipe_glow_obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(swipe_glow_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(swipe_glow_obj, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_flag(swipe_glow_obj, LV_OBJ_FLAG_HIDDEN);
    // An oval of white that thins out towards the middle of the glass: the soft edge is the gradient, not a blur,
    // which the software renderer would pay for by the pixel.
    lv_obj_set_style_radius(swipe_glow_obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(swipe_glow_obj, lv_color_white(), 0);
    lv_obj_set_style_bg_grad_color(swipe_glow_obj, lv_color_white(), 0);
  }
  // Half of the oval lies off the glass, so what shows is an arc coming in from that edge: as wide as a third of
  // the glass at a side, and as tall as a third of it along the bottom.
  const int along = edge == Edge::bottom ? width * 7 / 10 : width * 7 / 20;
  const int across = edge == Edge::bottom ? height * 7 / 20 : height * 7 / 10;
  if (edge == Edge::bottom) {
    lv_obj_set_size(swipe_glow_obj, along, across);
    lv_obj_set_pos(swipe_glow_obj, (width - along) / 2, height - across / 2);
    lv_obj_set_style_bg_grad_dir(swipe_glow_obj, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(swipe_glow_obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(swipe_glow_obj, LV_OPA_COVER, 0);
  } else {
    lv_obj_set_size(swipe_glow_obj, along, across);
    lv_obj_set_pos(swipe_glow_obj, edge == Edge::left ? -along / 2 : width - along / 2, (height - across) / 2);
    lv_obj_set_style_bg_grad_dir(swipe_glow_obj, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_main_opa(swipe_glow_obj, edge == Edge::left ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(swipe_glow_obj, edge == Edge::left ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
  }
  const int peak = glow_peak();
  lv_obj_set_style_bg_opa(swipe_glow_obj, static_cast<lv_opa_t>(peak), 0);
  lv_obj_remove_flag(swipe_glow_obj, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(swipe_glow_obj);
  lv_anim_t fade;
  lv_anim_init(&fade);
  lv_anim_set_var(&fade, swipe_glow_obj);
  lv_anim_set_values(&fade, peak, 0);
  lv_anim_set_duration(&fade, GLOW_MS);
  lv_anim_set_delay(&fade, GLOW_HOLD_MS);
  // Slow at the start, quick at the end: the haze holds its light and then goes, instead of dropping away at once.
  lv_anim_set_path_cb(&fade, lv_anim_path_ease_in);
  lv_anim_set_exec_cb(&fade, [](void *object, int32_t value) {
    lv_obj_set_style_bg_opa(static_cast<lv_obj_t *>(object), static_cast<lv_opa_t>(value), 0);
  });
  lv_anim_set_completed_cb(&fade, [](lv_anim_t *) {
    if (swipe_glow_obj) lv_obj_add_flag(swipe_glow_obj, LV_OBJ_FLAG_HIDDEN);
  });
  // Started as this glass starts an animation (a still glass never gets here: it shows no glow).
  screen_motion::start(&fade);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
