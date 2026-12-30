// The cover of a player that takes the whole page (media_show_lvgl.h): which picture its tile asks the app for, and
// where that goes once it is there.
//
// It belongs to runtime_tiles.h's translation unit, behind the picture store, whose pictures it shows; ESPHome also
// includes every header of a component on its own (esphome.h): there this file is empty, which is what
// RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how the cover is painted (the app, picture_paint.py) and what stands on it.
// What proves it: web/wasm/test_media_show.mjs.
#ifdef RUNTIME_TILES_PARTS
#ifdef SD_MOD_TAKEOVER
namespace runtime_tiles {
namespace media_show_view {
// The picture this glass asks the app for: the cover's place, going over into its own dark.
inline bool picture_ask(const Widgets &w, const Tile &t, tile_picture::Ask &a) {
  const Show *s = show_of(w);
  if (!s || !t.media_show()) return false;
  const int kind = s->l.shape == Shape::SIDE   ? tile_picture::SHOW_SIDE
                   : s->l.shape == Shape::FOOT ? tile_picture::SHOW_FOOT
                                               : tile_picture::SHOW_GLASS;
  const uint32_t dark = theme::hex(theme::MEDIA_GROUND);
  a.frame = tile_picture::frame(s->l.picture.w, s->l.picture.h, 0, kind, dark, dark, picture_cap());
  a.index = w.index;
  a.entity = t.entity;
  a.mark = t.extra().media_picture;
  a.dark = true;  // a stage in both looks
  return true;
}

// The colour the picture ends in, read off its own last pixels, so the ground beside it is that colour whatever painted
// it: the mean, since a picture of 256 colours mixes its colours from dots.
inline bool read_ground(const lv_image_dsc_t *src, Shape shape, uint32_t &out) {
  const auto format = static_cast<lv_color_format_t>(src->header.cf);
  const int bytes = lv_color_format_get_size(format), w = src->header.w, h = src->header.h;
  if (!src->data || w < 8 || h < 8 || (format != LV_COLOR_FORMAT_RGB565 && bytes < 3)) return false;
  const int stride = src->header.stride ? src->header.stride : w * bytes;
  uint32_t red = 0, green = 0, blue = 0, n = 0;
  const bool side = shape == Shape::SIDE;
  for (int along = 0; along < (side ? h : w); along += 3)
    for (int deep = 1; deep <= 4; ++deep) {
      const uint8_t *p = src->data + (side ? along : h - deep) * stride + (side ? w - deep : along) * bytes;
      if (bytes == 2) {
        const uint16_t c = uint16_t(p[0] | p[1] << 8);
        red += (c >> 11) * 255 / 31, green += (c >> 5 & 63) * 255 / 63, blue += (c & 31) * 255 / 31;
      } else blue += p[0], green += p[1], red += p[2];
      ++n;
    }
  out = (red / n) << 16 | (green / n) << 8 | blue / n;
  return true;
}

// The cover on its place: the one the card's last round asked for, or until that is here the one it shows of the same
// place (the last track's), as every tile's picture does (tile_picture_place).
inline void picture_place(Widgets &w, const Tile &t) {
#if LV_USE_IMAGE
  Show *s = show_of(w);
  if (!s || !s->image) return;
  const bool mine = t.media_show() && tile_picture::belongs(w.art_key, w.index, t.entity);
  lv_image_dsc_t *src = mine ? picture_of(w.art_key) : nullptr;
  if (src) s->waited = 0;
  if (!src && mine && s->waited < media_show::COVER_WAIT_S && pictures_kept()) {
    auto *held = pictures.holder(static_cast<const lv_image_dsc_t *>(lv_image_get_src(s->image)));
    if (held && tile_picture::place_of(held->key) == tile_picture::place_of(w.art_key)) src = &held->image;
  }
  s->pictured = src != nullptr;
  if (!src) {
    lv_image_set_src(s->image, nullptr);
    set_hidden(s->image, true);
    return;
  }
  if (lv_image_get_src(s->image) != src) {
    lv_image_set_src(s->image, src);
    if (!read_ground(src, s->l.shape, s->ground)) s->ground = media_ground(t);
  }
  // One over the board's cap came smaller: drawn to its place.
  const bool whole = src->header.w == s->l.picture.w && src->header.h == s->l.picture.h;
  lv_image_set_inner_align(s->image, whole ? LV_IMAGE_ALIGN_DEFAULT : LV_IMAGE_ALIGN_STRETCH);
  kit::place(s->image, s->l.picture);
  set_hidden(s->image, false);
#else
  (void) w;
  (void) t;
#endif
}
}  // namespace media_show_view
}  // namespace runtime_tiles
#endif  // SD_MOD_TAKEOVER
#endif  // RUNTIME_TILES_PARTS
