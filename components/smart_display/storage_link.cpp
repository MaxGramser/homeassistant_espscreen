// The jobs of the SD card (storage_link.h, docs/STORAGE.md): the task, its one connection, and each job step by step.
//
// Two tasks meet here. The link's own has the network; the slot's has the card, and does a small piece of work at a
// time for this one (sd_files::Slot::with), between the photos of the glass. So neither waits for the other's slow
// side: a stalled connection holds no card, and a busy card holds no socket buffer. The main loop only starts, reaps
// and reports. Its test: tests/test_storage_link.py, this file as a program against the app's own service.
#include "storage_link.h"
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "http_get.h"
#include "roomy.h"
#include "sd_files.h"
#include "storage_wire.h"
#ifdef USE_ESP32
#include "psram_task.h"
#else
#include <chrono>
#include <thread>
#endif

namespace storage_link {

static const char *const TAG = "storage";
// What goes over the network and to the card at once. The slot's own buffer inside the chip is as large (sd_card.cpp,
// STRIDE): more here would only wait there.
constexpr size_t PIECE = 8192;
// How long the app may be silent in the middle of an answer: it makes nothing while it answers, so this is the network.
constexpr uint32_t WAIT_MS = 10000;
constexpr size_t ASK_MAX = 2048, HEAD_MAX = 1024;
constexpr uint64_t RESERVE_MB = 64;
// Names read, or files deleted, before a photo of the glass gets its turn.
constexpr int NAMES_AT_ONCE = 24;
constexpr int COUNT_DEPTH = 10;
#ifdef USE_ESP32
constexpr uint32_t STACK_BYTES = 6144;
#endif

using storage::Did;
using storage::Info;
using storage::Volume;
using storage_wire::Ask;

// ---- the network ----
// One request and its answer: the body is read as it comes, never held whole.
class Reply {
 public:
  ~Reply() {
    if (this->fd_ >= 0) ::close(this->fd_);
  }
  bool get(const http_get::Address &base, const std::string &tail) {
    http_get::Address a = base;
    a.path += tail;
    this->fd_ = http_get::connect_to(a, WAIT_MS);
    return this->fd_ >= 0 &&
           http_get::send_all(this->fd_, "GET " + a.path + " HTTP/1.1\r\nHost: " + a.host + ":" +
                                             std::to_string(a.port) + "\r\nConnection: close\r\n\r\n") &&
           this->head_();
  }
  // The POST: its head, the body in chunks, and the end, after which the app has answered.
  bool post(const http_get::Address &base, const std::string &tail, const char *type) {
    http_get::Address a = base;
    a.path += tail;
    this->fd_ = http_get::connect_to(a, WAIT_MS);
    return this->fd_ >= 0 && http_get::send_all(this->fd_, http_get::post_head(a, type));
  }
  bool send(const uint8_t *data, size_t size) {
    if (!size) return true;  // an empty chunk would be the end
    char head[12];
    http_get::chunk_head(head, sizeof head, size);
    return http_get::send_all(this->fd_, head) && http_get::send_all(this->fd_, data, size) &&
           http_get::send_all(this->fd_, http_get::CHUNK_END);
  }
  bool send(const roomy::Text &text) { return this->send(reinterpret_cast<const uint8_t *>(text.data()), text.size()); }
  bool end() { return http_get::send_all(this->fd_, http_get::LAST_CHUNK) && this->head_(); }

  int status() const { return this->answer_.status; }
  // The next bytes of the body, up to `most`: 0 at its end, -1 when it broke off.
  int read(uint8_t *to, size_t most) {
    const size_t left = this->answer_.content_length - this->taken_;
    if (!left) return 0;
    most = std::min(most, left);
    size_t n = this->spare_.size() - this->spare_at_;
    if (n) {
      n = std::min(n, most);
      std::memcpy(to, this->spare_.data() + this->spare_at_, n);
      this->spare_at_ += n;
    } else {
      for (;;) {
        const auto got = recv(this->fd_, to, most, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return -1;
        n = static_cast<size_t>(got);
        break;
      }
    }
    this->taken_ += n;
    return static_cast<int>(n);
  }
  // As much as there is, up to `most`: less only at the end, or where it broke off (`broke`).
  size_t fill(uint8_t *to, size_t most, bool &broke) {
    size_t have = 0;
    while (have < most) {
      const int n = this->read(to + have, most - have);
      if (n < 0) {
        broke = true;
        break;
      }
      if (n == 0) break;
      have += static_cast<size_t>(n);
    }
    return have;
  }

 private:
  bool head_() {
    uint8_t part[256];
    while (!this->answer_.complete) {
      const auto n = recv(this->fd_, part, sizeof part, 0);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0 || this->spare_.size() > HEAD_MAX) return false;
      this->spare_.append(reinterpret_cast<const char *>(part), static_cast<size_t>(n));
      this->answer_ = http_get::parse_head(this->spare_.data(), this->spare_.size());
    }
    this->spare_at_ = this->answer_.length;
    return true;
  }
  int fd_ = -1;
  http_get::Head answer_;
  roomy::Text spare_;  // the head, and the bytes of the body that came with it
  size_t spare_at_ = 0, taken_ = 0;
};

static void pause(uint32_t ms) {
#ifdef USE_ESP32
  vTaskDelay(pdMS_TO_TICKS(ms));
#else
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
#endif
}

// Every card that comes up gets a word of its own (the wire's `c`), another one each time, also after the screen
// started again: what the app learned from one card is never done to the next (docs/STORAGE.md, "The same card").
static std::string card_word(uint32_t mounts) {
  static const uint32_t seed = esphome::random_uint32();
  char out[9];
  std::snprintf(out, sizeof out, "%08x", static_cast<unsigned>(seed ^ mounts * 2654435761u));
  return out;
}

// ---- a round of jobs ----
class Round {
 public:
  explicit Round(http_get::Address base)
      : base_(std::move(base)), piece_(static_cast<uint8_t *>(roomy::allocate(PIECE))) {
    // A screen that has no room for a piece now can still hear what is asked and say that it is busy.
    if (!this->piece_) this->piece_ = static_cast<uint8_t *>(roomy::allocate(ASK_MAX)), this->busy_ = true;
  }
  ~Round() {
    if (this->piece_) roomy::release(this->piece_);
  }
  Round(const Round &) = delete;
  Round &operator=(const Round &) = delete;

  void run() {
    if (!this->piece_) {
      ESP_LOGW(TAG, "No memory for the card's jobs");
      return;
    }
    for (;;) {
      Ask ask;
      if (!this->next_(ask)) return;
      this->id_ = ask.id;
      this->card_ = ask.card;
      this->met_ = this->other_ = false;
      const bool path = storage_wire::path_ok(ask.path);
      if (this->busy_ || !this->counted_()) this->say_("busy");
      else if (ask.what == "list") path ? this->list_(ask) : this->say_("missing");
      else if (ask.what == "put") path && !storage_wire::kept(ask.path) ? this->put_(ask) : this->say_("missing");
      else if (ask.what == "delete") path && !storage_wire::kept(ask.path) ? this->delete_(ask) : this->say_("missing");
      else if (ask.what == "head") path ? this->send_(ask, false) : this->say_("missing");
      else if (ask.what == "read") path ? this->send_(ask, true) : this->say_("missing");
      else if (ask.what == "count") path ? this->count_(ask) : this->say_("missing");
      else this->say_("unknown");
      if (this->lost_) return;  // the network: the app knocks again, with the same job
    }
  }

 private:
  // ---- the card ----
  // A piece of work on the slot's task. Without a card it is GONE, as it is when the card goes during it, and when
  // another one came in its place: the whole job is done to the card it began with, and to the one the app means if it
  // says which.
  template <typename Work>
  Did on_card_(Work &&work) {
    Did did = Did::GONE;
    const bool ran = sd_files::slot->with([&](Volume &card) {
      const uint32_t mounts = sd_files::slot->mounts();  // it only moves on this task
      if (!this->met_) {
        this->met_ = true;
        this->mounts_ = mounts;
        this->other_ = !this->card_.empty() && this->card_ != card_word(mounts);
      }
      if (!this->other_ && mounts == this->mounts_) did = work(card);
    });
    return ran ? did : Did::GONE;
  }

  // The next job, or false: none, a dead link, or no app.
  bool next_(Ask &ask) {
    Reply reply;
    if (!reply.get(this->base_, "/next")) {
      ESP_LOGW(TAG, "The app does not answer");
      return false;
    }
    if (reply.status() != 200) return false;
    std::string text;
    bool broke = false;
    const size_t n = reply.fill(this->piece_, ASK_MAX, broke);
    text.assign(reinterpret_cast<const char *>(this->piece_), n);
    if (broke || !storage_wire::parse(text, ask)) {
      ESP_LOGW(TAG, "A job that cannot be read");
      return false;
    }
    return true;
  }

  // The room on a card that just came up is counted once the slot has nothing else to do (it may read the whole table
  // of a FAT32 card for it). Until then nobody can say whether a file fits, so a job waits for it a while. Without a
  // card there is nothing to wait for: the job says so itself.
  bool counted_() {
    for (int i = 0; i < 40; ++i) {
      if (sd_files::slot->seen() != sd_files::State::READY || sd_files::slot->space().mb) return true;
      pause(250);
    }
    return false;
  }

  // ---- answers ----
  std::string line_(const std::string &said, const std::string &more) const {
    // Work that did not run while a card is in: the slot found no memory for it.
    const bool ready = sd_files::slot->seen() == sd_files::State::READY;
    const std::string why = said == "gone" && this->other_ ? "changed" : said == "gone" && ready ? "busy" : said;
    const bool card = why != "gone" && ready;
    return storage_wire::answer(
        why, more, card, card ? sd_files::slot->space().free_mb : 0, sd_files::slot->changes(),
        this->met_ ? card_word(this->mounts_) : "");  // the card this answer is about, also when it just went
  }
  void say_(const std::string &why, const std::string &more = "") {
    Reply reply;
    const std::string line = this->line_(why, more);
    this->lost_ = !reply.post(this->base_, "/" + this->id_, "application/json") ||
                  !reply.send(reinterpret_cast<const uint8_t *>(line.data()), line.size()) || !reply.end();
    if (!why.empty()) ESP_LOGI(TAG, "A job of the card: %s", why.c_str());  // never of which file
  }
  void say_(Did did) { this->say_(storage_wire::why(did)); }

  // ---- list ----
  void list_(const Ask &ask) {
    // The folder, and with `deep` the ones below it, one after the other: their names wait here, never a whole list.
    struct Below {
      roomy::Text name;
      int depth;
    };
    roomy::List<Below> folders;
    folders.push_back({roomy::Text(), 0});
    Info info;
    Did did = this->on_card_([&](Volume &card) { return ask.path == "/" ? Did::OK : card.stat(ask.path, info); });
    if (did == Did::OK && ask.path != "/" && !info.folder) did = Did::MISSING;
    if (did != Did::OK) return this->say_(did);
    Reply reply;
    if (!reply.post(this->base_, "/" + this->id_, "application/x-ndjson")) {
      this->lost_ = true;
      return;
    }
    uint64_t given = 0;
    bool more = false;
    roomy::Text lines;
    for (size_t at = 0; at < folders.size() && did == Did::OK && !more; ++at) {
      const std::string below = roomy::plain(folders[at].name);
      const std::string folder = below.empty() ? ask.path : storage_wire::join(ask.path, below);
      const int depth = folders[at].depth;
      bool open = false, end = false;
      while (!end && !more && did == Did::OK) {
        lines.clear();
        did = this->on_card_([&](Volume &card) {
          if (!open) {
            const Did opened = card.open_folder(folder);
            if (opened != Did::OK) return opened;
            open = true;
          }
          std::string name;
          Info one;
          for (int i = 0; i < NAMES_AT_ONCE; ++i) {
            const Did next = card.next(name, one);
            if (next == Did::MISSING) {
              end = true;
              card.close_folder();
              break;
            }
            if (next != Did::OK) {
              card.close_folder();
              return next;
            }
            if (sd_files::hidden(name)) continue;
            const std::string whole = below.empty() ? name : below + "/" + name;
            if (one.folder && ask.deep) {
              if (depth + 1 < sd_files::DEPTH_MAX)
                folders.push_back({roomy::Text(whole.data(), whole.size()), depth + 1});
              continue;  // with `deep` the files alone are the list
            }
            if (given >= ask.most) {
              more = true;
              card.close_folder();
              break;
            }
            ++given;
            const std::string line = storage_wire::entry(whole, one);
            lines.append(line.data(), line.size());
          }
          return Did::OK;
        });
        if (!reply.send(lines)) {
          this->lost_ = true;
          this->close_();
          return;
        }
      }
    }
    // The last line is the answer: without it the app knows that the list broke off.
    const std::string last =
        this->line_(storage_wire::why(did), did == Did::OK ? (more ? ",\"more\":true" : ",\"more\":false") : "") + "\n";
    this->lost_ = !reply.send(reinterpret_cast<const uint8_t *>(last.data()), last.size()) || !reply.end();
  }
  void close_() {
    this->on_card_([](Volume &card) {
      card.close_folder();
      return card.close();
    });
  }

  // ---- head and read ----
  void send_(const Ask &ask, bool whole) {
    Info info;
    Did did = this->on_card_([&](Volume &card) {
      const Did found = card.stat(ask.path, info);
      if (found != Did::OK) return found;
      return info.folder ? Did::MISSING : card.open(ask.path, false);
    });
    if (did != Did::OK) return this->say_(did);
    if (whole && info.size > ask.most) {
      this->close_();
      return this->say_("large");
    }
    uint64_t left = std::min<uint64_t>(info.size, ask.most);
    Reply reply;
    bool posted = false;
    while (left) {
      size_t got = 0;
      const size_t most = static_cast<size_t>(std::min<uint64_t>(left, PIECE));
      did = this->on_card_([&](Volume &card) { return card.read(this->piece_, most, got); });
      if (did != Did::OK || got < most) break;
      if (!posted) {  // only now: a file that cannot be read at all is said so in words
        posted = true;
        if (!reply.post(this->base_, "/" + this->id_, "application/octet-stream")) {
          this->lost_ = true;
          break;
        }
      }
      if (!reply.send(this->piece_, got)) {
        this->lost_ = true;
        break;
      }
      left -= got;
    }
    this->close_();
    if (this->lost_) return;
    if (left) {
      // In the middle of the bytes there is no word for it: the connection breaks off and the app asks again.
      if (posted) ESP_LOGW(TAG, "A file could not be read to its end");
      else this->say_(did == Did::OK ? Did::FAILED : did);
      return;
    }
    if (!posted && !reply.post(this->base_, "/" + this->id_, "application/octet-stream")) {
      this->lost_ = true;
      return;
    }
    this->lost_ = !reply.end();
  }

  // ---- count ----
  void count_(const Ask &ask) {
    uint64_t files = 0, bytes = 0;
    const Did did = this->walk_(ask.path, [&](Volume &, const std::string &, const Info &info) {
      ++files;
      bytes += info.size;
      return Did::OK;
    });
    if (did != Did::OK) return this->say_(did);
    this->say_("", ",\"files\":" + std::to_string(files) + ",\"bytes\":" + std::to_string(bytes));
  }
  // Every file in a folder and the folders below it, a few names at a time.
  template <typename Each>
  Did walk_(const std::string &path, Each &&each) {
    struct Below {
      roomy::Text path;
      int depth;
    };
    roomy::List<Below> folders;
    folders.push_back({roomy::Text(path.data(), path.size()), 0});
    for (size_t at = 0; at < folders.size(); ++at) {
      const std::string folder = roomy::plain(folders[at].path);
      const int depth = folders[at].depth;
      bool open = false, end = false;
      while (!end) {
        const Did did = this->on_card_([&](Volume &card) {
          if (!open) {
            const Did opened = card.open_folder(folder);
            if (opened != Did::OK) return opened;
            open = true;
          }
          std::string name;
          Info info;
          for (int i = 0; i < NAMES_AT_ONCE; ++i) {
            Did did = card.next(name, info);
            if (did == Did::MISSING) {
              end = true;
              card.close_folder();
              break;
            }
            const std::string whole = storage_wire::join(folder, name);
            if (did == Did::OK && info.folder) {
              if (depth + 1 < COUNT_DEPTH) folders.push_back({roomy::Text(whole.data(), whole.size()), depth + 1});
              continue;
            }
            if (did == Did::OK) did = each(card, whole, info);
            if (did != Did::OK) {
              card.close_folder();
              return did;
            }
          }
          return Did::OK;
        });
        if (did != Did::OK) return did;
      }
    }
    return Did::OK;
  }

  // ---- delete ----
  void delete_(const Ask &ask) {
    Info info;
    bool changed = false;
    Did did = this->on_card_([&](Volume &card) {
      const Did found = card.stat(ask.path, info);
      if (found != Did::OK) return found;
      // The app saw a list. Something else may have that name since, and then nothing is deleted.
      changed = info.folder != ask.folder || (!ask.folder && (info.size != ask.size || info.time != ask.time));
      if (changed || ask.folder) return Did::OK;
      const Did gone = card.remove(ask.path);
      if (gone == Did::OK) card.changed();
      return gone;
    });
    if (did == Did::OK && changed) return this->say_("changed");
    if (did == Did::OK && ask.folder) did = this->delete_folder_(ask.path);
    this->say_(did);
  }
  // From the inside out, and it stops at the first that fails. One folder is open at a time: a folder in it closes it,
  // goes first, and then the rest of it follows.
  Did delete_folder_(const std::string &top) {
    std::vector<std::string> way{top};
    bool open = false;
    Did did = Did::OK;
    while (!way.empty() && did == Did::OK) {
      did = this->on_card_([&](Volume &card) {
        if (!open) {
          const Did opened = card.open_folder(way.back());
          if (opened != Did::OK) return opened;
          open = true;
        }
        std::string name;
        Info info;
        for (int i = 0; i < NAMES_AT_ONCE; ++i) {
          Did one = card.next(name, info);
          if (one == Did::MISSING) {  // empty now
            card.close_folder();
            open = false;
            one = card.remove(way.back());
            way.pop_back();
            return one == Did::MISSING ? Did::FAILED : one;
          }
          if (one == Did::OK && info.folder) {
            card.close_folder();
            open = false;
            way.push_back(storage_wire::join(way.back(), name));
            return way.back().size() > sd_files::PATH_MAX_BYTES ? Did::FAILED : Did::OK;
          }
          if (one == Did::OK) one = card.remove(storage_wire::join(way.back(), name));
          // A name FatFs lists and cannot find (longer than it writes in UTF-8): the file stays, so this is no success.
          if (one == Did::MISSING) one = Did::FAILED;
          if (one != Did::OK) {
            card.close_folder();
            open = false;
            return one;
          }
        }
        return Did::OK;
      });
    }
    const Did told = this->on_card_([](Volume &card) {
      card.changed();
      return Did::OK;
    });  // also what went before one that failed
    return did == Did::OK ? told : did;
  }

  // ---- put ----
  void put_(const Ask &ask) {
    Info there;
    Did did = this->on_card_([&](Volume &card) { return card.stat(ask.path, there); });
    if (did == Did::OK) {
      // The app asked twice when the file that is there is the one it sends.
      std::string crc;
      if (!there.folder && there.size == ask.size) did = this->checksum_(ask.path, ask.size, crc);
      if (did != Did::OK) return this->say_(did);
      return crc == ask.crc && !crc.empty() ? this->say_("", ",\"there\":true,\"time\":" + std::to_string(there.time))
                                            : this->say_("exists");
    }
    if (did != Did::MISSING) return this->say_(did);
    if (static_cast<uint64_t>(sd_files::slot->space().free_mb) * 1048576 < ask.size + RESERVE_MB * 1048576)
      return this->say_("full");

    const std::string part = storage_wire::join(storage_wire::PART, ask.id);
    did = this->on_card_([&](Volume &card) {
      for (const char *folder : {storage_wire::ROOT, storage_wire::PART}) {
        const Did made = card.make_folder(folder);
        if (made != Did::OK) return made;
      }
      this->sweep_(card);
      return card.open(part, true);
    });
    if (did != Did::OK) return this->say_(did);

    std::string failed = this->take_(ask);
    if (failed.empty()) failed = storage_wire::why(this->on_card_([](Volume &card) { return card.close(); }));
    // What is on the card is read again: a card that lies about what it wrote is caught here.
    if (failed.empty()) {
      std::string crc;
      did = this->checksum_(part, ask.size, crc);
      failed = did != Did::OK ? storage_wire::why(did) : crc == ask.crc ? "" : "card";
    }
    Info made;
    if (failed.empty()) {
      did = this->on_card_([&](Volume &card) {
        // The folders on its way, the outer ones first.
        for (size_t at = ask.path.find('/', 1); at != std::string::npos; at = ask.path.find('/', at + 1)) {
          const Did folder = card.make_folder(ask.path.substr(0, at));
          if (folder != Did::OK) return folder;
        }
        const Did named = card.rename(part, ask.path);
        if (named != Did::OK) return named;
        card.changed();
        return card.stat(ask.path, made);
      });
      failed = storage_wire::why(did);
    }
    if (!failed.empty()) {
      this->on_card_([&](Volume &card) {
        card.close();
        return card.remove(part);
      });
      return this->say_(failed);
    }
    this->say_("", ",\"time\":" + std::to_string(made.time));
  }
  // The bytes from the app to the card, a piece at a time: why it failed, or nothing.
  std::string take_(const Ask &ask) {
    Reply reply;
    if (!reply.get(this->base_, "/" + ask.id + "/file") || reply.status() != 200) return "broken";
    storage_wire::Crc crc;
    uint64_t have = 0;
    for (;;) {
      bool broke = false;
      const size_t n = reply.fill(this->piece_, PIECE, broke);
      if (broke) return "broken";
      if (!n) break;
      if ((have += n) > ask.size) return "broken";
      crc.add(this->piece_, n);
      const Did did = this->on_card_([&](Volume &card) { return card.write(this->piece_, n); });
      if (did != Did::OK) return storage_wire::why(did);
    }
    return have == ask.size && crc.text() == ask.crc ? "" : "broken";
  }
  Did checksum_(const std::string &path, uint64_t size, std::string &text) {
    storage_wire::Crc crc;
    uint64_t have = 0;
    Did did = this->on_card_([&](Volume &card) { return card.open(path, false); });
    while (did == Did::OK) {
      size_t got = 0;
      did = this->on_card_([&](Volume &card) { return card.read(this->piece_, PIECE, got); });
      if (did != Did::OK) break;
      crc.add(this->piece_, got);
      have += got;
      if (got < PIECE) break;
    }
    this->on_card_([](Volume &card) { return card.close(); });
    if (did == Did::OK && have == size) text = crc.text();
    return did;
  }
  // What a put left that broke off with the power, or with a card that was taken out. Only one is on its way at a time,
  // and it is not there yet: everything in this folder is from before.
  void sweep_(Volume &card) {
    if (card.open_folder(storage_wire::PART) != Did::OK) return;
    std::string name;
    Info info;
    for (int i = 0; i < NAMES_AT_ONCE && card.next(name, info) == Did::OK; ++i)
      if (!info.folder) card.remove(storage_wire::join(storage_wire::PART, name));
    card.close_folder();
  }

  http_get::Address base_;
  uint8_t *piece_;
  std::string id_;
  bool lost_ = false, busy_ = false;
  // The card of this job: the one the app means, and the one it began with.
  std::string card_;
  uint32_t mounts_ = 0;
  bool met_ = false, other_ = false;
};

// ---- the main loop's side ----
enum class Work : int { IDLE, RUNNING, DONE };
static std::atomic<Work> state{Work::IDLE};
static http_get::Address running;  // the task's while it runs
static http_get::Address link;
static bool wanted = false;
static storage_wire::Pace pace;
static sd_files::State reported = sd_files::State::NO_SLOT;
static uint32_t reported_mounts = 0;
#ifdef USE_ESP32
static psram_task::Task task;
#endif

static void task_main(void *) {
  { Round(running).run(); }
#ifdef USE_ESP32
  const bool in_psram = psram_task::in_psram(task);
#endif
  state.store(Work::DONE, std::memory_order_release);
#ifdef USE_ESP32
  psram_task::finish(in_psram);
#endif
}

static void start() {
  if (!wanted || state.load(std::memory_order_acquire) != Work::IDLE) return;
  wanted = false;
  running = link;
  state.store(Work::RUNNING, std::memory_order_release);
#ifdef USE_ESP32
  // Beside the downloads and never before the main loop; its stack in PSRAM, since it never writes the flash.
  if (!psram_task::start(task, task_main, "storage", STACK_BYTES, nullptr, 1, tskNO_AFFINITY)) {
    ESP_LOGW(TAG, "No task for the card's jobs");
    state.store(Work::IDLE, std::memory_order_release);  // the app knocks again
  }
#else
  std::thread(task_main, nullptr).detach();
#endif
}

bool knock(const std::string &url) {
  const http_get::Address a = http_get::split(url);
  if (!sd_files::slot || !a.ok) return false;
  link = a;
  wanted = true;
  pace.knocked(esphome::millis());
  sd_files::slot->look();
  start();
  return true;
}

static const char *word(sd_files::State state) {
  switch (state) {
    case sd_files::State::EMPTY: return "empty";
    case sd_files::State::STARTING: return "starting";
    case sd_files::State::READY: return "ready";
    case sd_files::State::UNREADABLE: return "unreadable";
    case sd_files::State::NO_SLOT: break;
  }
  return "";
}

bool record(Record &out) {
  if (!sd_files::slot) return false;
  const auto seen = sd_files::slot->seen();
  if (seen == sd_files::State::NO_SLOT) return false;  // a slot of a firmware that only reads
  const auto space = sd_files::slot->space();
  // A card whose room is not counted yet is still coming up: "ready" says how much is on it.
  out.state = word(seen == sd_files::State::READY && !space.mb ? sd_files::State::STARTING : seen);
  out.exfat = space.exfat;
  out.mb = space.mb;
  out.free_mb = space.free_mb;
  out.n = sd_files::slot->changes();
  return true;
}

void tick() {
  if (!sd_files::slot) return;
  if (state.load(std::memory_order_acquire) == Work::DONE) {
#ifdef USE_ESP32
    psram_task::reap(task);
#endif
    state.store(Work::IDLE, std::memory_order_release);
  }
  start();
  auto seen = sd_files::slot->seen();
  if (pace.due(esphome::millis(), seen == sd_files::State::READY)) sd_files::slot->look();
  if (seen == sd_files::State::READY && !sd_files::slot->space().mb) seen = sd_files::State::STARTING;
  // A card that came, went, or was exchanged between two looks. What a job changed the app knows from its answer.
  const uint32_t mounts = sd_files::slot->mounts();
  if (seen == sd_files::State::STARTING || seen == sd_files::State::NO_SLOT ||
      (seen == reported && mounts == reported_mounts))
    return;
  reported = seen;
  reported_mounts = mounts;
  if (report) report(word(seen), sd_files::slot->changes());
}

}  // namespace storage_link
#endif
