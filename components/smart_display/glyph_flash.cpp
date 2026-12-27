// The flash and the fonts of glyph_flash.h: where the running firmware keeps its glyphs, and what LVGL asks for one
// (docs/FONTS_IN_FLASH.md; the rules it follows in tests/test_glyph_flash.cpp).
#include "glyph_flash.h"
#include "esphome/core/defines.h"
#ifdef SCREEN_GLYPHS_IN_FLASH
#include "esphome/components/font/font.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "glyph_flash_font.h"
#include "lvgl_private.h"  // lv_text_encoded_next, which LVGL 9 keeps out of lvgl.h
#include <esp_app_format.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

namespace glyph_flash {
static const char *const TAG = "glyphs";

static const esp_partition_t *partition = nullptr;
static Segments segments;
static Ring ring;
static Counts seen;

// The image this firmware started from: its header, then each part behind a header of its own.
static bool find_image() {
  partition = esp_ota_get_running_partition();
  esp_image_header_t header;
  if (!partition || esp_partition_read(partition, 0, &header, sizeof(header)) != ESP_OK ||
      header.magic != ESP_IMAGE_HEADER_MAGIC)
    return false;
  uint32_t at = sizeof(header);
  for (int i = 0; i < header.segment_count; i++) {
    esp_image_segment_header_t part;
    if (esp_partition_read(partition, at, &part, sizeof(part)) != ESP_OK) return false;
    at += sizeof(part);
    if (!segments.add(part.load_addr, part.data_len, at)) return false;
    at += part.data_len;
  }
  return segments.count > 0;
}

static bool read(uint32_t address, uint8_t *out, uint32_t bytes) {
  while (bytes) {
    uint32_t offset, follow;
    if (!segments.find(address, offset, follow)) return false;
    const uint32_t now = std::min(bytes, follow);
    if (esp_partition_read(partition, offset, out, now) != ESP_OK) return false;
    address += now, out += now, bytes -= now;
  }
  return true;
}

static const uint8_t *glyph(uint32_t address, uint32_t bytes) {
  const Piece piece = piece_of(address, bytes, segments.end());
  if (const uint8_t *kept = ring.find(piece.key)) {
    seen.kept++;
    return kept + piece.skip;
  }
  uint8_t *room = ring.take(piece.key, piece.bytes);
  if (!room) return nullptr;
  const uint32_t start = esphome::micros();
  if (!read(piece.from, room, piece.bytes)) {
    ring.drop_newest();
    if (!seen.failed++) ESP_LOGE(TAG, "A glyph could not be read from the flash");
    return nullptr;
  }
  const uint32_t took = esphome::micros() - start;
  seen.read++, seen.bytes += piece.bytes, seen.micros += took;
  seen.longest = std::max(seen.longest, took);
  return room + piece.skip;
}

static const void *bitmap(lv_font_glyph_dsc_t *dsc, lv_draw_buf_t *draw_buf) {
  auto *font = static_cast<esphome::font::Font *>(const_cast<void *>(dsc->resolved_font->dsc));
  const auto *g = font->find_glyph(dsc->gid.index);
  if (!g || !draw_buf) return nullptr;
  const auto at = reinterpret_cast<uintptr_t>(g->data);
  const uint32_t bytes = packed(g->width, g->height, font->get_bpp());
  if (!bytes) return draw_buf;
  const uint8_t *in = !in_flash(at) ? g->data : ring.ready() ? glyph(at, bytes) : nullptr;
  if (!in) return nullptr;
  unpack(in, g->width, g->height, font->get_bpp(), draw_buf->data,
         lv_draw_buf_width_to_stride(g->width, LV_COLOR_FORMAT_A8));
  return draw_buf;
}

static void bind(std::initializer_list<esphome::font::Font *> fonts) {
  uint32_t largest = 0;
  bool any = false;
  for (auto *font : fonts)
    for (const auto &g : font->get_glyphs())
      if (in_flash(reinterpret_cast<uintptr_t>(g.data))) {
        any = true;
        largest = std::max(largest, packed(g.width, g.height, font->get_bpp()));
      }
  if (!any) return;  // the linker left them where they were: ESPHome's own way draws them
  const bool found = find_image();
  const uint32_t size = keep_bytes(segments.bytes(), largest, heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
  auto *block = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  auto *slots = static_cast<Ring::Slot *>(
      heap_caps_malloc(sizeof(Ring::Slot) * Ring::RECORDS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!found || !block || !slots) {
    ESP_LOGE(TAG, "The fonts are not in this image (%d) or there is no memory for them (%u)", found, (unsigned) size);
    return;  // never ESPHome's way: its pointers lead nowhere here
  }
  ring.start(block, size, slots);
  ESP_LOGI(TAG, "%u KB of glyphs stay in the flash, %u KB of memory for those on the glass",
           (unsigned) (segments.bytes() / 1024), (unsigned) (size / 1024));
}

void hook(std::initializer_list<esphome::font::Font *> fonts) {
  for (auto *font : fonts) const_cast<lv_font_t *>(font->get_lv_font())->get_glyph_bitmap = bitmap;
  bind(fonts);
}

Counts counts() { return seen; }

static uint32_t until = 0;  // ahead() reads while `seen.bytes` is under this
static bool may_read() { return static_cast<int32_t>(until - seen.bytes) > 0; }

void layout() { until = seen.bytes + ring.size() / 4 * 3; }

void ahead(lv_obj_t *part) {
  if (!part || !ring.ready() || !may_read() || lv_obj_has_flag(part, LV_OBJ_FLAG_HIDDEN)) return;
  if (lv_obj_check_type(part, &lv_label_class)) {
    const lv_font_t *font = lv_obj_get_style_text_font(part, LV_PART_MAIN);
    const char *text = lv_label_get_text(part);
    uint32_t at = 0;
    while (font && text && text[at] && may_read()) {
      const uint32_t letter = lv_text_encoded_next(text, &at);
      lv_font_glyph_dsc_t dsc{};
      if (!letter || !lv_font_get_glyph_dsc(font, &dsc, letter, 0) || !dsc.resolved_font ||
          dsc.resolved_font->get_glyph_bitmap != bitmap)
        continue;
      auto *own = static_cast<esphome::font::Font *>(const_cast<void *>(dsc.resolved_font->dsc));
      const auto *g = own->find_glyph(dsc.gid.index);
      const uint32_t bytes = g ? packed(g->width, g->height, own->get_bpp()) : 0;
      if (bytes && in_flash(reinterpret_cast<uintptr_t>(g->data))) glyph(reinterpret_cast<uintptr_t>(g->data), bytes);
    }
  }
  const uint32_t children = lv_obj_get_child_count(part);
  for (uint32_t i = 0; i < children; i++) ahead(lv_obj_get_child(part, i));
}
}  // namespace glyph_flash
#endif
