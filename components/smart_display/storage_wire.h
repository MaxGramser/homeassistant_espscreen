#pragma once
// What storage_link and the app say to each other (docs/STORAGE.md, "The wire"), free of sockets, cards and ESPHome: a
// job as the app asks it, an answer as the screen writes it, the checksum, and how often the screen looks at its slot.
//
// Pure: tests/test_storage_wire.cpp. The whole of it against the app's own service: tests/test_storage_link.py.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "sd_files.h"
#include "storage_volume.h"

namespace storage_wire {

// ---- a job ----
struct Ask {
  std::string id, what, path, crc;
  uint64_t size = 0, most = 0;
  uint32_t time = 0;
  bool deep = false, folder = false;
  std::string card;  // which card it is meant for (the wire's `c`); empty for whichever is in
};

// One flat JSON object, which is all the app ever sends here: texts, whole numbers, true and false. Not ArduinoJson, so
// that this whole conversation runs on a PC against the app itself. False for anything else.
class Flat {
 public:
  explicit Flat(const std::string &text) : at_(text.c_str()), end_(text.c_str() + text.size()) {}
  template <typename Take>
  bool each(Take &&take) {
    if (!this->sign_('{')) return false;
    if (this->sign_('}')) return true;
    do {
      std::string key, value;
      if (!this->text_(key) || !this->sign_(':')) return false;
      this->space_();
      if (this->at_ < this->end_ && *this->at_ == '"') {
        if (!this->text_(value)) return false;
      } else {
        while (this->at_ < this->end_ && *this->at_ != ',' && *this->at_ != '}' &&
               static_cast<unsigned char>(*this->at_) > ' ')
          value += *this->at_++;
        if (value.empty() || value[0] == '{' || value[0] == '[') return false;
      }
      take(key, value);
    } while (this->sign_(','));
    return this->sign_('}');
  }

 private:
  void space_() {
    while (this->at_ < this->end_ && static_cast<unsigned char>(*this->at_) <= ' ') ++this->at_;
  }
  bool sign_(char c) {
    this->space_();
    if (this->at_ >= this->end_ || *this->at_ != c) return false;
    ++this->at_;
    return true;
  }
  bool hex_(uint32_t &code) {
    code = 0;
    for (int i = 0; i < 4; ++i, ++this->at_) {
      if (this->at_ >= this->end_) return false;
      const char c = *this->at_;
      if (c >= '0' && c <= '9') code = code * 16 + (c - '0');
      else if (c >= 'a' && c <= 'f') code = code * 16 + (c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') code = code * 16 + (c - 'A' + 10);
      else return false;
    }
    return true;
  }
  static void utf8_(std::string &out, uint32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) {
      out += static_cast<char>(0xC0 | c >> 6);
      out += static_cast<char>(0x80 | (c & 63));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | c >> 12);
      out += static_cast<char>(0x80 | (c >> 6 & 63));
      out += static_cast<char>(0x80 | (c & 63));
    } else {
      out += static_cast<char>(0xF0 | c >> 18);
      out += static_cast<char>(0x80 | (c >> 12 & 63));
      out += static_cast<char>(0x80 | (c >> 6 & 63));
      out += static_cast<char>(0x80 | (c & 63));
    }
  }
  bool text_(std::string &out) {
    if (!this->sign_('"')) return false;
    while (this->at_ < this->end_) {
      const char c = *this->at_++;
      if (c == '"') return true;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (this->at_ >= this->end_) return false;
      const char e = *this->at_++;
      switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          uint32_t code, low;
          if (!this->hex_(code)) return false;
          if (code >= 0xD800 && code < 0xDC00) {
            if (this->end_ - this->at_ < 6 || this->at_[0] != '\\' || this->at_[1] != 'u') return false;
            this->at_ += 2;
            if (!this->hex_(low) || low < 0xDC00 || low > 0xDFFF) return false;
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
          } else if (code >= 0xDC00 && code < 0xE000) {
            return false;
          }
          utf8_(out, code);
          break;
        }
        case '"':
        case '\\':
        case '/': out += e; break;
        default: return false;
      }
    }
    return false;
  }
  const char *at_, *end_;
};

inline bool number(const std::string &text, uint64_t most, uint64_t &out) {
  if (text.empty() || text.size() > 19) return false;
  uint64_t value = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + static_cast<uint64_t>(c - '0');
  }
  if (value > most) return false;
  out = value;
  return true;
}

// A job, or false for text that is none. A path the card cannot hold is left for the job to refuse.
inline bool parse(const std::string &text, Ask &ask) {
  bool good = true;
  const bool whole = Flat(text).each([&](const std::string &key, const std::string &value) {
    uint64_t n = 0;
    if (key == "id") ask.id = value;
    else if (key == "do") ask.what = value;
    else if (key == "path") ask.path = value;
    else if (key == "crc") ask.crc = value;
    else if (key == "c") ask.card = value;
    else if (key == "deep") ask.deep = value == "true";
    else if (key == "folder") ask.folder = value == "true";
    else if (key == "size") good = number(value, UINT64_MAX, ask.size) && good;
    else if (key == "most") good = number(value, UINT64_MAX, ask.most) && good;
    else if (key == "time") {
      good = number(value, UINT32_MAX, n) && good;
      ask.time = static_cast<uint32_t>(n);
    }
  });
  if (!whole || !good || ask.id.empty() || ask.id.size() > 32 || ask.what.empty()) return false;
  for (const char c : ask.id)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return false;
  return true;
}

// ---- an answer ----
// A text as JSON holds it. A name of a card that is no UTF-8 (a card some old machine wrote) gets a mark for each stray
// byte: JSON with such a byte in it would be no JSON, and the whole list with it.
inline std::string quoted(const std::string &text) {
  std::string out = "\"";
  for (size_t i = 0; i < text.size();) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += static_cast<char>(c);
      ++i;
      continue;
    }
    if (c < 0x20) {
      char code[8];
      std::snprintf(code, sizeof code, "\\u%04x", c);
      out += code;
      ++i;
      continue;
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
      ++i;
      continue;
    }
    const size_t n = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    bool good = n && i + n <= text.size();
    for (size_t k = 1; good && k < n; ++k) good = (static_cast<unsigned char>(text[i + k]) & 0xC0) == 0x80;
    if (good) {
      out.append(text, i, n);
      i += n;
    } else {
      out += "\\ufffd";
      ++i;
    }
  }
  return out + "\"";
}

inline std::string entry(const std::string &name, const storage::Info &info) {
  std::string line = "{\"n\":" + quoted(name);
  if (info.folder) line += ",\"d\":1";
  else line += ",\"s\":" + std::to_string(info.size);
  return line + ",\"t\":" + std::to_string(info.time) + "}\n";
}

// The JSON answer, also the last line of a list: `more` is what the job adds (",\"time\":5"), `why` empty for a good
// one. The room and the count are the card's as they are after the job; without a card there are none. `word`: which
// card it is (storage_link.cpp, card_word).
inline std::string answer(const std::string &why, const std::string &more, bool card, uint32_t free_mb, uint32_t n,
                          const std::string &word) {
  std::string out = why.empty() ? "{\"ok\":true" : "{\"ok\":false,\"why\":" + quoted(why);
  out += more;
  if (card)
    out += ",\"free_mb\":" + std::to_string(free_mb) + ",\"n\":" + std::to_string(n) +
           (word.empty() ? "" : ",\"c\":" + quoted(word));
  return out + "}";
}

inline const char *why(storage::Did did) {
  switch (did) {
    case storage::Did::OK: return "";
    case storage::Did::GONE: return "gone";
    case storage::Did::MISSING: return "missing";
    case storage::Did::EXISTS: return "exists";
    case storage::Did::FULL: return "full";
    case storage::Did::FAILED: break;
  }
  return "card";
}

// ---- CRC-32 as zlib counts it, sixteen words of table ----
class Crc {
 public:
  void add(const uint8_t *data, size_t size) {
    static constexpr uint32_t TABLE[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                           0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                           0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    for (size_t i = 0; i < size; ++i) {
      this->value_ ^= data[i];
      this->value_ = this->value_ >> 4 ^ TABLE[this->value_ & 15];
      this->value_ = this->value_ >> 4 ^ TABLE[this->value_ & 15];
    }
  }
  std::string text() const {
    char out[9];
    std::snprintf(out, sizeof out, "%08x", static_cast<unsigned>(~this->value_));
    return out;
  }

 private:
  uint32_t value_ = 0xFFFFFFFF;
};

// ---- our own folder ----
constexpr char ROOT[] = "/Tessera";
constexpr char PART[] = "/Tessera/.part";
// A path a job may name: as the card keeps it, so that one folder has one name here. FatFs drops dots and spaces from
// the end of a name and reads past a slash at the end, so "/Tessera." is our own folder to it.
inline bool path_ok(const std::string &path) {
  if (!sd_files::path_ok(path)) return false;
  if (path == "/") return true;
  for (size_t at = 1; at <= path.size(); ++at)
    if ((at == path.size() || path[at] == '/') && (path[at - 1] == '/' || path[at - 1] == '.' || path[at - 1] == ' '))
      return false;
  return true;
}

// What no job may write, replace or delete: the card itself, our folder whole, and what is on its way. A card knows no
// capitals, and FAT32 gives a name with a small letter a short one beside it (TESSER~1).
inline bool kept(const std::string &path) {
  std::string low = path;
  for (char &c : low)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
  const size_t next = low.find('/', 1);
  const std::string first = low.substr(0, next),
                    second = next == std::string::npos ? "" : low.substr(next, low.find('/', next + 1) - next);
  const auto is = [](const std::string &name, const char *whole, const char *cut) {
    return name == whole || name.compare(0, std::strlen(cut), cut) == 0;
  };
  if (low == "/") return true;
  if (first.compare(0, 8, "/tesser~") == 0) return true;
  return first == "/tessera" && (second.empty() || is(second, "/.part", "/part~"));
}

inline std::string join(const std::string &folder, const std::string &name) {
  return (folder == "/" ? "" : folder) + "/" + name;
}

inline std::string parent(const std::string &path) {
  const size_t at = path.rfind('/');
  return at == 0 || at == std::string::npos ? "/" : path.substr(0, at);
}

// ---- how often the slot is looked at (docs/STORAGE.md, "What the screen says") ----
constexpr uint32_t FIRST_MS = 30000, OFTEN_MS = 10000, SELDOM_MS = 300000, KNOCKED_MS = 120000;
class Pace {
 public:
  void knocked(uint32_t now) {
    this->knock_ = now;
    this->heard_ = true;
  }
  // Whether to look now. A card that is in is asked every ten seconds; an empty slot seldom, unless the app knocked.
  bool due(uint32_t now, bool card) {
    if (this->heard_ && now - this->knock_ >= KNOCKED_MS) this->heard_ = false;
    const uint32_t wait = !this->looked_ && !this->heard_ ? FIRST_MS : card || this->heard_ ? OFTEN_MS : SELDOM_MS;
    if (now - this->last_ < wait) return false;
    this->last_ = now;
    this->looked_ = true;
    return true;
  }

 private:
  uint32_t last_ = 0, knock_ = 0;
  bool looked_ = false, heard_ = false;
};

}  // namespace storage_wire
