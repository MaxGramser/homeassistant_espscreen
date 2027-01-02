// Separate Xtensa literal pools; host keeps original inline implementation.
#define SD_GLOBALS_ELSEWHERE
#ifdef ESP_PLATFORM
#include "esphome/core/log.h"
#include "runtime_tiles.h"
namespace runtime_tiles {
void event(lv_event_t *event) {
  auto &w = *static_cast<Widgets *>(lv_event_get_user_data(event));
  // Only the card on the glass at this index answers (a kept card never gets a finger; kept_pages.h).
  if (!enabled || w.index >= model.count || w.tile != lv_event_get_current_target(event)) return;
  const auto code = lv_event_get_code(event);
  if (code != LV_EVENT_SHORT_CLICKED && code != LV_EVENT_LONG_PRESSED) return;
  const bool held = code == LV_EVENT_LONG_PRESSED;
  auto &tile = model.tiles[w.index];
  const auto *own = own_press(w, tile, held);
  // A hold set to nothing is no hold: the slow finger taps, as on a tile that has none.
  if (held && (own ? own->local == button_press::NOTHING && !own->event : !holds(tile)))
    return screen_input::slow_press.nothing_held();
  if (slid_off(w, tile, held)) return;
  if (own) button_view::pressed(w.index, held);
  else if (tile.builtin()) tap_builtin(w, tile, held);
  else if (tile.is_plugin()) tap_plugin(w, tile, held);
  else tap_entity(w, tile, held);
}
}
#endif
