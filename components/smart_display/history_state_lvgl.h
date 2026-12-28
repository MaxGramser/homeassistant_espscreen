// The history the app sent last, for the card that asked (history_card_lvgl.h draws it).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how it is asked (app_requests_lvgl.h) and drawn.
// What proves it: tests/test_history_view.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// History on a detail card (firmware 0.2.51+): the last history the manager sent (app 0.2.59+ answers
// history_request with op "history"), for the card that asked.
struct HistoryState {
  std::string label;
  uint32_t color = 0;
  uint32_t seconds = 0;
};

struct History {
  std::string entity, unit;
  uint32_t hours = 0, start = 0, end = 0, began = 0;
  int32_t offset = 0;
  bool line = true, has_high = false, has_low = false;
  float values[history_view::PARTS]{};
  bool has[history_view::PARTS]{};
  float bottom = 0, top = 1, high = 0, low = 0;
  uint32_t high_at = 0, low_at = 0;
  int decimals = 1, active = -1;
  std::vector<std::pair<float, std::string>> ticks;
  std::vector<uint32_t> times;
  uint16_t slots = 0;
  std::vector<history_view::Run> runs;
  std::vector<HistoryState> states;
  // Home Assistant's words for the states (raw state, words), so the heading follows a state that changes.
  std::vector<std::pair<std::string, std::string>> words;
};

SD_GLOBAL History history;
// The range the open card shows (1, 24 or 168 hours); what it asked for last and when; whether that answer came.
inline uint32_t history_hours = 24, history_asked_at = 0, history_asked_hours = 0, history_received_at = 0;
SD_GLOBAL std::string history_asked_entity;
inline bool history_answered = false;
// What the history card drew from: the range, when its history came, and whether it still waited (picture_card_shape).
inline uint32_t history_shown() { return history_hours * 31u + history_received_at + (history_answered ? 7u : 0u); }
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
