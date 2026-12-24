// A name as a mask for mosaic.h, drawn with Cairo and cut with three dots where it does not fit.
#pragma once
#include <cairo/cairo.h>
#include <cmath>
#include <string>
#include "mosaic.h"

inline mosaic::Mask lettering(std::string text, double size, int room) {
  auto prepare = [&](cairo_t *c) { cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size(c, size); };
  auto *probe = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
  auto *c = cairo_create(probe);
  prepare(c);
  cairo_text_extents_t e;
  cairo_font_extents_t f;
  cairo_font_extents(c, &f);
  cairo_text_extents(c, text.c_str(), &e);
  std::string whole = text;
  while (e.x_advance > room && !whole.empty()) {
    do whole.pop_back(); while (!whole.empty() && (whole.back() & 0xC0) == 0x80);  // a whole letter of UTF-8
    if (!whole.empty() && (whole.back() & 0xC0) == 0xC0) whole.pop_back();
    text = whole + "\xE2\x80\xA6";
    cairo_text_extents(c, text.c_str(), &e);
  }
  mosaic::Mask m{std::max(1, (int) std::ceil(e.x_advance)), std::max(1, (int) std::ceil(f.ascent + f.descent)), {}};
  cairo_destroy(c);
  cairo_surface_destroy(probe);
  auto *s = cairo_image_surface_create(CAIRO_FORMAT_A8, m.w, m.h);
  c = cairo_create(s);
  prepare(c);
  cairo_move_to(c, 0, f.ascent);
  cairo_show_text(c, text.c_str());
  cairo_surface_flush(s);
  const auto *d = cairo_image_surface_get_data(s);
  for (int y = 0; y < m.h; y++) m.a.insert(m.a.end(), d + y * cairo_image_surface_get_stride(s), d + y * cairo_image_surface_get_stride(s) + m.w);
  cairo_destroy(c);
  cairo_surface_destroy(s);
  return m;
}
