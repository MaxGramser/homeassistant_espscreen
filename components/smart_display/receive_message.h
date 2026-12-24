#pragma once
// A message from the app as its reader has it: what it says, its answer, and the ways its fields are read. A field that
// is missing or of another kind is never an error by itself: it reads as nothing (an empty text, NAN, 0, no items), so
// an app and a firmware of different ages understand each other.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tools/compare_glass.py and
// tests/test_layout_audit.py, whose every tile and card arrives through it.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

// Every reader has a stack frame of its own (never inlined into the one that calls it), so a message pays only for what
// it brings, not the sum of all readers. As one function the parser took 9,456 bytes of the loop task's 16 KB for any
// message (a tile's Extra alone is 1,284), and a layout's commit built its page on top of that: 40 bytes were left on a
// Guition 10.1 with a large layout (2026-11-16). docs/ARCHITECTURE.md, "The loop's stack".
#define OWN_STACK static __attribute__((noinline))

// The values of a message, read with their limits.
inline float number(JsonVariant value, float fallback = NAN) {
  if (!value.is<float>() && !value.is<int>()) return fallback;
  float n = value.as<float>();
  return std::isfinite(n) ? n : fallback;
}

// A text of a message, at most `maximum` bytes and never half a character. Made at its own length (firmware 0.34.0+):
// shortening a copy of the whole value kept the whole value's room, so a 300-byte attribute cut to 48 still held 300.
inline std::string string(JsonVariant value, size_t maximum = 160) {
  if (!value.is<const char *>()) return {};
  const char *text = value.as<const char *>();
  size_t size = 0;
  while (size <= maximum && text[size]) ++size;
  if (size > maximum) {
    size = maximum;
    while (size > 0 && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;
  }
  return std::string(text, size);
}

inline std::string list(JsonVariant value) {
  if (!value.is<JsonArray>()) return {};
  std::string out;
  serializeJson(value, out);
  return out.size() <= 512 ? out : "";
}

// An icon as the text its font draws, or none where these fonts lack it (a newer set than this firmware): the tile then
// keeps the icon of its type.
inline std::string icon_text(JsonVariant value) {
  const uint32_t icon = tile_icon::codepoint(string(value, 8));
  return icon && has_icon_glyph(icon) ? tile_icon::utf8(icon) : "";
}

// A list's items; what is no list has none.
inline JsonArray items(JsonVariant value) { return value.as<JsonArray>(); }
// A whole number, 0 where there is none.
inline uint32_t whole(JsonVariant value) { return value.is<unsigned>() ? value.as<uint32_t>() : 0; }
// A switch the app sends as 1, or as true.
inline bool is_one(JsonVariant value) { return value.is<unsigned>() && value.as<unsigned>() == 1; }
inline bool yes(JsonVariant value) { return value.is<bool>() && value.as<bool>(); }

struct Message {
  JsonObject root;
  std::string op;
  uint64_t revision = 0;  // of the layout it speaks of
  std::string result = "Error: invalid message";

  auto operator[](const char *field) const { return root[field]; }

  // The answers of a reader: true took the message, false did not.
  bool answer(std::string text) {
    result = std::move(text);
    return true;
  }
  bool refuse(std::string text) {
    result = std::move(text);
    return false;
  }
  bool taken() { return answer(model.ready() ? "Synced" : "Loading tiles"); }
  // Taken, and the app is known to be there: the layout is as fresh as this moment.
  bool synced() {
    last_received = esphome::millis();
    return answer("Synced");
  }
};

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
