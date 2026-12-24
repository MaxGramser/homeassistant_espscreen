// Cards that paint themselves: a part of a card binds the function that shows its value (docs/CARD_PARTS.md).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which cards there are.
// What proves it: web/wasm/test_card_parts.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Cards that paint themselves (docs/CARD_PARTS.md) ----
// A card is built once. Every part of it that shows a value (a mode key, the number, the play key, a title) binds a
// paint function while the card is built, and the card names its shape: what decides which parts exist. A change of the
// tile (a wish, a state from Home Assistant) with the same shape runs the paint functions, which touch only what
// changed, so LVGL redraws a few pixels instead of the whole card (LVGL's own advice, and the idea of its observer
// module). Another shape builds the card again. A card that binds nothing is built again on every change, as before.
struct CardPart;
using CardPaint = void (*)(lv_obj_t *, const Tile &, const CardPart &);
struct CardPart {
  lv_obj_t *obj = nullptr;
  CardPaint paint = nullptr;
  std::string value;  // what the part stands for (a mode key's mode), for its paint function
  intptr_t arg = 0;
};

SD_GLOBAL std::vector<CardPart> card_parts;  // cleared whenever a card is built
inline uint32_t card_pass = 0;               // counts the card's paints, for a part that works out once per paint
// The open card's keys wait with a command of the tile, or for Home Assistant (tick() sets it). A part that fades for
// a reason of its own (- at the end of the span) fades for this one too: paint_state(key, DISABLED, card_blocked ||
// own).
inline bool card_blocked = false;
inline uint32_t (*card_shape_of)(const Tile &) = nullptr;  // null: the open card does not paint itself
inline uint32_t card_builds = 0;  // how often a card was built (the preview's test counts them)
inline uint32_t card_shape = 0;
// Binds a part and gives it its first look, so the card's first look and every later one come from one function.
inline lv_obj_t *card_bind(lv_obj_t *obj, const Tile &t, CardPaint paint, const std::string &value = "",
                           intptr_t arg = 0) {
  if (!obj || !paint) return obj;
  card_parts.push_back(CardPart{obj, paint, value, arg});
  ++card_pass;
  paint(obj, t, card_parts.back());
  return obj;
}

// The shape of a card that is a picture of its values (the weather card's days, a sensor's graph): the whole message
// from Home Assistant, the page and range it shows and the history it drew, so only a message that changes nothing
// it draws is skipped (docs/CARD_PARTS.md, "Picture cards").
inline uint32_t weather_page_shown();
inline uint32_t history_shown();
inline uint32_t picture_card_shape(const Tile &t) {
  Fingerprint f;
  f.add(t.entity);
  f.write('|');
  f.add(std::to_string(t.revision));
  f.write('|');
  f.add(std::to_string(weather_page_shown()));
  f.write('|');
  f.add(std::to_string(history_shown()));
  return f.value;
}

// The shape of a card whose parts do not change with any value: only another entity builds it again.
inline uint32_t entity_shape(const Tile &t) {
  Fingerprint f;
  f.add(t.entity);
  return f.value;
}

// The card names its shape once it is built (card_shape_of: the same function on every later change).
inline void card_shaped(const Tile &t, uint32_t (*shape)(const Tile &)) {
  card_shape_of = shape;
  card_shape = shape ? shape(t) : 0;
}

// The open card painted for the tile as it is now; false when it must be built again (defined with the card below).
inline void card_follows(const std::string &entity);  // optimistic_lvgl.h
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
