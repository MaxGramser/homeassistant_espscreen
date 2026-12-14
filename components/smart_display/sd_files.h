#pragma once
// The SD card as the screen's code sees it (docs/SD_CARD.md): whether a card is in, what a folder holds, a file's bytes,
// and a photo made for a place. The plugin API's tessera::sd and the addresses `sd:/...` of ui::set_picture stand on it.
//
// What it knows: the questions (Job), who answers them (Slot, which the component sd_card binds on a board whose files
// name its slot), and the rules for a path and a file's name. What it does not: pins, FAT, JPEG, tasks, LVGL. A build
// without a slot has no Slot, and every question is refused at once, so a plugin asks the same way on every board.
//
// A plugin only reads, on purpose: the card is the person's, with photos that may be the only copy. Writing is for the link
// to the app alone (Slot::with, storage_volume.h, docs/STORAGE.md), and nothing ever formats.
//
// Everything here runs on the screen's main loop. A Folder or a File that goes (its tile left the glass) takes its
// question along: its `done` is never called after that.
//
// Proven by tests/test_sd_files.cpp.
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "roomy.h"
#include "storage_volume.h"

namespace sd_files {

// NO_SLOT: this board has none (or Tessera does not drive it). EMPTY: no card in it. STARTING: a card is being read for
// the first time. READY. UNREADABLE: a card that does not answer, or one that is formatted as neither
// FAT32 nor exFAT (what a camera, a phone or a computer writes is one of the two).
enum class State : uint8_t { NO_SLOT, EMPTY, STARTING, READY, UNREADABLE };

constexpr size_t PATH_MAX_BYTES = 255;
// What a folder's list holds at most, and how deep `deep` looks below it. A list of 2000 photos takes some 100 KB.
constexpr size_t ENTRIES_MAX = 2000;
constexpr int DEPTH_MAX = 4;
// The largest file read() gives whole, and the largest photo that is read to be shown.
constexpr size_t READ_MAX = 1u << 20;
constexpr size_t PHOTO_MAX = 16u << 20;

struct Entry {
  roomy::Text name;   // from the folder that was asked for: "IMG_1.jpg", or "2026/IMG_1.jpg" below it
  uint32_t size = 0;  // in bytes, 0 for a folder, at most 4 GB
  bool folder = false;
};

// A path on the card: absolute ("/photos/a.jpg"), no step up, nothing FAT cannot hold.
inline bool path_ok(const std::string &path) {
  if (path.empty() || path[0] != '/' || path.size() > PATH_MAX_BYTES) return false;
  for (const char c : path)
    if (static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
      return false;
  for (size_t at = 0; at < path.size();) {
    const size_t next = path.find('/', at + 1);
    const std::string part = path.substr(at + 1, (next == std::string::npos ? path.size() : next) - at - 1);
    if (part == "." || part == ".." || (part.empty() && path.size() > 1 && next != std::string::npos)) return false;
    if (next == std::string::npos) break;
    at = next;
  }
  return true;
}
// The picture address of a file, for ui::set_picture, and back: "sd:/photos/a.jpg".
constexpr char SCHEME[] = "sd:";
inline std::string address(const std::string &path) { return SCHEME + path; }
inline bool is_address(const std::string &url) { return url.compare(0, sizeof(SCHEME) - 1, SCHEME) == 0; }
inline std::string path_of(const std::string &url) { return is_address(url) ? url.substr(sizeof(SCHEME) - 1) : std::string(); }
// A file that a computer keeps for itself: hidden, or macOS's "._IMG_1.jpg", which has a photo's name and no photo in it.
inline bool hidden(const std::string &name) { return name.empty() || name[0] == '.'; }
// Whether a file's name has one of the endings ("jpg", "JPEG"); no endings take every file.
inline bool ends_with(const std::string &name, const std::vector<std::string> &endings) {
  if (endings.empty()) return true;
  const size_t dot = name.rfind('.');
  if (dot == std::string::npos) return false;
  for (const auto &e : endings) {
    const size_t from = !e.empty() && e[0] == '.' ? 1 : 0;
    if (name.size() - dot - 1 != e.size() - from) continue;
    bool same = true;
    for (size_t i = 0; same && i < e.size() - from; ++i)
      same = std::tolower(static_cast<unsigned char>(name[dot + 1 + i])) == std::tolower(static_cast<unsigned char>(e[from + i]));
    if (same) return true;
  }
  return false;
}

// What came of a question: DONE, MISSING (no card, no such file or folder), FAILED (the card stopped, a file that is no
// JPEG this reads, or one too large for the memory that is free).
// SHORT: the memory for it was not there now, so the same question may be answered later.
enum class Outcome : uint8_t { DONE, MISSING, FAILED, SHORT };
enum class Kind : uint8_t { LIST, READ, PHOTO };
// A photo's place: its size, whether it fills it or stands whole in it, the corners and the colour behind them.
struct Box {
  int width = 0, height = 0, radius = 0;
  bool contain = false;
  bool by_shape = false;  // whole only when its shape is not about the place's (photo_fit::about)
  uint32_t ground = 0;  // 0xRRGGBB
};
// One question. The slot's task fills in the answer and hands it back on the main loop, unless it was dropped meanwhile.
struct Job {
  Kind kind = Kind::LIST;
  std::string path;
  std::vector<std::string> endings;  // LIST
  bool deep = false;                 // LIST: the folders below it too
  size_t most = 0;                   // LIST entries, READ bytes
  Box box;                           // PHOTO
  std::function<void(Job &)> done;   // on the main loop, never once `dropped`
  std::atomic<bool> dropped{false};
  // The answer.
  Outcome outcome = Outcome::FAILED;
  roomy::List<Entry> entries;
  uint8_t *data = nullptr;           // READ: the bytes (and a 0 after them); PHOTO: RGB565, box.width x box.height
  size_t size = 0;
  Job() = default;
  Job(const Job &) = delete;
  Job &operator=(const Job &) = delete;
  ~Job() { if (this->data) roomy::release(this->data); }
};

// The board's slot (components/sd_card). It touches its pins only once someone asks (state or submit), so a screen
// whose plugins use no card runs as if it had no slot.
class Slot {
 public:
  virtual ~Slot() = default;
  virtual State state() = 0;
  virtual uint32_t mounts() const = 0;  // how often a card came up: what failed before is worth another try after
  virtual void submit(std::shared_ptr<Job> job) = 0;

  // ---- For storage_link (docs/STORAGE.md, "The seam"); a slot that has none of it manages no card ----
  // The state as it was last seen. Unlike state() it asks for nothing, so the slot may go on sleeping.
  virtual State seen() const { return State::NO_SLOT; }
  // Look once whether a card is in, soon, and bring up one that is. From any task.
  virtual void look() {}
  // The room on the card that is up, as it was after the last change. From any task; nothing is read for it.
  virtual storage::Space space() const { return {}; }
  // Up by one with every card that comes up and with every Volume::changed.
  virtual uint32_t changes() const { return this->mounts(); }
  // Runs `work` on the slot's task and returns when it is done; false when there is no card, and `work` did not run. It
  // blocks the task that calls it, so never the main loop. A photo that waits for the glass goes before it.
  virtual bool with(const std::function<void(storage::Volume &)> &) { return false; }
};
inline Slot *slot = nullptr;

// The photos that did not come, so that a place does not ask for one again every second: until another card comes up, or,
// when only the memory was short, until a minute later (2026-12-12: three of four photos stayed out of a slideshow for good
// after a moment without memory).
template<typename Word> class Missed {
 public:
  static constexpr size_t MOST = 32;
  static constexpr uint32_t AGAIN_MS = 60000;
  void add(const std::string &key, uint32_t mounts, Word word, bool again, uint32_t now) {
    this->forget(key);
    if (this->all_.size() >= MOST) this->all_.erase(this->all_.begin());
    this->all_.push_back({key, mounts, word, again, now + AGAIN_MS});
  }
  void forget(const std::string &key) {
    for (size_t i = 0; i < this->all_.size(); ++i)
      if (this->all_[i].key == key) { this->all_.erase(this->all_.begin() + static_cast<long>(i)); return; }
  }
  const Word *find(const std::string &key, uint32_t mounts, uint32_t now) const {
    for (const auto &m : this->all_)
      if (m.key == key && m.mounts == mounts && (!m.again || static_cast<int32_t>(m.until - now) > 0)) return &m.word;
    return nullptr;
  }
  size_t size() const { return this->all_.size(); }

 private:
  struct One { std::string key; uint32_t mounts; Word word; bool again; uint32_t until; };
  std::vector<One> all_;
};

inline State state() { return slot ? slot->state() : State::NO_SLOT; }

// A question that goes with its owner: a member of a tile, a card or a saver.
class Asked {
 public:
  Asked() = default;
  Asked(const Asked &) = delete;
  Asked &operator=(const Asked &) = delete;
  ~Asked() { this->drop(); }
  bool busy() const { return this->job_ != nullptr; }

 protected:
  void drop() {
    if (this->job_) this->job_->dropped = true;
    this->job_.reset();
  }
  bool send(std::shared_ptr<Job> job) {
    this->drop();
    if (!slot || !path_ok(job->path)) return false;
    this->job_ = job;
    slot->submit(std::move(job));
    return true;
  }
  std::shared_ptr<Job> job_;
};

// What a folder holds: open() asks, `done` hears on the main loop that entries() has it (true), or that the folder is
// not there or the card stopped (false). Sorted by name. Asking again drops the question before it.
class Folder : public Asked {
 public:
  // `endings`: only files of these kinds ({"jpg", "jpeg"}), and no folders; empty for everything. `deep`: the folders
  // below it too, DEPTH_MAX deep. False at once on a board without a slot, or for a path that is none.
  bool open(const std::string &path, std::vector<std::string> endings, bool deep, std::function<void(bool ok)> done) {
    auto job = std::make_shared<Job>();
    job->kind = Kind::LIST;
    job->path = path;
    job->endings = std::move(endings);
    job->deep = deep;
    job->most = ENTRIES_MAX;
    job->done = [this, done = std::move(done)](Job &j) {
      const bool ok = j.outcome == Outcome::DONE;
      if (ok) this->entries_ = std::move(j.entries);
      else this->entries_.clear();
      this->job_.reset();
      if (done) { const auto call = done; call(ok); }  // a copy: the call may let this Folder go
    };
    return this->send(std::move(job));
  }
  const roomy::List<Entry> &entries() const { return this->entries_; }

 private:
  roomy::List<Entry> entries_;
};

// A small file whole (a list, a setting, a short sound): read() asks, `done` hears that data() and size() have it.
class File : public Asked {
 public:
  ~File() { this->clear(); }
  bool read(const std::string &path, std::function<void(bool ok)> done, size_t most = 64 * 1024) {
    auto job = std::make_shared<Job>();
    job->kind = Kind::READ;
    job->path = path;
    job->most = most < READ_MAX ? most : READ_MAX;
    job->done = [this, done = std::move(done)](Job &j) {
      this->clear();
      const bool ok = j.outcome == Outcome::DONE;
      if (ok) { this->data_ = j.data; this->size_ = j.size; j.data = nullptr; }
      this->job_.reset();
      if (done) { const auto call = done; call(ok); }
    };
    return this->send(std::move(job));
  }
  const uint8_t *data() const { return this->data_; }
  size_t size() const { return this->size_; }
  void clear() {
    if (this->data_) roomy::release(this->data_);
    this->data_ = nullptr;
    this->size_ = 0;
  }

 private:
  uint8_t *data_ = nullptr;
  size_t size_ = 0;
};

}  // namespace sd_files
