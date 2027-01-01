#pragma once
// The people of a Zoom meeting as a screen keeps them: plain data without LVGL (tests/test_zoom_people.cpp). The flags
// are the engine's (bridges/zoom/engine.cpp, `Flag`); tests/test_zoom_calls.py holds the two together.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace zoom_people {
enum Flag : uint8_t { MIC = 1, FILMS = 2, HAND = 4, TALKS = 8, HOST = 16, WAITS = 32, PINNED = 64 };

struct Person {
  uint32_t id = 0;
  uint8_t flags = 0;
  std::string name;
  bool is(Flag f) const { return flags & f; }
};

// What the line under a name says: the one thing that matters most of what is true.
enum class Note : uint8_t { NONE, WAITS, HAND, TALKS, PINNED, ASKED, HOST };
inline Note note_of(const Person &p, bool asked) {
  if (p.is(WAITS)) return Note::WAITS;
  if (p.is(HAND)) return Note::HAND;
  if (asked && !p.is(MIC)) return Note::ASKED;
  if (p.is(TALKS)) return Note::TALKS;
  if (p.is(PINNED)) return Note::PINNED;
  if (p.is(HOST)) return Note::HOST;
  return Note::NONE;
}

// The letter on a person's disc: the first one of the name, a whole character of it.
inline std::string letter(const std::string &name) {
  size_t at = 0;
  while (at < name.size() && (name[at] == ' ' || name[at] == '(' || name[at] == '"' || name[at] == '\'')) ++at;
  if (at >= name.size()) return "?";
  const uint8_t c = name[at];
  if (c < 0x80) return std::string(1, c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : static_cast<char>(c));
  size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
  return name.substr(at, n);
}

struct Meeting {
  std::string call;  // the call these people belong to; a late message of another one is nothing here
  bool zoom = false, host = false, speaker = false, share = false;
  int total = 0;  // people() without the ones the message had no room for
  std::vector<Person> rows, coming;
  std::vector<uint32_t> asked;  // who was asked to turn their microphone on, until it is

  void begin(const std::string &key, bool is_zoom) {
    if (key != call) {
      *this = Meeting{};
      call = key;
    }
    zoom = is_zoom;
  }
  int waiting() const {
    int n = 0;
    for (const auto &p : rows) n += p.is(WAITS);
    return n;
  }
  int people() const {
    const int n = total - waiting();
    return n > 0 ? n : 0;
  }
  bool was_asked(uint32_t id) const {
    for (auto a : asked)
      if (a == id) return true;
    return false;
  }
  Person *find(uint32_t id) {
    for (auto &p : rows)
      if (p.id == id) return &p;
    return nullptr;
  }
  // A part of the list came: true once it is whole.
  bool take(std::vector<Person> part, bool append, bool more) {
    if (!append) coming.clear();
    for (auto &p : part) coming.push_back(std::move(p));
    if (more) return false;
    rows = std::move(coming);
    coming.clear();
    std::vector<uint32_t> still;
    for (auto id : asked) {
      const auto *p = find(id);
      if (p && !p->is(MIC)) still.push_back(id);
    }
    asked = std::move(still);
    return true;
  }
  // The microphone key of a person: a host mutes them, which shows at once, or asks them to speak, which is theirs to
  // do. What to send, empty when there is nothing to do.
  std::string microphone(uint32_t id) {
    auto *p = find(id);
    if (!p || !host || p->is(WAITS)) return "";
    if (p->is(MIC)) {
      p->flags &= ~(MIC | TALKS);
      return "mute " + std::to_string(id);
    }
    if (!was_asked(id)) asked.push_back(id);
    return "unmute " + std::to_string(id);
  }
};
}  // namespace zoom_people
